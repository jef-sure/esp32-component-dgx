/*
 * tcmd.c
 *
 *  Files of descriptions of commands in C, .tcmd: Tcl text whose lines
 *  describe the commands of a set and their words, the structures and the
 *  kinds of references of the program, the commands bound to functions of
 *  libraries, and the classes of instances with their subcommands. The compiler reads them to lay out and check the calls of
 *  scripts, and dgx_tclc -H to make the table of the set and its functions
 *  in C.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdarg.h>
#include <string.h>

#include "dgx_tcl_priv.h"

/* ---- Memory of a set ---------------------------------------------------- */

typedef struct chunk
{
    struct chunk *next;
    size_t        size;
} chunk_t;

#define CHUNK_SIZE 2048

/* bytes that stay where they are until the set is freed, aligned to 8; NULL without memory */
static void *keep(dgxt_tcmd_t *set, size_t n)
{
    n = (n + 7) & ~(size_t)7;
    if (n > set->free_left) {
        size_t size = n > CHUNK_SIZE ? n : CHUNK_SIZE;
        if (size > SIZE_MAX - sizeof(chunk_t)) return NULL;
        chunk_t *k = dgxt_alloc(set->m, sizeof *k + size);
        if (!k) return NULL;
        k->next        = set->chunks;
        k->size        = size;
        set->chunks    = k;
        set->free_at   = (char *)(k + 1);
        set->free_left = size;
    }
    char *p = set->free_at;
    set->free_at += n;
    set->free_left -= n;
    return p;
}

/* a copy of a text with a NUL after it */
static char *keep_text(dgxt_tcmd_t *set, const char *text, size_t len)
{
    if (len >= SIZE_MAX / 2) return NULL;
    char *p = keep(set, len + 1);
    if (!p) return NULL;
    if (len) memcpy(p, text, len);
    p[len] = 0;
    return p;
}

void dgxt_tcmd_init(dgxt_tcmd_t *set, dgxt_mem_t *m)
{
    memset(set, 0, sizeof *set);
    set->m = m;
}

void dgxt_tcmd_free(dgxt_tcmd_t *set)
{
    while (set->chunks) {
        chunk_t *k  = set->chunks;
        set->chunks = k->next;
        dgxt_free(set->m, k, sizeof *k + k->size);
    }
    if (set->cmds) dgxt_free(set->m, set->cmds, set->cap * sizeof *set->cmds);
    if (set->structs) dgxt_free(set->m, set->structs, set->structs_cap * sizeof *set->structs);
    if (set->includes) dgxt_free(set->m, set->includes, set->includes_cap * sizeof *set->includes);
    if (set->fields) dgxt_free(set->m, set->fields, set->fields_cap * sizeof *set->fields);
    if (set->files) dgxt_free(set->m, set->files, set->files_cap * sizeof *set->files);
    if (set->types) dgxt_free(set->m, set->types, set->types_cap * sizeof *set->types);
    if (set->errors) dgxt_free(set->m, set->errors, set->errors_cap * sizeof *set->errors);
    if (set->classes) dgxt_free(set->m, set->classes, set->classes_cap * sizeof *set->classes);
    if (set->isubs) dgxt_free(set->m, set->isubs, set->isubs_cap * sizeof *set->isubs);
    if (set->groups) dgxt_free(set->m, set->groups, set->groups_cap * sizeof *set->groups);
    if (set->onames) dgxt_free(set->m, set->onames, set->onames_cap * sizeof *set->onames);
    if (set->consts) dgxt_free(set->m, set->consts, set->consts_cap * sizeof *set->consts);
    if (set->enums) dgxt_free(set->m, set->enums, set->enums_cap * sizeof *set->enums);
    if (set->ewords) dgxt_free(set->m, set->ewords, set->ewords_cap * sizeof *set->ewords);
    if (set->decls) dgxt_free(set->m, set->decls, set->decls_cap * sizeof *set->decls);
    dgxt_mem_t *m = set->m;
    dgxt_tcmd_init(set, m);
}

/* room for one more element of an array of cap elements of elem bytes, which doubles; false without memory */
static bool room(dgxt_mem_t *m, void **array, uint32_t count, uint32_t *cap, size_t elem)
{
    if (count < *cap) return true;
    uint32_t n = *cap ? *cap * 2 : 8;
    if (n > UINT32_MAX / 2 || n > SIZE_MAX / elem) return false;
    void *a = dgxt_alloc(m, n * elem);
    if (!a) return false;
    if (count) memcpy(a, *array, count * elem);
    if (*array) dgxt_free(m, *array, *cap * elem);
    *array = a;
    *cap   = n;
    return true;
}

/* ---- Finding ------------------------------------------------------------ */

static bool same(const char *a, const char *b, size_t blen)
{
    return a && strlen(a) == blen && !memcmp(a, b, blen);
}

const dgxt_tcmd_cmd_t *dgxt_tcmd_find(const dgxt_tcmd_t *set, const char *name, size_t len, const char *sub, size_t slen)
{
    for (uint32_t i = 0; set && i < set->count; i++) {
        const dgx_tcl_command_t *c = &set->cmds[i].cmd;
        if (!same(c->name, name, len)) continue;
        if (sub ? same(c->sub, sub, slen) : !c->sub) return &set->cmds[i];
    }
    return NULL;
}

const dgxt_tcmd_struct_t *dgxt_tcmd_struct(const dgxt_tcmd_t *set, const char *name, size_t len)
{
    for (uint32_t i = 0; set && i < set->nstructs; i++)
        if (same(set->structs[i].desc.name, name, len)) return &set->structs[i];
    return NULL;
}

bool dgxt_tcmd_option_names(const dgxt_tcmd_t *set, const dgx_tcl_word_t *w)
{
    for (uint32_t i = 0; set && i < set->nonames; i++)
        if (set->onames[i] == w) return true;
    return false;
}

const dgxt_tcmd_enum_t *dgxt_tcmd_word_enum(const dgxt_tcmd_t *set, const dgx_tcl_word_t *w)
{
    for (uint32_t i = 0; set && i < set->newords; i++)
        if (set->ewords[i].word == w) return &set->enums[set->ewords[i].e];
    return NULL;
}

const dgxt_tcmd_enum_t *dgxt_tcmd_enum(const dgxt_tcmd_t *set, const char *name, size_t len)
{
    for (uint32_t i = 0; set && i < set->nenums; i++)
        if (same(set->enums[i].name, name, len)) return &set->enums[i];
    return NULL;
}

const dgxt_tcmd_class_t *dgxt_tcmd_class(const dgxt_tcmd_t *set, const char *name, size_t len)
{
    for (uint32_t i = 0; set && i < set->nclasses; i++)
        if (same(set->classes[i]->desc.name, name, len)) return set->classes[i];
    return NULL;
}

const dgxt_tcmd_cmd_t *dgxt_tcmd_isub(const dgxt_tcmd_t *set, const char *cls, size_t clen, const char *sub, size_t slen)
{
    for (uint32_t i = 0; set && i < set->nisubs; i++)
        if (same(set->isubs[i].cmd.name, cls, clen) && same(set->isubs[i].cmd.sub, sub, slen)) return &set->isubs[i];
    return NULL;
}

const dgxt_tcmd_decl_t *dgxt_tcmd_decl(const dgxt_tcmd_t *set, const char *name, size_t len)
{
    for (uint32_t i = 0; set && i < set->ndecls; i++)
        if (same(set->decls[i].name, name, len)) return &set->decls[i];
    return NULL;
}

bool dgxt_tcmd_named(const dgxt_tcmd_t *set, const char *name, size_t len, bool *subs)
{
    for (uint32_t i = 0; set && i < set->count; i++)
        if (same(set->cmds[i].cmd.name, name, len)) {
            if (subs) *subs = set->cmds[i].cmd.sub != NULL;
            return true;
        }
    return false;
}

/* ---- Reading ------------------------------------------------------------ */

typedef struct
{
    dgxt_tcmd_t              *set;
    dgxt_compile_error_t     *err;
    dgxt_parse_t              p;
    uint32_t                  file;
    uint32_t                  line;        /* of the line being read */
    uint32_t                  first;       /* the first command of the file in the set */
    uint32_t                  first_isub;  /* and its first subcommand of a class */
    uint32_t                  first_class; /* and its first class */
    const char               *prefix;      /* of the functions of the commands read next: the last line prefix; NULL before the first */
    const char               *functions;   /* the template of the line functions, NULL for none */
    bool                      failed;
    bool                      onames;           /* the word read last is of the kind of a group of options */
    const dgxt_tcmd_errors_t *errors;           /* how the functions bound now tell a failure, by the last line errors; NULL for not at all */
    uint32_t                  wcap, pcap, ncap; /* the room of the words, the parts and the nodes of p */
    bool                      probe; /* words read only for their errors, whose kinds of enums are not kept */
} reader_t;

/* an error at the line being read, its text the pieces joined, up to a NULL */
static bool fail(reader_t *r, ...)
{
    size_t  n = 0;
    va_list ap;
    if (r->failed) return false;
    r->failed    = true;
    r->err->file = r->file;
    r->err->line = r->line;
    va_start(ap, r);
    for (const char *s; (s = va_arg(ap, const char *));)
        for (; *s && n + 1 < DGXT_COMPILE_ERROR_MAX; s++)
            r->err->text[n++] = *s;
    va_end(ap);
    r->err->text[n] = 0;
    return false;
}

static bool nomem(reader_t *r)
{
    return fail(r, "out of memory", NULL);
}

static bool ident_char(char ch, bool first)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' || (!first && ch >= '0' && ch <= '9');
}

/* whether a text is a name in C */
static bool identifier(const char *s)
{
    if (!*s) return false;
    for (const char *p = s; *p; p++)
        if (!ident_char(*p, p == s)) return false;
    return true;
}

/* the error of a text that is no list */
static bool fail_list(reader_t *r, const dgxt_error_t *e)
{
    char msg[DGXT_ERROR_TEXT_MAX];
    dgxt_error_text(e, msg);
    return fail(r, msg, NULL);
}

/* the elements of a text read as a list, each a copy with a NUL, in an array of *count of them */
static bool split(reader_t *r, const char *text, size_t len, const char ***elems, uint32_t *count)
{
    size_t       at = 0, start, elen;
    bool         literal, found = true;
    dgxt_error_t e = {0};
    uint32_t     n = 0;
    /* counted first, for the array */
    while (true) {
        if (dgxt_list_element(text, len, &at, &start, &elen, &literal, &found, &e) != DGXT_OK) return fail_list(r, &e);
        if (!found) break;
        n++;
    }
    const char **a = keep(r->set, (n ? n : 1) * sizeof *a);
    if (!a) return nomem(r);
    at = 0;
    for (uint32_t k = 0; k < n; k++) {
        dgxt_list_element(text, len, &at, &start, &elen, &literal, &found, &e);
        char *copy = keep(r->set, elen + 1);
        if (!copy) return nomem(r);
        /* the backslash sequences of an element not as written substituted: a sequence is never shorter than what it gives */
        size_t m = 0;
        for (size_t i = 0; i < elen;) {
            if (literal || text[start + i] != '\\') {
                copy[m++] = text[start + i++];
                continue;
            }
            char   bs[DGXT_UTF8_MAX];
            size_t used, b = dgxt_backslash(text + start + i, elen - i, bs, &used);
            memcpy(copy + m, bs, b);
            m += b;
            i += used;
        }
        copy[m] = 0;
        a[k]    = copy;
    }
    *elems = a;
    *count = n;
    return true;
}

/* the kinds as a description names them, by dgx_tcl_kind_t */
static const char *const kind_names[DGX_TCL_KINDS + 1] = {
    [DGX_TCL_ANY] = "any",     [DGX_TCL_INT] = "int",     [DGX_TCL_FLOAT] = "float", [DGX_TCL_BOOL] = "bool",         [DGX_TCL_UINT32] = "uint32",
    [DGX_TCL_ENUM] = "enum",   [DGX_TCL_LIST] = "list",   [DGX_TCL_VAR] = "var",     [DGX_TCL_BODY] = "body",         [DGX_TCL_SCRIPT] = "script",
    [DGX_TCL_EXPR] = "expr",   [DGX_TCL_VALUE] = "value", [DGX_TCL_ARGS] = "args",   [DGX_TCL_CALLBACK] = "callback", [DGX_TCL_REF] = "reference",
    [DGX_TCL_NEW] = "new",     [DGX_TCL_SELF] = "self",   [DGX_TCL_GIVEN] = "given", [DGX_TCL_PROC] = "proc",         [DGX_TCL_METHOD] = "method",
    [DGX_TCL_BYTES] = "bytes", [DGX_TCL_PHRASE] = "phrase", [DGX_TCL_INT64] = "int64",
};

#define KINDS_TEXT                                                                                                                             \
    "\": must be any, int, float, bool, uint32, int64, enum, list, var, body, script, expr, value, args, callback, new, given, proc, method, " \
    "bytes, phrase, @ and a group of options, a type described before, or an enum of numbers described before"

/* a kind of its name, but a reference, which a type names, and the object of an instance, which no description names */
static int kind_of(const char *text)
{
    for (int k = 0; k < DGX_TCL_KINDS; k++)
        if (k != DGX_TCL_REF && k != DGX_TCL_SELF && !strcmp(kind_names[k], text)) return k;
    return -1;
}

/* the class of a name described before in the file being read; NULL when there is none */
static const dgxt_tcmd_class_t *class_of(const reader_t *r, const char *name)
{
    for (uint32_t i = 0; i < r->set->nclasses; i++)
        if (r->set->classes[i]->file == r->file && !strcmp(r->set->classes[i]->desc.name, name)) return r->set->classes[i];
    return NULL;
}

/* the group of options of a name described before in the file being read; NULL when there is none */
static const dgxt_tcmd_group_t *group_of(const reader_t *r, const char *name)
{
    for (uint32_t i = 0; i < r->set->ngroups; i++)
        if (r->set->groups[i].file == r->file && !strcmp(r->set->groups[i].name, name)) return &r->set->groups[i];
    return NULL;
}

/* the type of a name described before in the file being read; NULL when there is none */
static const dgxt_tcmd_type_t *type_of(const reader_t *r, const char *name)
{
    for (uint32_t i = 0; i < r->set->ntypes; i++)
        if (r->set->types[i]->file == r->file && !strcmp(r->set->types[i]->desc.name, name)) return r->set->types[i];
    return NULL;
}

/* the words of an enum, each followed by a NUL, in one piece */
static bool enum_values(reader_t *r, dgx_tcl_word_t *w, const char *const *values, uint32_t n)
{
    size_t total = 0;
    if (!n) return fail(r, "enum \"", w->name, "\" has no words", NULL);
    if (n > 255) return fail(r, "enum \"", w->name, "\" has more than 255 words", NULL);
    for (uint32_t i = 0; i < n; i++) {
        if (!*values[i]) return fail(r, "enum \"", w->name, "\" has an empty word", NULL);
        for (uint32_t j = 0; j < i; j++)
            if (!strcmp(values[i], values[j])) return fail(r, "enum \"", w->name, "\" has the word \"", values[i], "\" twice", NULL);
        total += strlen(values[i]) + 1;
    }
    char *v = keep(r->set, total);
    if (!v) return nomem(r);
    w->values = v;
    for (uint32_t i = 0; i < n; i++) {
        size_t len = strlen(values[i]) + 1;
        memcpy(v, values[i], len);
        v += len;
    }
    w->nvalues = (uint8_t)n;
    return true;
}

/* the value of a word that may be left out, checked against its kind; an enum keeps its whole word */
static bool check_default(reader_t *r, dgx_tcl_word_t *w)
{
    const char *d   = w->def;
    size_t      len = strlen(d);
    dgxt_num_t  num;
    switch (w->kind) {
    case DGX_TCL_INT:
    case DGX_TCL_UINT32:
        switch (w->kind == DGX_TCL_INT ? dgxt_num_parse(d, len, &num) : dgxt_num_parse_u32(d, len, &num)) {
        case DGXT_NUM_INT:
            return true;
        case DGXT_NUM_OVERFLOW:
            return fail(r, dgxt_num_status_text(DGXT_NUM_ERR_OVERFLOW), NULL);
        default:
            return fail(r, "expected integer but got \"", d, "\"", NULL);
        }
    case DGX_TCL_INT64: {
        int64_t i;
        switch (dgxt_num_parse_64(d, len, &i, &num)) {
        case DGXT_NUM_INT:
            return true;
        case DGXT_NUM_OVERFLOW:
            return fail(r, dgxt_num_status_text(DGXT_NUM_ERR_OVERFLOW), NULL);
        default:
            return fail(r, "expected integer but got \"", d, "\"", NULL);
        }
    }
    case DGX_TCL_FLOAT:
        switch (dgxt_num_parse(d, len, &num)) {
        case DGXT_NUM_INT:
            return true;
        case DGXT_NUM_FLOAT:
            return num.f == num.f || fail(r, dgxt_num_status_text(DGXT_NUM_ERR_NAN), NULL);
        case DGXT_NUM_OVERFLOW:
            return fail(r, dgxt_num_status_text(DGXT_NUM_ERR_OVERFLOW), NULL);
        default:
            return fail(r, "expected floating-point number but got \"", d, "\"", NULL);
        }
    case DGX_TCL_BOOL: {
        dgxt_bool_t b = dgxt_num_bool(d, len);
        if (b != DGXT_BOOL_TRUE && b != DGXT_BOOL_FALSE) return fail(r, "expected boolean value but got \"", d, "\"", NULL);
        return true;
    }
    case DGX_TCL_ENUM: {
        int i = dgxt_cdesc_enum_find(w, d, len);
        if (i < 0) {
            char msg[DGXT_COMPILE_ERROR_MAX];
            dgxt_cdesc_enum_error(w, d, len, i == -2, msg, sizeof msg);
            return fail(r, msg, NULL);
        }
        size_t n;
        w->def = dgxt_cdesc_enum_word(w, (uint32_t)i, &n);
        return true;
    }
    case DGX_TCL_LIST:
    case DGX_TCL_CALLBACK: {
        size_t       at = 0, start, elen;
        bool         literal, found = true;
        dgxt_error_t e = {0};
        while (found)
            if (dgxt_list_element(d, len, &at, &start, &elen, &literal, &found, &e) != DGXT_OK) return fail_list(r, &e);
        return true;
    }
    case DGX_TCL_BODY:
        /* a body left out runs nothing: {body body {}} */
        if (!*d) return true;
        return fail(r, "word \"", w->name, "\" of the kind body may have only the empty value, which runs nothing: {", w->name, " body {}}", NULL);
    case DGX_TCL_SCRIPT:
    case DGX_TCL_EXPR:
    case DGX_TCL_ARGS:
        return fail(r, "word \"", w->name, "\" of the kind ", kind_names[w->kind], " cannot have a value of its own", NULL);
    case DGX_TCL_BYTES:
        for (size_t p = 0, step; p < len; p += step) {
            uint32_t cp;
            step = dgxt_utf8_get(d + p, len - p, &cp);
            if (cp > 0xff) return fail(r, "the value of word \"", w->name, "\" of the kind bytes has a character above U+00FF", NULL);
        }
        return true;
    case DGX_TCL_REF:
        /* a name the program or a script gives, or the empty string, no object */
        if (*d && dgxt_ref_bad_name(d, len)) return fail(r, "bad name \"", d, "\" of word \"", w->name, "\": ", dgxt_ref_bad_name(d, len), NULL);
        return true;
    default:
        return true;
    }
}

/*
 * A word whose kind is @ and the name of a group of options: one of the
 * names of the options, with the dash, as an enum of them, {option
 * @label} or {option @label -text}.
 */
static bool group_word(reader_t *r, dgx_tcl_word_t *w, const char *group, const char *const *e, uint32_t n, bool option)
{
    const dgxt_tcmd_group_t *g = group_of(r, group);
    if (!g) return fail(r, "no options \"", group, "\" are described before in the file", NULL);
    if (n > 3) return fail(r, "too many fields in word \"", e[0], "\"", NULL);
    const char *names[255];
    uint32_t    count = 0;
    for (uint32_t i = 0; i < g->count && count < 255; i++) {
        const char **o;
        uint32_t     no;
        if (!split(r, g->specs[i], strlen(g->specs[i]), &o, &no)) return false;
        names[count++] = o[0];
    }
    w->kind   = DGX_TCL_ENUM;
    r->onames = true;
    if (option) w->flags = DGX_TCL_WORD_OPTION | DGX_TCL_WORD_OPTIONAL;
    if (!enum_values(r, w, names, count)) return false;
    if (n == 3) {
        w->def = e[2];
        w->flags |= DGX_TCL_WORD_OPTIONAL;
        return check_default(r, w);
    }
    return true;
}

/*
 * The enum of numbers of a name described before, in this file or in
 * another; one only the set around has is declared here, without its
 * members. NULL for none, and without memory, with the error told.
 */
static const dgxt_tcmd_enum_t *enum_of(reader_t *r, const char *name)
{
    dgxt_tcmd_t            *set = r->set;
    const dgxt_tcmd_enum_t *e   = dgxt_tcmd_enum(set, name, strlen(name));
    const dgxt_tcmd_enum_t *o   = e ? NULL : dgxt_tcmd_enum(set->around, name, strlen(name));
    if (!o) return e;
    const char *copy = keep_text(set, name, strlen(name));
    if (!copy || !room(set->m, (void **)&set->enums, set->nenums, &set->enums_cap, sizeof *set->enums)) {
        nomem(r);
        return NULL;
    }
    set->enums[set->nenums] = (dgxt_tcmd_enum_t){.name = copy, .by_file = o->by_file, .file = r->file, .line = r->line, .around = true};
    return &set->enums[set->nenums++];
}

/* word w of a command reads the names of the members of enum en as their numbers, which the compiler finds by the word */
static bool enum_word(reader_t *r, const dgx_tcl_word_t *w, const dgxt_tcmd_enum_t *en)
{
    dgxt_tcmd_t *set = r->set;
    if (r->probe) return true;
    if (!room(set->m, (void **)&set->ewords, set->newords, &set->ewords_cap, sizeof *set->ewords)) return nomem(r);
    set->ewords[set->newords++] = (dgxt_tcmd_eword_t){w, (uint32_t)(en - set->enums)};
    return true;
}

/* reads a word of a command, {name kind value} and the others */
static bool read_word(reader_t *r, const char *spec, size_t len, dgx_tcl_word_t *w)
{
    const char **e;
    uint32_t     n;
    if (!split(r, spec, len, &e, &n)) return false;
    if (!n || !*e[0] || (e[0][0] == '-' && !e[0][1])) return fail(r, "a word with no name", NULL);
    memset(w, 0, sizeof *w);
    bool option = e[0][0] == '-';
    w->name     = e[0] + option;
    if (!identifier(w->name)) return fail(r, "the name of word \"", e[0], "\" is no name in C", NULL);
    if (option && !strcmp(w->name, "options")) return fail(r, "an option cannot be named -options: the word begins the pairs of options", NULL);
    if (n == 1) {
        if (option) {
            w->kind  = DGX_TCL_BOOL;
            w->flags = DGX_TCL_WORD_OPTION | DGX_TCL_WORD_FLAG | DGX_TCL_WORD_OPTIONAL;
        } else if (!strcmp(w->name, "args")) {
            w->kind  = DGX_TCL_ARGS;
            w->flags = DGX_TCL_WORD_OPTIONAL;
        } else w->kind = DGX_TCL_ANY;
        return true;
    }
    if (option) w->flags = DGX_TCL_WORD_OPTION | DGX_TCL_WORD_OPTIONAL;

    /* the kind: a word, or a list that begins with enum or new */
    const char **k;
    uint32_t     nk;
    if (!split(r, e[1], strlen(e[1]), &k, &nk)) return false;
    if (nk > 1 && strcmp(k[0], "enum") && strcmp(k[0], "new")) return fail(r, "bad kind \"", e[1], KINDS_TEXT, NULL, NULL, NULL);
    if (nk == 1 && k[0][0] == '@') return group_word(r, w, k[0] + 1, e, n, option);
    int                     kind = nk ? kind_of(k[0]) : -1;
    const dgxt_tcmd_type_t *type = kind < 0 && nk == 1 ? type_of(r, k[0]) : NULL;
    const dgxt_tcmd_enum_t *en   = kind < 0 && nk == 1 && !type ? enum_of(r, k[0]) : NULL;
    if (type) {
        kind    = DGX_TCL_REF;
        w->type = &type->desc;
    }
    /* a number of C, which a script may write as the name of a member: the kind is int, the enum the compiler's own */
    if (en && !enum_word(r, w, en)) return false;
    if (en) kind = DGX_TCL_INT;
    if (kind < 0) return fail(r, "bad kind \"", e[1], KINDS_TEXT, NULL, NULL, NULL);
    w->kind = (uint8_t)kind;
    if (kind == DGX_TCL_NEW) {
        /*
         * {path new label}, or {path {new label}}: the path of an instance of
         * the class, which the call gives; {path {new label} {}}, one the call
         * may leave out, the first word, which makes no instance then
         */
        const char              *name = nk == 2 ? k[1] : n == 3 ? e[2] : NULL;
        const dgxt_tcmd_class_t *cls  = name ? class_of(r, name) : NULL;
        if (option) return fail(r, "an option cannot be of the kind new: the path is a word in its place", NULL);
        if (!name || nk > 2 || n > 3 || (nk == 2 && n == 3 && *e[2]))
            return fail(r, "a word of the kind new names its class, {", w->name, " new label}, and one that may be left out has the empty value, {",
                        w->name, " {new label} {}}", NULL);
        if (!cls) return fail(r, "no class \"", name, "\" is described before in the file", NULL);
        w->cls = &cls->desc;
        if (nk == 2 && n == 3) {
            w->def = e[2];
            w->flags |= DGX_TCL_WORD_OPTIONAL;
        }
        return true;
    }
    if (kind == DGX_TCL_GIVEN) {
        /* the options the call gave, which the executor tells */
        if (option || n > 2) return fail(r, "a word of the kind given is no option and has no value of its own: {", w->name, " given}", NULL);
        return true;
    }
    if (kind == DGX_TCL_ENUM && nk == 1) {
        /* {mode enum a b c}: all the rest are its words, and it must be given unless it is an option */
        if (!enum_values(r, w, e + 2, n - 2)) return false;
        return true;
    }
    if (kind == DGX_TCL_ENUM && !enum_values(r, w, k + 1, nk - 1)) return false;
    if (n > 3) return fail(r, "too many fields in word \"", spec, "\"", NULL);
    if (kind == DGX_TCL_ARGS) {
        if (option) return fail(r, "an option cannot be of the kind args", NULL);
        w->flags = DGX_TCL_WORD_OPTIONAL;
    }
    if (kind == DGX_TCL_ARGS && n == 3) {
        /* {xs args int}, {xs args color}: each word an integer, a member of an enum written by its name, which C gets as an array */
        bool                    ints = !strcmp(e[2], "int");
        const dgxt_tcmd_enum_t *of   = ints ? NULL : enum_of(r, e[2]);
        if (!ints && !of)
            return fail(r, "the words left over, ", w->name, ", are each an integer, {", w->name,
                        " args int}, or a member of an enum of numbers described before, not \"", e[2], "\"", NULL);
        if (of && !enum_word(r, w, of)) return false;
        w->flags |= DGX_TCL_WORD_INTS;
        return true;
    }
    /* a method is one of the class of the object, which a call names: it is never left out */
    if (kind == DGX_TCL_METHOD && (option || n == 3))
        return fail(r, "a word of the kind method is the name of a method the call gives, never left out and no option: {", w->name, " method}",
                    NULL);
    /* a phrase is one of the module that calls the command, numbered there */
    if (kind == DGX_TCL_PHRASE && n == 3 && *e[2])
        return fail(r, "a word of the kind phrase that may be left out has the empty value, which is none: {", w->name, " phrase {}}", NULL);
    /* a procedure is one of the module that calls the command, which a description shared by modules cannot name */
    if (kind == DGX_TCL_PROC && n == 3 && *e[2])
        return fail(r, "a word of the kind proc that may be left out has the empty value, which names none: {", w->name, " proc {}}", NULL);
    if (n == 3) {
        w->def = e[2];
        w->flags |= DGX_TCL_WORD_OPTIONAL;
        return check_default(r, w);
    }
    /* a script or a callback may be an option, as -command is in Tk; a body or an expression runs in place, which an option does not */
    if (option && (kind == DGX_TCL_BODY || kind == DGX_TCL_EXPR)) return fail(r, "an option cannot be of the kind ", kind_names[kind], NULL);
    return true;
}

/* the signature of a description: FNV-1a of all it says, never 0 */
static uint32_t hash_add(uint32_t h, const void *data, size_t len)
{
    const unsigned char *p = data;
    for (size_t i = 0; i < len; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static uint32_t hash_text(uint32_t h, const char *s)
{
    return s ? hash_add(h, s, strlen(s) + 1) : hash_add(h, "\1", 1);
}

static uint32_t signature(const dgx_tcl_command_t *c)
{
    uint32_t h = hash_text(hash_text(2166136261u, c->name), c->sub);
    for (uint32_t i = 0; i < c->nwords; i++) {
        const dgx_tcl_word_t *w       = &c->words[i];
        uint8_t               head[3] = {w->kind, w->flags, w->nvalues};
        h                             = hash_text(hash_text(hash_add(h, head, sizeof head), w->name), w->def);
        if (w->kind == DGX_TCL_REF) h = hash_text(h, w->type->name);
        if (w->kind == DGX_TCL_NEW || w->kind == DGX_TCL_SELF) h = hash_text(h, w->cls->name);
        size_t len = 0;
        for (uint32_t j = 0; j < w->nvalues; j++)
            len += strlen(w->values + len) + 1;
        if (len) h = hash_add(h, w->values, len);
    }
    return h ? h : 1;
}

/*
 * The name of the function in C of a command: the prefix, then its
 * subcommand, or its name when it has none; of a subcommand of a class,
 * the prefix, the class, _ and the subcommand. Any character not of C is _.
 */
static const char *function_name(reader_t *r, const char *prefix, const dgx_tcl_command_t *c, bool instance)
{
    /* the constructor of a class of objects, a member of the class with no subcommand: the prefix, the class and _new */
    const char *tail = c->sub ? c->sub : instance ? "new" : c->name, *cls = instance ? c->name : "";
    size_t      plen = strlen(prefix), clen = instance ? strlen(cls) + 1 : 0, tlen = strlen(tail);
    char       *f = keep(r->set, plen + clen + tlen + 1);
    if (!f) return NULL;
    memcpy(f, prefix, plen);
    if (instance) {
        memcpy(f + plen, cls, clen - 1);
        f[plen + clen - 1] = '_';
    }
    for (size_t i = 0; i < tlen; i++)
        f[plen + clen + i] = ident_char(tail[i], false) ? tail[i] : '_';
    f[plen + clen + tlen] = 0;
    return f;
}

/*
 * The next piece of a template of functions, moving *at past it: a place,
 * whose letters are p, c, s or ss, or one character, for 0. %{s} is %s
 * before a letter that is no part of it.
 */
static size_t template_next(const char **at, const char **letters)
{
    const char *t = *at;
    if (*t != '%') {
        *letters = t;
        *at      = t + 1;
        return 0;
    }
    const bool brace = t[1] == '{';
    const char *l    = t + 1 + brace;
    size_t      len  = 1;
    if (brace) len = strcspn(l, "}");
    else if (*l == 's') len = strspn(l, "s");
    else if (!*l) len = 0;
    *letters = l;
    *at      = l + len + (brace && l[len]);
    return len && (!brace || l[len]) ? len : SIZE_MAX;
}

/* the word of a command a place of a template stands for, its length in len: 0 when the command has none */
static const char *template_word(const dgx_tcl_command_t *c, bool instance, const char *prefix, const char *letters, size_t n, size_t *len)
{
    const char *sub = c->sub ? c->sub : instance ? "new" : "", *second = strchr(sub, ' ');
    const char *w   = *letters == 'p' ? prefix : *letters == 'c' ? c->name : n == 1 ? sub : second ? second + 1 : "";
    *len            = *letters == 's' && n == 1 && second ? (size_t)(second - sub) : strlen(w);
    return w;
}

/*
 * The name of the function in C of a command by the template of the line
 * functions: each place becomes its word, and one the command has no word
 * for goes with the _ of the template before it. A word the template has
 * no place for is an error, but for the name of a command with a
 * subcommand. NULL with the error.
 */
static const char *template_name(reader_t *r, const char *prefix, const dgx_tcl_command_t *c, bool instance)
{
    const char *letters, *word;
    size_t      len, size = 1;
    bool        has_c = false, has_s = false, has_ss = false;
    for (const char *t = r->functions; *t;) {
        size_t n = template_next(&t, &letters);
        if (n) {
            template_word(c, instance, prefix, letters, n, &len);
            size += len;
            has_c  = has_c || *letters == 'c';
            has_s  = has_s || (*letters == 's' && n == 1);
            has_ss = has_ss || n == 2;
        }
        else size++;
    }
    const char *sub = c->sub ? c->sub : instance ? "new" : NULL, *missing = NULL;
    if (!sub && !has_c) missing = "%c";
    if (sub && !has_s) missing = "%s";
    if (sub && !missing && strchr(sub, ' ') && !has_ss) missing = "%ss";
    if (missing) {
        fail(r, "the functions \"", r->functions, "\" have no ", missing, " for \"", c->name, sub ? " " : "", sub ? sub : "", "\"", NULL);
        return NULL;
    }
    char *f = keep(r->set, size);
    if (!f) {
        nomem(r);
        return NULL;
    }
    size_t at    = 0;
    bool   joint = false; /* the character before is a _ of the template */
    for (const char *t = r->functions; *t;) {
        size_t n = template_next(&t, &letters);
        if (!n) {
            f[at++] = *letters;
            joint   = *letters == '_';
            continue;
        }
        word = template_word(c, instance, prefix, letters, n, &len);
        if (!len && joint) at--;
        for (size_t i = 0; i < len; i++)
            f[at++] = ident_char(word[i], false) ? word[i] : '_';
        joint = false;
    }
    f[at] = 0;
    if (!identifier(f)) {
        fail(r, "the functions \"", r->functions, "\" give \"", c->name, sub ? " " : "", sub ? sub : "", "\" the name \"", f, "\", which is none in C", NULL);
        return NULL;
    }
    return f;
}

/* a name of a command: no white space, no namespace, not a reference */
static bool check_name(reader_t *r, const char *name)
{
    if (!*name) return fail(r, "a command with no name", NULL);
    if (*name == '&') return fail(r, "\"", name, "\" cannot be a command: a name that begins with & is a reference, which is a value", NULL);
    if (*name == '.') return fail(r, "\"", name, "\" cannot be a command: a name that begins with . is the path of an instance", NULL);
    for (const char *p = name; *p; p++) {
        if (*p == ' ' || (*p >= '\t' && *p <= '\r')) return fail(r, "the name \"", name, "\" has white space in it", NULL);
        if (p[0] == ':' && p[1] == ':') return fail(r, "namespaces are not supported", NULL);
    }
    return true;
}

/*
 * The name and the subcommand of a command, each word of them checked by
 * check_name(): not of the core, nor described before; false with the
 * error.
 */
static bool command_name(reader_t *r, const char *name, const char *sub)
{
    dgxt_tcmd_t *set = r->set;
    if (dgxt_core_find(name, strlen(name)) >= 0) return fail(r, "\"", name, "\" is a core command and cannot be redefined", NULL);
    const dgxt_tcmd_decl_t *d = dgxt_tcmd_decl(set, name, strlen(name));
    if (d) return fail(r, "\"", name, "\" is a declaration of ", set->files[d->file], NULL);
    const dgxt_tcmd_class_t *k = dgxt_tcmd_class(set, name, strlen(name));
    if (k && k->desc.ctor)
        return fail(r, "\"", name, "\" is a class of objects, which makes them by \"", name, " new\" and \"", name, " create\", and no command",
                    NULL);

    /* the same command, or the name with and without subcommands, described before */
    for (uint32_t i = 0; i < set->count; i++) {
        const dgxt_tcmd_cmd_t *o = &set->cmds[i];
        if (strcmp(o->cmd.name, name)) continue;
        if ((o->cmd.sub != NULL) != (sub != NULL))
            return fail(r, "\"", name, "\" is described both with subcommands and without, in ", set->files[o->file], NULL);
        /* the word of a group names no subcommand of its own */
        size_t word = sub ? strcspn(sub, " ") : 0;
        if (sub && strcspn(o->cmd.sub, " ") == word && !memcmp(o->cmd.sub, sub, word) && (o->cmd.sub[word] != 0) != (sub[word] != 0))
            return fail(r, "\"", name, " ", sub[word] ? o->cmd.sub : sub, "\" is described both as a subcommand and as a group of them, in ",
                        set->files[o->file], NULL);
        if (sub && strcmp(o->cmd.sub, sub)) continue;
        const char *at = sub ? " " : "";
        if (o->file == r->file) return fail(r, "command \"", name, at, sub ? sub : "", "\" is described twice", NULL);
        return fail(r, "command \"", name, at, sub ? sub : "", "\" is described in both ", set->files[o->file], " and ", set->files[r->file], NULL);
    }
    return true;
}

/*
 * A command of a name and a subcommand, NULL for none, of the nw words
 * described in specs; or, with cls, a subcommand of that class, whose
 * first word is the object of the instance, or with sub NULL its
 * constructor, whose first word is the name of the object. NULL with the
 * error.
 */
static dgxt_tcmd_cmd_t *add_command(reader_t *r, const char *name, const char *sub, const char *const *specs, uint32_t nw,
                                    const dgxt_tcmd_class_t *cls)
{
    dgxt_tcmd_t    *set = r->set;
    uint32_t        all = nw + (cls != NULL), first = all - nw, options = 0, given = 0, paths = 0;
    dgx_tcl_word_t *w = all ? keep(set, all * sizeof *w) : NULL;
    if (all && !w) return nomem(r), NULL;
    if (cls && sub) w[0] = (dgx_tcl_word_t){.name = "self", .def = NULL, .cls = &cls->desc, .kind = DGX_TCL_SELF, .flags = 0, .nvalues = 0};
    else if (cls) {
        w[0]  = (dgx_tcl_word_t){.name = "name", .def = NULL, .cls = &cls->desc, .kind = DGX_TCL_NEW, .flags = 0, .nvalues = 0};
        paths = 1;
    }
    bool optional = false, args = false;
    for (uint32_t i = first; i < all; i++) {
        r->onames = false;
        if (!read_word(r, specs[i - first], strlen(specs[i - first]), &w[i])) return NULL;
        if (r->onames) {
            if (!room(set->m, (void **)&set->onames, set->nonames, &set->onames_cap, sizeof *set->onames)) return nomem(r), NULL;
            set->onames[set->nonames++] = &w[i];
        }
        for (uint32_t j = 0; j < i; j++)
            if (!strcmp(w[j].name, w[i].name)) return fail(r, "two words are named \"", w[i].name, "\"", NULL), NULL;
        options += (w[i].flags & DGX_TCL_WORD_OPTION) != 0;
        given += w[i].kind == DGX_TCL_GIVEN;
        paths += w[i].kind == DGX_TCL_NEW;
        /* a path that may be left out is told from the words after it by its form, which the first word alone may have */
        if (w[i].kind == DGX_TCL_NEW && (w[i].flags & DGX_TCL_WORD_OPTIONAL) && i != first)
            return fail(r, "word \"", w[i].name, "\", a path that may be left out, is the first word", NULL), NULL;
        if ((w[i].flags & DGX_TCL_WORD_OPTION) || dgxt_word_hidden(&w[i])) continue;
        if (args) return fail(r, "word \"", w[i].name, "\" comes after the words left over, args", NULL), NULL;
        if (w[i].kind == DGX_TCL_ARGS) args = true;
        else if (w[i].flags & DGX_TCL_WORD_OPTIONAL) optional = true;
        else if (optional) return fail(r, "word \"", w[i].name, "\" must be given but follows one that may be left out", NULL), NULL;
    }
    if (given > 1) return fail(r, "two words of the kind given: one tells all the options", NULL), NULL;
    if (paths > 1 && cls)
        return fail(r, "a word of the kind new in a constructor: the name of the object is the first word, which it has", NULL), NULL;
    if (paths > 1) return fail(r, "two words of the kind new: a command makes one instance", NULL), NULL;
    /* a bit of a word given for each option */
    if (given && options > 32) return fail(r, "too many options for a word of the kind given: it has a bit for each of 32 at most", NULL), NULL;
    dgxt_tcmd_cmd_t **arr = cls ? &set->isubs : &set->cmds;
    uint32_t         *n = cls ? &set->nisubs : &set->count, *cap = cls ? &set->isubs_cap : &set->cap;
    if (!room(set->m, (void **)arr, *n, cap, sizeof **arr)) return nomem(r), NULL;
    dgxt_tcmd_cmd_t *d = &(*arr)[*n];
    memset(d, 0, sizeof *d);
    d->cmd.name   = name;
    d->cmd.sub    = sub;
    d->cmd.words  = w;
    d->cmd.nwords = (uint8_t)all;
    d->cmd.sig    = signature(&d->cmd);
    d->file       = r->file;
    d->line       = r->line;
    (*n)++;
    return d;
}

/*
 * The words of a description with each @name, a group of options of the
 * file, in place of the options of the group: at most DGX_TCL_WORDS_MAX
 * of them in out, their count in *count.
 */
static bool expand_specs(reader_t *r, const char *const *specs, uint32_t n, const char **out, uint32_t *count, uint32_t max)
{
    *count = 0;
    for (uint32_t i = 0; i < n; i++) {
        const dgxt_tcmd_group_t *g = specs[i][0] == '@' && specs[i][1] ? group_of(r, specs[i] + 1) : NULL;
        if (specs[i][0] == '@' && !g) return fail(r, "no options \"", specs[i] + 1, "\" are described before in the file", NULL);
        uint32_t           k    = g ? g->count : 1;
        const char *const *from = g ? g->specs : &specs[i];
        if (*count + k > max) return fail(r, "too many words: a command describes at most 64", NULL);
        for (uint32_t j = 0; j < k; j++)
            out[(*count)++] = from[j];
    }
    return true;
}

/* command name ?subcommand? ?word ...? */
static bool line_command(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    if (n < 2) return fail(r, "wrong # args: should be \"command name ?subcommand? ?word ...?\"", NULL);
    const char *name = texts[1], *sub = NULL;
    uint32_t    first = 2;
    /* a second word without braces is a subcommand, but for @ and a group of options */
    if (n > 2 && words[2].kind == DGXT_WORD_BARE && texts[2][0] != '@') {
        sub   = texts[2];
        first = 3;
    }
    if (!check_name(r, name) || (sub && !check_name(r, sub)) || !command_name(r, name, sub)) return false;
    const char *specs[DGX_TCL_WORDS_MAX];
    uint32_t    count;
    if (!expand_specs(r, texts + first, n - first, specs, &count, DGX_TCL_WORDS_MAX)) return false;
    return add_command(r, name, sub, specs, count, NULL) != NULL;
}

/*
 * subcommand name group subcommand ?word ...?: a command of three words, as
 * dgx morph new, whose subcommand is kept as both words with a space.
 */
static bool line_subcommand(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    if (n < 4 || words[2].kind != DGXT_WORD_BARE || words[3].kind != DGXT_WORD_BARE)
        return fail(r, "wrong # args: should be \"subcommand name group subcommand ?word ...?\"", NULL);
    const char *name = texts[1], *group = texts[2], *last = texts[3];
    if (!check_name(r, name) || !check_name(r, group) || !check_name(r, last)) return false;
    size_t glen = strlen(group), llen = strlen(last);
    char  *sub = keep(r->set, glen + llen + 2);
    if (!sub) return nomem(r);
    memcpy(sub, group, glen);
    sub[glen] = ' ';
    memcpy(sub + glen + 1, last, llen + 1);
    if (!command_name(r, name, sub)) return false;
    const char *specs[DGX_TCL_WORDS_MAX];
    uint32_t    count;
    if (!expand_specs(r, texts + 4, n - 4, specs, &count, DGX_TCL_WORDS_MAX)) return false;
    return add_command(r, name, sub, specs, count, NULL) != NULL;
}

/* class name type: the instances of a class, whose objects are of a kind of references of the file */
static bool line_class(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n != 3) return fail(r, "wrong # args: should be \"class name type\"", NULL);
    const char *name = texts[1];
    if (!identifier(name)) return fail(r, "the name of class \"", name, "\" is no name in C", NULL);
    for (uint32_t i = 0; i < set->nclasses; i++) {
        const dgxt_tcmd_class_t *o = set->classes[i];
        if (strcmp(o->desc.name, name)) continue;
        if (o->file == r->file) return fail(r, "class \"", name, "\" is described twice", NULL);
        return fail(r, "class \"", name, "\" is described in both ", set->files[o->file], " and ", set->files[r->file], NULL);
    }
    const dgxt_tcmd_type_t *type = type_of(r, texts[2]);
    if (!type) return fail(r, "the type \"", texts[2], "\" of class \"", name, "\" is described before in the file by no line type", NULL);
    dgxt_tcmd_class_t *c = keep(set, sizeof *c);
    if (!c || !room(set->m, (void **)&set->classes, set->nclasses, &set->classes_cap, sizeof *set->classes)) return nomem(r);
    *c = (dgxt_tcmd_class_t){
        .desc = {.name = name, .type = &type->desc, .subs = NULL, .count = 0},
          .type = type, .file = r->file, .line = r->line
    };
    set->classes[set->nclasses++] = c;
    return true;
}

/* options name option ...: a group of options and flags, which @name stands for among the words of a description */
static bool line_options(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n < 3) return fail(r, "wrong # args: should be \"options name option ?option ...?\"", NULL);
    const char *name = texts[1];
    if (!identifier(name)) return fail(r, "the name of options \"", name, "\" is no name in C", NULL);
    if (group_of(r, name)) return fail(r, "options \"", name, "\" are described twice", NULL);
    if (n - 2 > DGX_TCL_WORDS_MAX) return fail(r, "too many words: a command describes at most 64", NULL);
    /* each read as a word, for its errors here, and an option or a flag; a command that names the group reads them again */
    r->probe = true;
    for (uint32_t i = 2; i < n; i++) {
        dgx_tcl_word_t w;
        bool ok = read_word(r, texts[i], strlen(texts[i]), &w);
        if (ok && !(w.flags & DGX_TCL_WORD_OPTION)) ok = fail(r, "options \"", name, "\" has a word that is no option: \"", texts[i], "\"", NULL);
        for (uint32_t j = 2; ok && j < i; j++) {
            dgx_tcl_word_t o;
            read_word(r, texts[j], strlen(texts[j]), &o);
            if (!strcmp(o.name, w.name)) ok = fail(r, "two words are named \"", w.name, "\"", NULL);
        }
        if (!ok) {
            r->probe = false;
            return false;
        }
    }
    r->probe = false;
    const char **specs = keep(set, (n - 2) * sizeof *specs);
    if (!specs || !room(set->m, (void **)&set->groups, set->ngroups, &set->groups_cap, sizeof *set->groups)) return nomem(r);
    memcpy(specs, texts + 2, (n - 2) * sizeof *specs);
    set->groups[set->ngroups++] = (dgxt_tcmd_group_t){name, specs, n - 2, r->file};
    return true;
}

/* instance class subcommand ?word ...?: a subcommand of the instances of a class, its first word the object */
static bool line_instance(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    if (n < 3 || words[2].kind != DGXT_WORD_BARE) return fail(r, "wrong # args: should be \"instance class subcommand ?word ...?\"", NULL);
    const char              *name = texts[1], *sub = texts[2];
    const dgxt_tcmd_class_t *cls = class_of(r, name);
    if (!cls) return fail(r, "no class \"", name, "\" is described before in the file", NULL);
    if (!check_name(r, sub)) return false;
    if (dgxt_tcmd_isub(r->set, name, strlen(name), sub, strlen(sub)))
        return fail(r, "subcommand \"", sub, "\" of class \"", name, "\" is described twice", NULL);
    /* the object first */
    const char *specs[DGX_TCL_WORDS_MAX];
    uint32_t    count;
    if (!expand_specs(r, texts + 3, n - 3, specs, &count, DGX_TCL_WORDS_MAX - 1)) return false;
    return add_command(r, name, sub, specs, count, cls) != NULL;
}

/*
 * constructor class ?word ...?: the class is one of objects, each a command
 * of its own, which class new and class create name make by this
 * description; its first word, the name of the object, is the
 * interpreter's.
 */
static bool line_constructor(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    if (n < 2) return fail(r, "wrong # args: should be \"constructor class ?word ...?\"", NULL);
    const char              *name = texts[1];
    const dgxt_tcmd_class_t *cls  = class_of(r, name);
    if (!cls) return fail(r, "no class \"", name, "\" is described before in the file", NULL);
    for (uint32_t i = 0; i < r->set->nisubs; i++)
        if (!r->set->isubs[i].cmd.sub && !strcmp(r->set->isubs[i].cmd.name, name))
            return fail(r, "class \"", name, "\" has one constructor, described once", NULL);
    const char *specs[DGX_TCL_WORDS_MAX];
    uint32_t    count;
    if (!expand_specs(r, texts + 2, n - 2, specs, &count, DGX_TCL_WORDS_MAX - 1)) return false;
    return add_command(r, name, NULL, specs, count, cls) != NULL;
}

/*
 * callback class method ?word ...?: a method C calls on the objects of a
 * class of objects, which a class of the scripts below it defines, its
 * words texts, each named
 */
static bool line_callback(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    if (n < 3) return fail(r, "wrong # args: should be \"callback class method ?word ...?\"", NULL);
    const char        *name = texts[1], *method = texts[2];
    dgxt_tcmd_class_t *cls = (dgxt_tcmd_class_t *)class_of(r, name);
    if (!cls) return fail(r, "no class \"", name, "\" is described before in the file", NULL);
    if (!identifier(method)) return fail(r, "the name of method \"", method, "\" is no name of letters, digits and _", NULL);
    if (n - 3 > DGX_TCL_WORDS_MAX) return fail(r, "too many words: a method C calls takes at most 64", NULL);
    for (uint32_t i = 0; i < cls->desc.ncallbacks; i++)
        if (!strcmp(cls->desc.callbacks[i].name, method)) return fail(r, "method \"", method, "\" of class \"", name, "\" is described twice", NULL);
    for (uint32_t i = 3; i < n; i++) {
        if (!identifier(texts[i])) return fail(r, "the name of word \"", texts[i], "\" is no name of letters, digits and _", NULL);
        for (uint32_t j = 3; j < i; j++)
            if (!strcmp(texts[i], texts[j])) return fail(r, "two words are named \"", texts[i], "\"", NULL);
    }
    /* the lines of the class so far and this one, kept anew: a class has few */
    uint32_t                 count = cls->desc.ncallbacks;
    dgx_tcl_callback_line_t *all   = keep(r->set, (count + 1) * sizeof *all);
    const char             **names = n > 3 ? keep(r->set, (n - 3) * sizeof *names) : NULL;
    if (!all || (n > 3 && !names)) return nomem(r);
    if (count) memcpy(all, cls->desc.callbacks, count * sizeof *all);
    if (n > 3) memcpy(names, texts + 3, (n - 3) * sizeof *names);
    all[count]           = (dgx_tcl_callback_line_t){method, names, n - 3};
    cls->desc.callbacks  = all;
    cls->desc.ncallbacks = count + 1;
    if (!cls->call_line) cls->call_line = r->line;
    return true;
}

/*
 * prefix name: the beginning of the functions of the commands below it, as
 * far as the next line prefix. The first is that of the set as well: of its
 * table, its types and its constants.
 */
static bool line_prefix(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    if (n != 2) return fail(r, "wrong # args: should be \"prefix name\"", NULL);
    if (!identifier(texts[1])) return fail(r, "the prefix \"", texts[1], "\" is no beginning of a name in C", NULL);
    if (!r->prefix && (r->set->count > r->first || r->set->nisubs > r->first_isub))
        return fail(r, "the first line prefix comes after a command: it goes above them all", NULL);
    r->prefix = texts[1];
    if (!r->set->prefix) r->set->prefix = r->prefix;
    return true;
}

/* functions template: how the functions of the commands are named, for the whole file */
static bool line_functions(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    if (n != 2) return fail(r, "wrong # args: should be \"functions template\"", NULL);
    if (r->functions) return fail(r, "the functions are named twice", NULL);
    if (r->set->count > r->first || r->set->nisubs > r->first_isub)
        return fail(r, "the line functions comes after a command: it goes above them all", NULL);
    for (const char *t = texts[1]; *t;) {
        const char *piece = t, *letters;
        size_t      len   = template_next(&t, &letters);
        if (!len && !ident_char(*letters, false))
            return fail(r, "the functions \"", texts[1], "\" have a character no name in C has", NULL);
        if (!len || (len == 1 && strchr("pcs", *letters)) || (len == 2 && !memcmp(letters, "ss", 2))) continue;
        char *bad = keep(r->set, (size_t)(t - piece) + 1);
        if (!bad) return nomem(r);
        memcpy(bad, piece, (size_t)(t - piece));
        bad[t - piece] = 0;
        return fail(r, "the functions \"", texts[1], "\" have \"", bad, "\": must be %p, %c, %s, or %ss", NULL);
    }
    r->functions = texts[1];
    return true;
}

/* include header: the header that declares the types of the structures, for the C file of the set */
static bool line_include(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n != 2) return fail(r, "wrong # args: should be \"include header\"", NULL);
    const char *h       = texts[1];
    size_t      len     = strlen(h);
    bool        bracket = len && h[0] == '<';
    bool        ok      = len > (bracket ? 2u : 0u) && bracket == (h[len - 1] == '>');
    for (size_t i = bracket; ok && i < len - bracket; i++)
        ok = h[i] != '"' && h[i] != '\\' && h[i] != '<' && h[i] != '>' && (unsigned char)h[i] >= ' ';
    if (!ok) return fail(r, "bad header \"", h, "\": a file name, or one in <>", NULL);
    if (!room(set->m, (void **)&set->includes, set->nincludes, &set->includes_cap, sizeof *set->includes)) return nomem(r);
    set->includes[set->nincludes++] = h;
    return true;
}

/* the bytes of a field of each kind but string */
static const uint8_t field_sizes[DGX_TCL_FIELD_KINDS] = {
    [DGX_TCL_FIELD_INT8] = 1,   [DGX_TCL_FIELD_INT16] = 2,  [DGX_TCL_FIELD_INT32] = 4, [DGX_TCL_FIELD_UINT8] = 1,
    [DGX_TCL_FIELD_UINT16] = 2, [DGX_TCL_FIELD_UINT32] = 4, [DGX_TCL_FIELD_FLOAT] = 4, [DGX_TCL_FIELD_BOOL] = 1,
    [DGX_TCL_FIELD_INT64] = 8,
};

#define FIELD_KINDS_TEXT "\": must be int8, int16, int32, int64, uint8, uint16, uint32, float, bool, or string"

/* reads a field of a structure, {name kind} or {name string n} */
static bool read_field(reader_t *r, const char *spec, dgx_tcl_field_t *f)
{
    const char **e;
    uint32_t     n;
    if (!split(r, spec, strlen(spec), &e, &n)) return false;
    if (n < 2) return fail(r, "a field needs a name and a kind: \"", spec, "\"", NULL);
    if (!identifier(e[0])) return fail(r, "the name of field \"", e[0], "\" is no name in C", NULL);
    int kind = -1;
    for (int k = 0; k < DGX_TCL_FIELD_KINDS; k++)
        if (!strcmp(dgxt_field_kinds[k], e[1])) kind = k;
    if (kind < 0) return fail(r, "bad kind \"", e[1], FIELD_KINDS_TEXT, NULL);
    *f = (dgx_tcl_field_t){.name = e[0], .kind = (uint8_t)kind, .size = field_sizes[kind]};
    if (kind != DGX_TCL_FIELD_STRING) return n == 2 || fail(r, "too many words in field \"", spec, "\"", NULL);
    if (n != 3) return fail(r, "a field of the kind string needs its size in bytes: {", e[0], " string 16}", NULL);
    dgxt_num_t num;
    if (dgxt_num_parse(e[2], strlen(e[2]), &num) != DGXT_NUM_INT || num.i < 1 || num.i > UINT16_MAX)
        return fail(r, "bad size \"", e[2], "\" of field \"", e[0], "\": must be an integer from 1 to 65535, the NUL included", NULL);
    f->size = (uint16_t)num.i;
    return true;
}

/* whether a text is a type of C: names, as struct settings, separated by single spaces */
static bool ctype_name(const char *s)
{
    if (!*s || *s == ' ') return false;
    for (const char *p = s; *p; p++)
        if (*p == ' ' ? p[1] == ' ' || !p[1] : !ident_char(*p, p == s || p[-1] == ' ')) return false;
    return true;
}

/* struct name ctype field ...: a structure of the program, seen by scripts as the global variable name */
static bool line_struct(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n < 4) return fail(r, "wrong # args: should be \"struct name type field ?field ...?\"", NULL);
    const char *name = texts[1];
    if (!identifier(name)) return fail(r, "the name of struct \"", name, "\" is no name in C", NULL);
    if (!ctype_name(texts[2])) return fail(r, "the type \"", texts[2], "\" of struct \"", name, "\" is no type in C", NULL);
    for (uint32_t i = 0; i < set->nstructs; i++) {
        const dgxt_tcmd_struct_t *o = &set->structs[i];
        if (strcmp(o->desc.name, name)) continue;
        if (o->file == r->file) return fail(r, "struct \"", name, "\" is described twice", NULL);
        return fail(r, "struct \"", name, "\" is described in both ", set->files[o->file], " and ", set->files[r->file], NULL);
    }
    uint32_t nf = n - 3;
    if (nf > DGXT_MAX_FIELDS) return fail(r, "too many fields in struct \"", name, "\" (more than 255)", NULL);
    dgx_tcl_field_t *f = keep(set, nf * sizeof *f);
    if (!f) return nomem(r);
    for (uint32_t i = 0; i < nf; i++) {
        if (!read_field(r, texts[3 + i], &f[i])) return false;
        for (uint32_t j = 0; j < i; j++)
            if (!strcmp(f[j].name, f[i].name)) return fail(r, "two fields are named \"", f[i].name, "\"", NULL);
    }
    if (!room(set->m, (void **)&set->structs, set->nstructs, &set->structs_cap, sizeof *set->structs)) return nomem(r);
    set->structs[set->nstructs++] = (dgxt_tcmd_struct_t){
        .desc = {.name = name, .fields = f, .count = (uint16_t)nf},
          .ctype = texts[2], .file = r->file, .line = r->line
    };
    return true;
}

static bool c_integer(const char *s);

/*
 * owner ctype ?member count? ?set?: the owner of the light contexts and the
 * calls from C, the object of the classes, a structure of C, with count
 * int32_t variables of a class in its array member; set: a function of the
 * set writes them
 */
static bool line_owner(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set   = r->set;
    bool         write = n > 2 && !strcmp(texts[n - 1], "set");
    uint32_t     m     = n - write;
    if (m != 2 && m != 4) return fail(r, "wrong # args: should be \"owner ctype ?member count? ?set?\"", NULL);
    if (write && m == 2) return fail(r, "the owner has no parameters for a function set to write: owner ctype member count set", NULL);
    if (set->owner_type) return fail(r, "the owner is described twice", NULL);
    if (!ctype_name(texts[1])) return fail(r, "the type \"", texts[1], "\" of the owner is no type in C", NULL);
    uint32_t count = 0;
    if (m == 4) {
        if (!identifier(texts[2])) return fail(r, "the member \"", texts[2], "\" of the owner is no name in C", NULL);
        dgxt_num_t num;
        if (!c_integer(texts[3]) || dgxt_num_parse(texts[3], strlen(texts[3]), &num) != DGXT_NUM_INT || num.i < 1 || num.i > 255)
            return fail(r, "the count \"", texts[3], "\" of the parameters of the owner is no integer from 1 to 255", NULL);
        count = (uint32_t)num.i;
    }
    set->owner_type    = texts[1];
    set->owner_params  = m == 4 ? texts[2] : NULL;
    set->owner_nparams = count;
    set->owner_set     = write;
    set->owner_file    = r->file;
    set->owner_line    = r->line;
    return true;
}

/* field name ?name ...?: the fields of the owner the methods of the classes read, numbered in the order of the lines */
static bool line_field(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n < 2) return fail(r, "wrong # args: should be \"field name ?name ...?\"", NULL);
    if (!set->nfields) set->fields_file = r->file;
    for (uint32_t i = 1; i < n; i++) {
        if (!identifier(texts[i])) return fail(r, "the field \"", texts[i], "\" of the owner is no name in C", NULL);
        for (uint32_t j = 0; j < set->nfields; j++)
            if (!strcmp(set->fields[j], texts[i])) return fail(r, "the field \"", texts[i], "\" of the owner is described twice", NULL);
        for (uint32_t j = 0; j < set->nconsts; j++)
            if (!set->consts[j].member && !strcmp(set->consts[j].name, texts[i]))
                return fail(r, "the field \"", texts[i], "\" of the owner has the name of a constant described before", NULL);
        if (set->nfields >= 255) return fail(r, "too many fields of the owner (more than 255)", NULL);
        if (!room(set->m, (void **)&set->fields, set->nfields, &set->fields_cap, sizeof *set->fields)) return nomem(r);
        set->fields[set->nfields++] = texts[i];
    }
    return true;
}

/* whether a text is a type of C of a pointer: names separated by single spaces, and stars, as const dgx_font_t * */
static bool pointer_type_name(const char *s)
{
    if (!*s || *s == ' ' || *s == '*') return false;
    for (const char *p = s; *p; p++) {
        if (*p == ' ') {
            if (p[1] == ' ' || !p[1]) return false;
        } else if (*p != '*' && !ident_char(*p, p == s || p[-1] == ' ' || p[-1] == '*')) return false;
    }
    return true;
}

/*
 * type name ctype ?release?: a kind of references, whose objects are pointers of ctype, let go by the function release.
 * A fourth word, for the vectors of DGX alone, names the dgxt_elements_t of their elements.
 */
static bool line_type(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n < 3 || n > 5) return fail(r, "wrong # args: should be \"type name ctype ?release?\"", NULL);
    const char *name = texts[1];
    if (!identifier(name)) return fail(r, "the name of type \"", name, "\" is no name in C", NULL);
    if (kind_of(name) >= 0 || !strcmp(name, "out") || !strcmp(name, "return"))
        return fail(r, "\"", name, "\" cannot name a type: the words of the descriptions use it", NULL);
    if (type_of(r, name)) return fail(r, "type \"", name, "\" is described twice", NULL);
    if (dgxt_tcmd_enum(set, name, strlen(name))) return fail(r, "\"", name, "\" names an enum of numbers described before", NULL);
    if (!pointer_type_name(texts[2])) return fail(r, "the type \"", texts[2], "\" of type \"", name, "\" is no type in C", NULL);
    if (n > 3 && !identifier(texts[3])) return fail(r, "the function \"", texts[3], "\" of type \"", name, "\" is no name in C", NULL);
    dgxt_tcmd_type_t *t = keep(set, sizeof *t);
    if (!t || !room(set->m, (void **)&set->types, set->ntypes, &set->types_cap, sizeof *set->types)) return nomem(r);
    *t = (dgxt_tcmd_type_t){
        .desc = {.name = name, .release = NULL},
          .ctype = texts[2], .release = n > 3 ? texts[3] : NULL, .elements = n > 4 ? texts[4] : NULL, .file = r->file, .line = r->line
    };
    set->types[set->ntypes++] = t;
    return true;
}

/* the ways of telling a failure ready-made */
static const dgxt_tcmd_errors_t ready_errors[] = {
    {"esp_err", "esp_err_t", "ESP_OK", "esp_err_to_name", "esp_err.h"},
};

/* whether a text is an integer of C in decimal: no 0 before its digits, which would make it octal */
static bool c_integer(const char *s)
{
    if (*s == '-') s++;
    if (!*s || (*s == '0' && s[1])) return false;
    for (; *s; s++)
        if (*s < '0' || *s > '9') return false;
    return true;
}

/* errors name ?ctype ok text?: how the functions bound after it tell a failure; errors none, not at all */
static bool line_errors(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n != 2 && n != 5) return fail(r, "wrong # args: should be \"errors name ?ctype ok text?\"", NULL);
    const char               *name  = texts[1];
    const dgxt_tcmd_errors_t *known = NULL;
    if (!identifier(name)) return fail(r, "the name of errors \"", name, "\" is no name in C", NULL);
    for (size_t i = 0; i < sizeof ready_errors / sizeof ready_errors[0]; i++)
        if (!strcmp(ready_errors[i].name, name)) known = &ready_errors[i];
    for (uint32_t i = 0; i < set->nerrors; i++)
        if (!strcmp(set->errors[i]->name, name)) known = set->errors[i];
    if (n == 2) {
        if (!known && strcmp(name, "none"))
            return fail(r, "unknown errors \"", name,
                        "\": must be esp_err, none, or one described with its type, its code of success and the function that names a code", NULL);
        r->errors = known;
        return true;
    }
    if (known || !strcmp(name, "none")) return fail(r, "errors \"", name, "\" is described already", NULL);
    if (!ctype_name(texts[2])) return fail(r, "the type \"", texts[2], "\" of errors \"", name, "\" is no type in C", NULL);
    if (!identifier(texts[3]) && !c_integer(texts[3]))
        return fail(r, "the code of success \"", texts[3], "\" of errors \"", name, "\" is neither a name in C nor an integer", NULL);
    if (!identifier(texts[4])) return fail(r, "the function \"", texts[4], "\" of errors \"", name, "\" is no name in C", NULL);
    dgxt_tcmd_errors_t *e = keep(set, sizeof *e);
    if (!e || !room(set->m, (void **)&set->errors, set->nerrors, &set->errors_cap, sizeof *set->errors)) return nomem(r);
    *e                          = (dgxt_tcmd_errors_t){name, texts[2], texts[3], texts[4], NULL};
    set->errors[set->nerrors++] = e;
    r->errors                   = e;
    return true;
}

const char *const dgxt_out_kinds[DGXT_OUT_KINDS] = {
    [DGXT_OUT_INT] = "int",       [DGXT_OUT_INT8] = "int8",     [DGXT_OUT_INT16] = "int16", [DGXT_OUT_INT32] = "int32", [DGXT_OUT_UINT8] = "uint8",
    [DGXT_OUT_UINT16] = "uint16", [DGXT_OUT_UINT32] = "uint32", [DGXT_OUT_FLOAT] = "float", [DGXT_OUT_BOOL] = "bool",
    [DGXT_OUT_INT64] = "int64",
};

#define OUT_KINDS_TEXT "\": must be int, int8, int16, int32, int64, uint8, uint16, uint32, float, bool, or a type described before"

/* reads {name out kind} or {name return kind}, at place of the arguments of the function, DGXT_OUT_RETURN for the result */
static bool read_out(reader_t *r, const char *const *e, uint32_t n, uint8_t at, dgxt_tcmd_out_t *o)
{
    if (n != 3) return fail(r, "a word ", e[1], " has a name and a kind: {", e[0], " ", e[1], " float}", NULL);
    if (!identifier(e[0])) return fail(r, "the name of word \"", e[0], "\" is no name in C", NULL);
    *o = (dgxt_tcmd_out_t){.name = e[0], .at = at, .kind = DGXT_OUT_KINDS};
    for (int k = 0; k < DGXT_OUT_REF; k++)
        if (!strcmp(dgxt_out_kinds[k], e[2])) o->kind = (uint8_t)k;
    if (o->kind == DGXT_OUT_KINDS && (o->type = type_of(r, e[2]))) o->kind = DGXT_OUT_REF;
    if (o->kind == DGXT_OUT_KINDS) return fail(r, "bad kind \"", e[2], "\" of word \"", e[0], OUT_KINDS_TEXT, NULL);
    return true;
}

/*
 * bind name ?subcommand? function ?word ...?: a command that calls a
 * function of a library itself. Its words are the arguments of the
 * function in order: words of the command, {t out float} a value the
 * function writes through a pointer, and {n return int} its result. What it
 * writes and its result, in the order of the line, are the result of the
 * command: one alone as it is, several as a list.
 */
static bool line_bind(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    dgxt_tcmd_t *set  = r->set;
    uint32_t     bare = 0;
    while (2 + bare < n && words[2 + bare].kind == DGXT_WORD_BARE)
        bare++;
    if (!bare) return fail(r, "wrong # args: should be \"bind name ?subcommand? function ?word ...?\"", NULL);
    if (bare > 2) return fail(r, "the words of a bound function are written in braces: {", texts[4], "}", NULL);
    const char *name = texts[1], *sub = bare == 2 ? texts[2] : NULL, *fn = texts[1 + bare];
    uint32_t    first = 2 + bare, nspecs = n - first, nin = 0, nout = 0, at = 0;
    if (!check_name(r, name) || (sub && !check_name(r, sub)) || !command_name(r, name, sub)) return false;
    if (!identifier(fn)) return fail(r, "the function \"", fn, "\" is no name in C", NULL);
    if (nspecs > DGX_TCL_WORDS_MAX) return fail(r, "too many words: a bound function takes at most 64", NULL);

    /* the words of the command apart from what the function gives */
    const char      *ins[DGX_TCL_WORDS_MAX];
    dgxt_tcmd_out_t *outs   = nspecs ? keep(set, nspecs * sizeof *outs) : NULL;
    bool             result = false;
    if (nspecs && !outs) return nomem(r);
    for (uint32_t i = 0; i < nspecs; i++) {
        const char **e;
        uint32_t     ne;
        const char  *spec = texts[first + i];
        if (!split(r, spec, strlen(spec), &e, &ne)) return false;
        bool out = ne >= 2 && !strcmp(e[1], "out"), ret = ne >= 2 && !strcmp(e[1], "return");
        if (!out && !ret) {
            ins[nin++] = spec;
            at++;
            continue;
        }
        if (ret && result) return fail(r, "a function has one result, and two words return it", NULL);
        if (!read_out(r, e, ne, ret ? DGXT_OUT_RETURN : (uint8_t)at++, &outs[nout++])) return false;
        result = result || ret;
    }
    for (uint32_t i = 0; i < nout; i++) {
        if (outs[i].kind == DGXT_OUT_REF && nout > 1)
            return fail(r, "word \"", outs[i].name, "\" gives a reference, which a bound function gives alone", NULL);
        for (uint32_t j = 0; j < i; j++)
            if (!strcmp(outs[i].name, outs[j].name)) return fail(r, "two words are named \"", outs[i].name, "\"", NULL);
    }
    dgxt_tcmd_cmd_t *d = add_command(r, name, sub, ins, nin, NULL);
    if (!d) return false;
    for (uint32_t i = 0; i < d->cmd.nwords; i++) {
        const dgx_tcl_word_t *w = &d->cmd.words[i];
        uint8_t               k = w->kind;
        if (k != DGX_TCL_ANY && k != DGX_TCL_INT && k != DGX_TCL_FLOAT && k != DGX_TCL_BOOL && k != DGX_TCL_UINT32 && k != DGX_TCL_INT64 && k != DGX_TCL_ENUM &&
            k != DGX_TCL_REF)
            return fail(r, "a bound function cannot take word \"", w->name, "\" of the kind ", kind_names[k],
                        ": a command with a function of its own can", NULL);
        for (uint32_t j = 0; j < nout; j++)
            if (!strcmp(w->name, outs[j].name)) return fail(r, "two words are named \"", w->name, "\"", NULL);
    }
    d->bind   = fn;
    d->errors = result ? NULL : r->errors;
    d->outs   = outs;
    d->nouts  = (uint8_t)nout;
    return true;
}

static dgxt_parse_status_t parse_in(reader_t *r, uint32_t pos, uint32_t end, uint32_t depth, dgxt_cmd_t *cmd);
static dgxt_parse_status_t parse_expr_in(reader_t *r, uint32_t pos, uint32_t end, uint32_t *root);

bool dgxt_tcmd_same_value(const dgxt_num_t *a, const dgxt_num_t *b)
{
    if (a->kind != b->kind) return false;
    if (a->kind == DGXT_NUM_INT) return a->i == b->i;
    return a->kind == DGXT_NUM_FLOAT && a->f == b->f;
}

/*
 * The number of a constant read before, for dgxt_fold(): none for a name
 * of two values, a constant and members. One the set has not is that of
 * the set around.
 */
static bool const_num(void *arg, const char *name, size_t len, dgxt_num_t *num)
{
    const dgxt_tcmd_t *set   = arg;
    bool               found = false, known = false;
    for (uint32_t i = 0; i < set->nconsts; i++) {
        const dgxt_tcmd_const_t *k = &set->consts[i];
        if (k->named || !same(k->name, name, len)) continue;
        known = true;
        if (k->num.kind == DGXT_NUM_NONE || (found && !dgxt_tcmd_same_value(num, &k->num))) return false;
        *num  = k->num;
        found = true;
    }
    return known || !set->around ? found : const_num((void *)set->around, name, len, num);
}

/*
 * Adds a constant, of a line const or a member of an enum given to an enum
 * declared before; with named, a member of an enum the line declares, a
 * name for its words only. Its name is a name in C, which -H may give it.
 */
static bool add_const(reader_t *r, const char *name, const char *text, bool named, bool member)
{
    dgxt_tcmd_t *set = r->set;
    if (!identifier(name)) return fail(r, "the constant \"", name, "\" is no name in C", NULL);
    /* a line const once; a member may have the name of one, the enum checks its own members */
    for (uint32_t i = 0; !member && i < set->nconsts; i++)
        if (!set->consts[i].member && !strcmp(set->consts[i].name, name)) return fail(r, "the constant \"", name, "\" is described twice", NULL);
    for (uint32_t i = 0; !member && i < set->nfields; i++)
        if (!strcmp(set->fields[i], name)) return fail(r, "the constant \"", name, "\" has the name of a field of the owner", NULL);
    if (!room(set->m, (void **)&set->consts, set->nconsts, &set->consts_cap, sizeof *set->consts)) return nomem(r);
    dgxt_tcmd_const_t *k = &set->consts[set->nconsts++];
    *k = (dgxt_tcmd_const_t){.name = name, .text = text, .named = named, .member = member, .file = r->file, .line = r->line};
    switch (dgxt_num_parse(text, strlen(text), &k->num)) {
    case DGXT_NUM_INT:
    case DGXT_NUM_FLOAT:
        break;
    default:
        k->num.kind = DGXT_NUM_NONE;
        break;
    }
    return true;
}

/*
 * enum name: an enum of numbers, a kind of words of commands that C reads as
 * int32_t and a script may write as the name of a member; enum name file:
 * one whose members each file of scripts gives at its top level; enum name
 * {member number} ...: its members, which a file of a module gives for an
 * enum a set declares, each a constant of the descriptions too, or which a
 * set gives for an enum the line declares, names for its words only.
 */
static bool line_enum(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n < 2) return fail(r, "wrong # args: should be \"enum name ?file? ?{member number} ...?\"", NULL);
    const char *name = texts[1];
    if (!identifier(name)) return fail(r, "the name of enum \"", name, "\" is no name in C", NULL);
    if (kind_of(name) >= 0 || !strcmp(name, "enum") || !strcmp(name, "file"))
        return fail(r, "\"", name, "\" cannot name an enum: the words of the descriptions use it", NULL);
    for (uint32_t i = 0; i < set->ntypes; i++)
        if (!strcmp(set->types[i]->desc.name, name)) return fail(r, "\"", name, "\" names a type described before", NULL);
    dgxt_tcmd_enum_t *e    = (dgxt_tcmd_enum_t *)dgxt_tcmd_enum(set, name, strlen(name));
    bool              decl = n == 2 || (n == 3 && !strcmp(texts[2], "file"));
    if (decl) {
        if (e) return fail(r, "enum \"", name, "\" is described twice", NULL);
        if (!room(set->m, (void **)&set->enums, set->nenums, &set->enums_cap, sizeof *set->enums)) return nomem(r);
        set->enums[set->nenums++] = (dgxt_tcmd_enum_t){.name = name, .by_file = n == 3, .file = r->file, .line = r->line};
        return true;
    }
    if (e && e->by_file) return fail(r, "the members of enum \"", name, "\" are those each file of scripts gives at its top level", NULL);
    if (e && e->given) return fail(r, "the members of enum \"", name, "\" are described twice", NULL);
    /* members of an enum declared before, by a set, are constants too; those of one the line declares only names of its words */
    bool named = !e || e->around;
    if (!e) {
        if (!room(set->m, (void **)&set->enums, set->nenums, &set->enums_cap, sizeof *set->enums)) return nomem(r);
        e  = &set->enums[set->nenums++];
        *e = (dgxt_tcmd_enum_t){.name = name, .file = r->file, .line = r->line};
    }
    if (e->around) {
        e->around = e->by_file = false;
        e->line                = r->line;
    }
    uint32_t first = set->nconsts;
    for (uint32_t i = 2; i < n; i++) {
        const char **m;
        uint32_t     nm;
        dgxt_num_t   num;
        if (!split(r, texts[i], strlen(texts[i]), &m, &nm)) return false;
        if (nm != 2) return fail(r, "a member of enum \"", name, "\" is a name and its number: {", texts[i], " 0}", NULL);
        if (dgxt_num_parse(m[1], strlen(m[1]), &num) != DGXT_NUM_INT)
            return fail(r, "the number \"", m[1], "\" of member \"", m[0], "\" of enum \"", name, "\" is no integer of 32 bits", NULL);
        /* a name of its own among the members; a constant or a member of another enum may have it */
        for (uint32_t j = first; j < set->nconsts; j++)
            if (!strcmp(set->consts[j].name, m[0])) return fail(r, "member \"", m[0], "\" of enum \"", name, "\" is described twice", NULL);
        if (!add_const(r, m[0], m[1], named, true)) return false;
    }
    e->first = first;
    e->count = set->nconsts - first;
    e->given = true;
    return true;
}

/* const name of the value of the expression of the file in [from, to), of numbers and the constants before it, folded */
static bool const_folded(reader_t *r, const char *name, uint32_t from, uint32_t to)
{
    uint32_t first = r->p.nnodes, root;
    switch (parse_expr_in(r, from, to, &root)) {
    case DGXT_PARSE_FULL:
        return nomem(r);
    case DGXT_PARSE_OK:
        break;
    default: {
        char msg[DGXT_COMPILE_ERROR_MAX];
        dgxt_parse_error(&r->p, msg, sizeof msg);
        return fail(r, "const \"", name, "\": ", msg, NULL);
    }
    }
    dgxt_num_t num;
    char       why[DGXT_COMPILE_ERROR_MAX], buf[DGXT_NUM_TEXT_MAX];
    if (!dgxt_fold(r->set->m, &r->p, first, root, const_num, r->set, &num, why, sizeof why))
        return why[0] ? fail(r, "const \"", name, "\": ", why, NULL) : nomem(r);
    size_t len  = num.kind == DGXT_NUM_INT ? dgxt_num_int_text(num.i, buf) : dgxt_num_float_text(num.f, buf);
    char  *text = keep_text(r->set, buf, len);
    return text ? add_const(r, name, text, false, false) : nomem(r);
}

/*
 * const name value: a constant every file of a module compiled with the
 * descriptions sees as $name; its value written as it is, or $(...) or
 * [expr {...}] of numbers and the constants before it, folded.
 */
static bool line_const(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    static const char form[] = "\": the value of a constant is written as it is, or as [expr {...}] of numbers and constants";
    if (n != 3) return fail(r, "wrong # args: should be \"const name value\"", NULL);
    if (texts[2]) return add_const(r, texts[1], texts[2], false, false);
    const dgxt_word_t *w = &words[2];
    const dgxt_part_t *p = &r->p.parts[w->part];
    if (w->nparts == 1 && p->kind == DGXT_PART_EXPR) return const_folded(r, texts[1], p->start, p->start + p->len);
    /* [expr {...}]: one command, expr and a word whose value is its text as written */
    if (w->nparts != 1 || p->kind != DGXT_PART_CMD) return fail(r, "const \"", texts[1], form, NULL);
    uint32_t   start = p->start, end = p->start + p->len;
    dgxt_cmd_t cmd, after;
    if (parse_in(r, start, end, 1, &cmd) == DGXT_PARSE_FULL) return nomem(r);
    const dgxt_word_t *e = &r->p.words[cmd.word], *x = e + 1;
    char               head[5];
    bool ok = cmd.nwords == 2 && !e->expand && dgxt_parse_text(&r->p, e->part, e->nparts, head, sizeof head) == 4 && !memcmp(head, "expr", 4) &&
              !x->expand && (x->kind == DGXT_WORD_BRACE || dgxt_parse_text(&r->p, x->part, x->nparts, NULL, 0) != DGXT_PARSE_SUBST);
    if (!ok) return fail(r, "const \"", texts[1], form, NULL);
    uint32_t from = x->start + (x->kind != DGXT_WORD_BARE), to = x->start + x->len - (x->kind != DGXT_WORD_BARE);
    if (x->kind == DGXT_WORD_QUOTE)
        for (uint32_t i = 0; i < x->nparts; i++)
            if (r->p.parts[x->part + i].kind != DGXT_PART_TEXT) return fail(r, "const \"", texts[1], form, NULL);
    switch (parse_in(r, cmd.next, end, 1, &after)) {
    case DGXT_PARSE_FULL:
        return nomem(r);
    case DGXT_PARSE_OK:
        if (!after.nwords) break;
        /* fall through */
    default:
        return fail(r, "const \"", texts[1], form, NULL);
    }
    return const_folded(r, texts[1], from, to);
}

/* whether a set of names of the declarations is given by a word of the kind new described before */
static bool decl_set(const dgxt_tcmd_t *set, const char *name)
{
    for (uint32_t i = 0; i < set->ndecls; i++)
        for (uint32_t j = 0; j < set->decls[i].nwords; j++)
            if (set->decls[i].words[j].kind == DGXT_DECL_NEW && !strcmp(set->decls[i].words[j].set, name)) return true;
    return false;
}

#define DECL_KINDS_TEXT                                                                                                                             \
    "\": must be any, int, method, {method set}, {new set}, {enum word ...}, a set a word {new set} gives before, or an enum of numbers described " \
    "before"

/* a word of a declaration: name, {name kind}, and the kinds of more words, {name enum word ...}, {name method set}, {name new set} */
static bool decl_word(reader_t *r, const char *spec, dgxt_tcmd_dword_t *w, bool last, const dgxt_tcmd_dword_t *words, uint32_t nwords)
{
    const char **e;
    uint32_t     n;
    if (!split(r, spec, strlen(spec), &e, &n)) return false;
    if (!n || !identifier(e[0])) return fail(r, "the name of word \"", n ? e[0] : spec, "\" is no name in C", NULL);
    *w = (dgxt_tcmd_dword_t){.name = e[0], .kind = DGXT_DECL_ANY};
    for (uint32_t i = 0; i < nwords; i++)
        if (!strcmp(words[i].name, w->name)) return fail(r, "two words are named \"", w->name, "\"", NULL);
    if (!strcmp(w->name, "args")) {
        if (!last) return fail(r, "word \"args\", the words left, is the last", NULL);
        w->rest = true;
    }
    if (n == 1) return true;
    const char *kind = e[1];
    if (!strcmp(kind, "enum")) {
        if (n < 3) return fail(r, "a word of the kind enum names its words: {", w->name, " enum word ...}", NULL);
        w->kind    = DGXT_DECL_ENUM;
        w->values  = e + 2;
        w->nvalues = n - 2;
        return true;
    }
    if (!strcmp(kind, "method") || !strcmp(kind, "new")) {
        bool method = kind[0] == 'm';
        if (n > 3 || (!method && n != 3)) return fail(r, "bad kind \"", spec, DECL_KINDS_TEXT, NULL);
        if (n == 3 && (!identifier(e[2]) || dgxt_tcmd_enum(r->set, e[2], strlen(e[2])) || !strcmp(e[2], "any") || !strcmp(e[2], "int") ||
                       !strcmp(e[2], "method") || !strcmp(e[2], "new") || !strcmp(e[2], "enum")))
            return fail(r, "\"", e[2], "\" cannot name a set of names: no name in C, or a word of the descriptions", NULL);
        if (n == 3 && method && !decl_set(r->set, e[2])) return fail(r, "no word {name new ", e[2], "} of a declaration is described before", NULL);
        w->kind = method ? DGXT_DECL_METHOD : DGXT_DECL_NEW;
        w->set  = n == 3 ? e[2] : NULL;
        if (w->rest && !method) return fail(r, "the words left, args, cannot each be a new name", NULL);
        return true;
    }
    if (n > 2) return fail(r, "bad kind \"", spec, DECL_KINDS_TEXT, NULL);
    const dgxt_tcmd_enum_t *en = enum_of(r, kind);
    if (!strcmp(kind, "any")) w->kind = DGXT_DECL_ANY;
    else if (!strcmp(kind, "int")) w->kind = DGXT_DECL_INT;
    else if (en) {
        w->kind = DGXT_DECL_NUMBERS;
        w->e    = (uint32_t)(en - r->set->enums);
    } else if (decl_set(r->set, kind)) {
        w->kind = DGXT_DECL_NAME;
        w->set  = kind;
    } else return fail(r, "bad kind \"", kind, DECL_KINDS_TEXT, NULL);
    return true;
}

/*
 * declare name ?word ...?: a command a file of scripts writes at its top
 * level after a class, which says something of the class to a tool that
 * packs the modules, through dgx_tclc -p: the compiler checks its words,
 * and no code of it runs.
 */
static bool line_declare(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n)
{
    (void)words;
    dgxt_tcmd_t *set = r->set;
    if (n < 2) return fail(r, "wrong # args: should be \"declare name ?word ...?\"", NULL);
    const char *name = texts[1];
    if (!check_name(r, name)) return false;
    if (dgxt_core_find(name, strlen(name)) >= 0) return fail(r, "\"", name, "\" is a core command and cannot be redefined", NULL);
    const dgxt_tcmd_decl_t *o = dgxt_tcmd_decl(set, name, strlen(name));
    if (o) return fail(r, "declaration \"", name, o->file == r->file ? "\" is described twice" : "\" is described in ", set->files[o->file], NULL);
    if (dgxt_tcmd_named(set, name, strlen(name), NULL)) return fail(r, "\"", name, "\" is a command described before", NULL);
    dgxt_tcmd_dword_t *w = keep(set, (n - 2 ? n - 2 : 1) * sizeof *w);
    if (!w) return nomem(r);
    for (uint32_t i = 2; i < n; i++)
        if (!decl_word(r, texts[i], &w[i - 2], i + 1 == n, w, i - 2)) return false;
    if (!room(set->m, (void **)&set->decls, set->ndecls, &set->decls_cap, sizeof *set->decls)) return nomem(r);
    set->decls[set->ndecls++] = (dgxt_tcmd_decl_t){name, w, n - 2, r->file, r->line};
    return true;
}

/* the kinds of lines, by their first word: a new kind is a new entry */
static const struct
{
    const char *name;
    bool (*read)(reader_t *r, const dgxt_word_t *words, const char *const *texts, uint32_t n);
} lines[] = {
    {"bind",        line_bind       },
    {"callback",    line_callback   },
    {"class",       line_class      },
    {"command",     line_command    },
    {"const",       line_const      },
    {"constructor", line_constructor},
    {"declare",     line_declare    },
    {"enum",        line_enum       },
    {"errors",      line_errors     },
    {"field",       line_field      },
    {"functions",   line_functions  },
    {"include",     line_include    },
    {"instance",    line_instance   },
    {"options",     line_options    },
    {"owner",       line_owner      },
    {"prefix",      line_prefix     },
    {"struct",      line_struct     },
    {"subcommand",  line_subcommand },
    {"type",        line_type       },
};

#define LINES_TEXT                                                                                                                              \
    "\": must be bind, callback, class, command, const, constructor, declare, enum, errors, field, functions, include, instance, options, " \
    "owner, prefix, struct, subcommand, "                                                                                                       \
    "or type"

/* the prefix a file has without a line prefix: tcl_, the name of the file without its folder and its extension, _ */
static const char *default_prefix(reader_t *r, const char *file)
{
    const char *base = file, *dot;
    for (const char *p = file; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    dot        = strrchr(base, '.');
    size_t len = dot ? (size_t)(dot - base) : strlen(base);
    char  *f   = keep(r->set, len + 6);
    if (!f) return NULL;
    memcpy(f, "tcl_", 4);
    for (size_t i = 0; i < len; i++)
        f[4 + i] = ident_char(base[i], false) ? base[i] : '_';
    f[4 + len] = '_';
    f[5 + len] = 0;
    return f;
}

/* the words, parts and nodes of the reader twice as many, as they were; false without memory */
static bool grow(reader_t *r)
{
    dgxt_mem_t  *m  = r->set->m;
    uint32_t     nw = r->wcap ? r->wcap * 2 : 32, np = r->pcap ? r->pcap * 2 : 64, nn = r->ncap ? r->ncap * 2 : 16;
    dgxt_word_t *w = nw <= UINT32_MAX / 4 ? dgxt_alloc(m, nw * sizeof *w) : NULL;
    dgxt_part_t *p = w && np <= UINT32_MAX / 4 ? dgxt_alloc(m, np * sizeof *p) : NULL;
    dgxt_expr_t *e = p && nn <= UINT32_MAX / 4 ? dgxt_alloc(m, nn * sizeof *e) : NULL;
    if (!e) {
        if (p) dgxt_free(m, p, np * sizeof *p);
        if (w) dgxt_free(m, w, nw * sizeof *w);
        return false;
    }
    if (r->wcap) {
        memcpy(w, r->p.words, r->wcap * sizeof *w);
        memcpy(p, r->p.parts, r->pcap * sizeof *p);
        dgxt_free(m, r->p.words, r->wcap * sizeof *w);
        dgxt_free(m, r->p.parts, r->pcap * sizeof *p);
    }
    if (r->ncap) {
        memcpy(e, r->p.nodes, r->ncap * sizeof *e);
        dgxt_free(m, r->p.nodes, r->ncap * sizeof *e);
    }
    r->p.words     = w;
    r->p.parts     = p;
    r->p.nodes     = e;
    r->p.words_cap = r->wcap = nw;
    r->p.parts_cap = r->pcap = np;
    r->p.nodes_cap = r->ncap = nn;
    return true;
}

/* parses a command of the file in [pos, end) at depth into the reader, growing its room */
static dgxt_parse_status_t parse_in(reader_t *r, uint32_t pos, uint32_t end, uint32_t depth, dgxt_cmd_t *cmd)
{
    for (;;) {
        uint32_t            nw = r->p.nwords, np = r->p.nparts;
        dgxt_parse_status_t st = dgxt_parse_command(&r->p, pos, end, depth, cmd);
        if (st != DGXT_PARSE_FULL) return st;
        r->p.nwords = nw;
        r->p.nparts = np;
        if (!grow(r)) return DGXT_PARSE_FULL;
    }
}

/* parses the expression of the file in [pos, end) into the reader, growing its room */
static dgxt_parse_status_t parse_expr_in(reader_t *r, uint32_t pos, uint32_t end, uint32_t *root)
{
    for (;;) {
        uint32_t            nw = r->p.nwords, np = r->p.nparts, nn = r->p.nnodes;
        dgxt_parse_status_t st = dgxt_parse_expr(&r->p, pos, end, 2, root);
        if (st != DGXT_PARSE_FULL) return st;
        r->p.nwords = nw;
        r->p.nparts = np;
        r->p.nnodes = nn;
        if (!grow(r)) return DGXT_PARSE_FULL;
    }
}

/*
 * A class with a constructor: its objects are commands of their own, by
 * the name of the class, which no command of the file has, and which no
 * command makes at a path; destroy is a method each has.
 */
static bool objects_ok(reader_t *r, const dgxt_tcmd_class_t *c)
{
    dgxt_tcmd_t *set  = r->set;
    const char  *name = c->desc.name;
    r->line           = c->line;
    for (uint32_t i = 0; i < set->count; i++) {
        const dgx_tcl_command_t *d = &set->cmds[i].cmd;
        if (!strcmp(d->name, name)) {
            r->line = set->cmds[i].line;
            return fail(r, "\"", name, "\" is a class of objects, which makes them by \"", name, " new\" and \"", name, " create\", and no command",
                        NULL);
        }
        for (uint32_t j = 0; j < d->nwords; j++)
            if (d->words[j].kind == DGX_TCL_NEW && d->words[j].cls == &c->desc) {
                r->line = set->cmds[i].line;
                return fail(r, "class \"", name, "\" has a constructor: its objects are named by \"", name,
                            " create\", and no command makes them at paths", NULL);
            }
    }
    for (uint32_t j = 0; j < set->nisubs; j++)
        if (!strcmp(set->isubs[j].cmd.name, name) && set->isubs[j].cmd.sub && !strcmp(set->isubs[j].cmd.sub, "destroy")) {
            r->line = set->isubs[j].line;
            return fail(r, "class \"", name, "\" has a constructor: destroy is a method every object has, which no line describes", NULL);
        }
    return true;
}

bool dgxt_tcmd_read(dgxt_tcmd_t *set, const char *name, const char *text, size_t len, dgxt_compile_error_t *err)
{
    reader_t r = {.set = set, .err = err, .file = set->nfiles, .first = set->count, .first_isub = set->nisubs, .first_class = set->nclasses};
    memset(err, 0, sizeof *err);
    err->file = r.file;
    if (len > UINT32_MAX - 1) return fail(&r, "file too large", NULL);
    const char *fname = keep_text(set, name, strlen(name));
    if (!fname || !room(set->m, (void **)&set->files, set->nfiles, &set->files_cap, sizeof *set->files)) return nomem(&r);
    set->files[set->nfiles++] = fname;
    set->prefix               = NULL;

    dgxt_parse_init(&r.p, text, (uint32_t)len);
    uint32_t pos = 0;
    bool     ok  = true;
    uint32_t ncmds = set->count, nisubs = set->nisubs; /* those whose functions have their names */
    while (ok) {
        dgxt_cmd_t cmd;
        r.p.nwords             = 0;
        r.p.nparts             = 0;
        r.p.nnodes             = 0;
        dgxt_parse_status_t st = parse_in(&r, pos, r.p.len, 0, &cmd);
        if (st == DGXT_PARSE_FULL) {
            ok = nomem(&r);
            break;
        }
        if (st == DGXT_PARSE_ERROR) {
            r.line = dgxt_parse_line(&r.p, r.p.err_pos);
            char msg[DGXT_COMPILE_ERROR_MAX];
            dgxt_parse_error(&r.p, msg, sizeof msg);
            ok = fail(&r, msg, NULL);
            break;
        }
        if (!cmd.nwords) break;
        r.line = dgxt_parse_line(&r.p, cmd.start);
        pos    = cmd.next;

        /* the values of the words, which a description writes as they are; the reader of the line tells of too many */
        uint32_t     n     = cmd.nwords;
        const char **texts = keep(set, n * sizeof *texts);
        if (!texts) {
            ok = nomem(&r);
            break;
        }
        for (uint32_t i = 0; ok && i < n; i++) {
            const dgxt_word_t *w = &r.p.words[cmd.word + i];
            size_t             l = dgxt_parse_text(&r.p, w->part, w->nparts, NULL, 0);
            /* the value of a line const may be [expr {...}], which line_const() folds */
            if (i == 2 && l == DGXT_PARSE_SUBST && !w->expand && !strcmp(texts[0], "const")) {
                texts[i] = NULL;
                continue;
            }
            if (w->expand || l == DGXT_PARSE_SUBST) {
                ok = fail(&r, "a description has no substitutions and no {*}", NULL);
                break;
            }
            char *t = keep(set, l + 1);
            if (!t) {
                ok = nomem(&r);
                break;
            }
            dgxt_parse_text(&r.p, w->part, w->nparts, t, l);
            t[l]     = 0;
            texts[i] = t;
        }
        if (!ok) break;
        size_t k = 0;
        while (k < sizeof lines / sizeof lines[0] && strcmp(lines[k].name, texts[0]))
            k++;
        if (k == sizeof lines / sizeof lines[0]) ok = fail(&r, "unknown line \"", texts[0], LINES_TEXT, NULL, NULL, NULL);
        else ok = lines[k].read(&r, &r.p.words[cmd.word], texts, n);
        /* the functions of the commands of the line, by the prefix that holds here */
        while (ok && (ncmds < set->count || nisubs < set->nisubs)) {
            const bool       instance = ncmds == set->count;
            dgxt_tcmd_cmd_t *d        = instance ? &set->isubs[nisubs++] : &set->cmds[ncmds++];
            if (!set->prefix) set->prefix = default_prefix(&r, name);
            const char *prefix = r.prefix ? r.prefix : set->prefix;
            if (!prefix) ok = nomem(&r);
            else if (r.functions) ok = (d->fname = template_name(&r, prefix, &d->cmd, instance)) != NULL;
            else if (!(d->fname = function_name(&r, prefix, &d->cmd, instance))) ok = nomem(&r);
        }
    }
    if (r.wcap) {
        dgxt_free(set->m, r.p.words, r.wcap * sizeof(dgxt_word_t));
        dgxt_free(set->m, r.p.parts, r.pcap * sizeof(dgxt_part_t));
    }
    if (r.ncap) dgxt_free(set->m, r.p.nodes, r.ncap * sizeof(dgxt_expr_t));
    if (!ok) return false;

    /* the names in C, which must not meet in the whole file */
    if (!set->prefix && !(set->prefix = default_prefix(&r, name))) return nomem(&r);
    const size_t   plen = strlen(set->prefix);
    const uint32_t all  = set->count - r.first + set->nisubs - r.first_isub;
    ncmds               = set->count - r.first;
    for (uint32_t i = 0; i < all; i++) {
        const dgxt_tcmd_cmd_t *d = i < ncmds ? &set->cmds[r.first + i] : &set->isubs[r.first_isub + i - ncmds];
        r.line                   = d->line;
        if (!strncmp(d->fname, set->prefix, plen) && !strcmp(d->fname + plen, "commands"))
            return fail(&r, "the function ", d->fname, " of \"", d->cmd.sub ? d->cmd.sub : d->cmd.name,
                        "\" would have the name of the table of the set", NULL);
        for (uint32_t j = 0; j < i; j++) {
            const dgxt_tcmd_cmd_t *o = j < ncmds ? &set->cmds[r.first + j] : &set->isubs[r.first_isub + j - ncmds];
            if (!strcmp(o->fname, d->fname)) {
                return fail(&r, "two commands would have the function ", d->fname, " in C: a line functions can name them by all their words",
                            NULL);
            }
        }
    }
    /* the subcommands of each class of the file, in the order of their names; the constructor of a class of objects */
    for (uint32_t i = r.first_class; i < set->nclasses; i++) {
        dgxt_tcmd_class_t *c     = set->classes[i];
        uint32_t           count = 0;
        for (uint32_t j = r.first_isub; j < set->nisubs; j++) {
            const dgxt_tcmd_cmd_t *d = &set->isubs[j];
            if (strcmp(d->cmd.name, c->desc.name)) continue;
            if (d->cmd.sub) {
                count++;
                continue;
            }
            dgx_tcl_command_t *ctor = keep(set, sizeof *ctor);
            if (!ctor) return nomem(&r);
            *ctor        = d->cmd;
            c->desc.ctor = ctor;
        }
        if (c->desc.ctor && !objects_ok(&r, c)) return false;
        /* the methods C calls are those of objects, whose pointers their constructor gives */
        if (c->call_line && !c->desc.ctor) {
            r.line = c->call_line;
            return fail(&r, "class \"", c->desc.name, "\" calls methods of objects, and has no line constructor that makes them", NULL);
        }
        if (!count) continue;
        dgx_tcl_command_t *subs = keep(set, count * sizeof *subs);
        if (!subs) return nomem(&r);
        c->desc.count = 0;
        for (uint32_t j = r.first_isub; j < set->nisubs; j++) {
            if (strcmp(set->isubs[j].cmd.name, c->desc.name) || !set->isubs[j].cmd.sub) continue;
            uint32_t at = c->desc.count++;
            for (; at && strcmp(subs[at - 1].sub, set->isubs[j].cmd.sub) > 0; at--)
                subs[at] = subs[at - 1];
            subs[at] = set->isubs[j].cmd;
        }
        c->desc.subs = subs;
    }
    return true;
}

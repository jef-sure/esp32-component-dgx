/*
 * cdesc.c
 *
 *  What the compiler and the executor both read from the description of a
 *  command in C: its words of enums and its options found by text, and the
 *  messages made from it, worded as Tcl 8.6 words them; the subcommands of
 *  the classes of instances; and the forms of the texts of references and
 *  of the paths of instances, which both check.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* a text being written: up to cap - 1 bytes kept, all counted */
typedef struct
{
    char  *out;
    size_t cap, len;
} put_t;

static void put(put_t *p, const char *text, size_t len)
{
    for (size_t i = 0; i < len; i++, p->len++)
        if (p->len + 1 < p->cap) p->out[p->len] = text[i];
}

static void put_str(put_t *p, const char *text)
{
    put(p, text, strlen(text));
}

/* ends the text; one cut to fit ends with "..." after its last whole word */
static size_t done(put_t *p)
{
    if (!p->cap) return p->len;
    if (p->len < p->cap) {
        p->out[p->len] = 0;
        return p->len;
    }
    if (p->cap < 5) {
        p->out[p->cap - 1] = 0;
        return p->len;
    }
    /* room for "..." and the NUL, back to the space before the word that was cut */
    size_t n = p->cap - 4;
    while (n > 0 && p->out[n - 1] != ' ')
        n--;
    if (!n) n = p->cap - 4;
    memcpy(p->out + n, "...", 4);
    return p->len;
}

const char *dgxt_cdesc_enum_word(const dgx_tcl_word_t *w, uint32_t n, size_t *len)
{
    const char *v = w->values;
    for (uint32_t i = 0; i < n; i++)
        v += strlen(v) + 1;
    *len = strlen(v);
    return v;
}

int dgxt_cdesc_enum_find(const dgx_tcl_word_t *w, const char *text, size_t len)
{
    const char *v     = w->values;
    int         found = -1, count = 0;
    /* an empty text names no word, as Tcl_GetIndexFromObj takes it: bad of one word, ambiguous of several */
    if (!len) return w->nvalues > 1 ? -2 : -1;
    for (uint32_t i = 0; i < w->nvalues; i++) {
        size_t n = strlen(v);
        if (len <= n && !memcmp(v, text, len)) {
            if (len == n) return (int)i;
            found = (int)i;
            count++;
        }
        v += n + 1;
    }
    return count == 1 && len ? found : count ? -2 : -1;
}

int dgxt_cdesc_option_find(const dgx_tcl_command_t *c, const char *text, size_t len)
{
    if (len < 2 || text[0] != '-') return -1;
    for (uint32_t i = 0; i < c->nwords; i++) {
        const dgx_tcl_word_t *w = &c->words[i];
        if ((w->flags & DGX_TCL_WORD_OPTION) && strlen(w->name) == len - 1 && !memcmp(w->name, text + 1, len - 1)) return (int)i;
    }
    return -1;
}

/* the names of a list joined as Tcl_GetIndexFromObj joins them: a, a or b, a, b, or c */
static void put_choices(put_t *p, const char *const *names, const char *values, uint32_t count, const char *dash)
{
    for (uint32_t i = 0; i < count; i++) {
        const char *name = names ? names[i] : values;
        if (i) put_str(p, count > 2 ? (i + 1 == count ? ", or " : ", ") : " or ");
        put_str(p, dash);
        put_str(p, name);
        if (!names) values += strlen(values) + 1;
    }
}

size_t dgxt_cdesc_enum_error(const dgx_tcl_word_t *w, const char *text, size_t len, bool ambiguous, char *out, size_t cap)
{
    put_t p = {out, cap, 0};
    put_str(&p, ambiguous ? "ambiguous " : "bad ");
    put_str(&p, w->name);
    put_str(&p, " \"");
    put(&p, text, len);
    put_str(&p, "\": must be ");
    put_choices(&p, NULL, w->values, w->nvalues, "");
    return done(&p);
}

size_t dgxt_cdesc_option_error(const dgx_tcl_command_t *c, const char *text, size_t len, char *out, size_t cap)
{
    put_t       p = {out, cap, 0};
    const char *names[DGX_TCL_WORDS_MAX];
    uint32_t    n = 0;
    for (uint32_t i = 0; i < c->nwords; i++)
        if (c->words[i].flags & DGX_TCL_WORD_OPTION) names[n++] = c->words[i].name;
    put_str(&p, "bad option \"");
    put(&p, text, len);
    if (!n) put_str(&p, "\": the command has no options");
    else {
        put_str(&p, "\": must be ");
        put_choices(&p, names, NULL, n, "-");
    }
    return done(&p);
}

const char *dgxt_cdesc_sub_word(const dgxt_sub_match_t *m, const char *sub, size_t *len)
{
    if (m->skip && strncmp(sub, m->group, m->skip)) return NULL;
    sub += m->skip;
    const char *space = strchr(sub, ' ');
    *len              = space ? (size_t)(space - sub) : strlen(sub);
    return sub;
}

bool dgxt_cdesc_sub_try(dgxt_sub_match_t *m, const dgx_tcl_command_t *d)
{
    size_t      len, flen;
    const char *word = d->sub ? dgxt_cdesc_sub_word(m, d->sub, &len) : NULL, *found;
    if (!word || m->whole || len < m->len || memcmp(word, m->text, m->len)) return false;
    /* another subcommand of the group found */
    if (m->found && (found = dgxt_cdesc_sub_word(m, m->found->sub, &flen)) && flen == len && !memcmp(found, word, len)) return false;
    m->whole   = len == m->len;
    m->matches = m->whole ? 1 : m->matches + 1;
    if (m->matches > 1) return false;
    m->found = d;
    return true;
}

size_t dgxt_cdesc_sub_group(const char *sub, size_t skip)
{
    const char *space = strchr(sub + skip, ' ');
    return space ? (size_t)(space + 1 - sub) : 0;
}

size_t dgxt_cdesc_sub_error(const char *const *subs, uint32_t count, size_t skip, const char *text, size_t len, char *out, size_t cap)
{
    /* the subcommands of a group stand together in the order of the names, and its word is told once */
    uint32_t words = 0;
    size_t   n, last = 0;
    for (uint32_t i = 0; i < count; i++) {
        n = strcspn(subs[i] + skip, " ");
        words += !i || n != last || memcmp(subs[i - 1] + skip, subs[i] + skip, n);
        last = n;
    }
    put_t p = {out, cap, 0};
    put_str(&p, "unknown or ambiguous subcommand \"");
    put(&p, text, len);
    put_str(&p, "\": must be ");
    /* as Tcl lists the subcommands of an ensemble: a comma before the or, even of two */
    for (uint32_t i = 0, told = 0; i < count; i++) {
        n = strcspn(subs[i] + skip, " ");
        if (i && n == last && !memcmp(subs[i - 1] + skip, subs[i] + skip, n)) continue;
        if (told) put_str(&p, told + 1 == words ? ", or " : ", ");
        put(&p, subs[i] + skip, n);
        last = n;
        told++;
    }
    return done(&p);
}

/* the usage of a command under a name, its words from word from on; with bare, the name stands alone, with no subcommand after it */
static size_t usage_from(const dgx_tcl_command_t *c, const char *name, size_t nlen, uint32_t from, bool bare, char *out, size_t cap)
{
    put_t p = {out, cap, 0};
    put_str(&p, "wrong # args: should be \"");
    if (name) put(&p, name, nlen);
    else put_str(&p, c->name);
    if (c->sub && !bare) {
        put_str(&p, " ");
        put_str(&p, c->sub);
    }
    for (uint32_t i = from; i < c->nwords; i++) {
        const dgx_tcl_word_t *w = &c->words[i];
        /* the object of an instance and the options given are no words a call writes */
        if (dgxt_word_hidden(w)) continue;
        put_str(&p, " ");
        if (w->flags & DGX_TCL_WORD_FLAG) {
            put_str(&p, "?-");
            put_str(&p, w->name);
            put_str(&p, "?");
        } else if (w->flags & DGX_TCL_WORD_OPTION) {
            put_str(&p, "?-");
            put_str(&p, w->name);
            put_str(&p, " value?");
        } else if (w->kind == DGX_TCL_ARGS) {
            /* as a procedure gives its args */
            put_str(&p, "?");
            put_str(&p, strcmp(w->name, "args") ? w->name : "arg");
            put_str(&p, " ...?");
        } else if (w->flags & DGX_TCL_WORD_OPTIONAL) {
            put_str(&p, "?");
            put_str(&p, w->name);
            put_str(&p, "?");
        } else put_str(&p, w->name);
    }
    put_str(&p, "\"");
    return done(&p);
}

size_t dgxt_cdesc_usage_as(const dgx_tcl_command_t *c, const char *name, size_t nlen, char *out, size_t cap)
{
    return usage_from(c, name, nlen, 0, false, out, cap);
}

size_t dgxt_cdesc_usage(const dgx_tcl_command_t *c, char *out, size_t cap)
{
    return usage_from(c, NULL, 0, 0, false, out, cap);
}

size_t dgxt_cdesc_usage_self(const dgx_tcl_command_t *c, bool next, char *out, size_t cap)
{
    /* my publish topic, as TclOO names a method my calls; next topic; the object of the method, or the name of a new one, written by no call */
    return usage_from(c, next ? "next" : "my", next ? 4 : 2, 1, next, out, cap);
}

size_t dgxt_cdesc_usage_ctor(const dgx_tcl_command_t *c, const char *cls, size_t clen, bool create, char *out, size_t cap)
{
    char   name[DGXT_COMPILE_ERROR_MAX / 2];
    size_t n = cls ? clen : strlen(c->name);
    if (n > sizeof name - 8) n = sizeof name - 8;
    memcpy(name, cls ? cls : c->name, n);
    memcpy(name + n, create ? " create" : " new", create ? 7 : 4);
    return usage_from(c, name, n + (create ? 7 : 4), !create, false, out, cap);
}

const dgx_tcl_command_t *dgxt_cdesc_class_method(const dgx_tcl_class_t *cls, const char *text, size_t len)
{
    /* by halving, the subcommands being in the order of their names */
    uint32_t lo = 0, hi = cls->count;
    while (lo < hi) {
        uint32_t    mid = lo + (hi - lo) / 2;
        const char *sub = cls->subs[mid].sub;
        size_t      n = strlen(sub), k = len < n ? len : n;
        int         c = memcmp(text, sub, k);
        if (!c) c = (len > n) - (len < n);
        if (!c) return &cls->subs[mid];
        if (c > 0) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

size_t dgxt_cdesc_method_error(const char *const *names, uint32_t count, const char *text, size_t len, char *out, size_t cap)
{
    put_t p = {out, cap, 0};
    put_str(&p, "unknown method \"");
    put(&p, text, len);
    put_str(&p, "\": must be ");
    /* as TclOO lists the methods of an object: a, b or c */
    for (uint32_t i = 0; i < count; i++) {
        if (i) put_str(&p, i + 1 == count ? " or " : ", ");
        put_str(&p, names[i]);
    }
    return done(&p);
}

size_t dgxt_cdesc_class_method_error(const dgx_tcl_class_t *cls, const char *text, size_t len, char *out, size_t cap)
{
    const char *names[DGX_TCL_WORDS_MAX + 1];
    uint32_t    n       = 0;
    bool        destroy = false;
    /* destroy, which every object has, among the subcommands in the order of their names; at most DGX_TCL_WORDS_MAX of them */
    for (uint32_t i = 0; i < cls->count && n < DGX_TCL_WORDS_MAX; i++) {
        if (!destroy && strcmp(cls->subs[i].sub, "destroy") > 0) names[n++] = "destroy", destroy = true;
        names[n++] = cls->subs[i].sub;
    }
    if (!destroy) names[n++] = "destroy";
    return dgxt_cdesc_method_error(names, n, text, len, out, cap);
}

const dgx_tcl_command_t *dgxt_cdesc_class_sub(const dgx_tcl_class_t *cls, const char *text, size_t len, bool *ambiguous)
{
    const dgx_tcl_command_t *found = NULL;
    uint32_t                 count = 0;
    *ambiguous                     = false;
    for (uint32_t i = 0; i < cls->count; i++) {
        const char *sub = cls->subs[i].sub;
        size_t      n   = strlen(sub);
        if (len > n || memcmp(sub, text, len)) continue;
        if (len == n) return &cls->subs[i];
        found = &cls->subs[i];
        count++;
    }
    /* an empty text begins every subcommand: it names the only one, as Tcl takes the subcommand of an ensemble */
    *ambiguous = count > 1;
    return count == 1 ? found : NULL;
}

size_t dgxt_cdesc_class_sub_error(const dgx_tcl_class_t *cls, const char *text, size_t len, char *out, size_t cap)
{
    put_t p = {out, cap, 0};
    put_str(&p, "unknown or ambiguous subcommand \"");
    put(&p, text, len);
    if (!cls->count) {
        put_str(&p, "\": the class ");
        put_str(&p, cls->name);
        put_str(&p, " has no subcommands");
        return done(&p);
    }
    put_str(&p, "\": must be ");
    /* in the order of their names, which that of the table is */
    for (uint32_t i = 0; i < cls->count; i++) {
        if (i) put_str(&p, i + 1 == cls->count ? ", or " : ", ");
        put_str(&p, cls->subs[i].sub);
    }
    return done(&p);
}

/* ---- Structures in C ---------------------------------------------------- */

const char *const dgxt_field_kinds[DGX_TCL_FIELD_KINDS] = {
    [DGX_TCL_FIELD_INT8] = "int8",   [DGX_TCL_FIELD_INT16] = "int16",   [DGX_TCL_FIELD_INT32] = "int32",
    [DGX_TCL_FIELD_UINT8] = "uint8", [DGX_TCL_FIELD_UINT16] = "uint16", [DGX_TCL_FIELD_UINT32] = "uint32",
    [DGX_TCL_FIELD_FLOAT] = "float", [DGX_TCL_FIELD_BOOL] = "bool",     [DGX_TCL_FIELD_STRING] = "string",
    [DGX_TCL_FIELD_INT64] = "int64",
};

size_t dgxt_cstruct_field_error(const dgx_tcl_struct_t *d, const char *name, size_t nlen, const char *text, size_t len, char *out, size_t cap)
{
    put_t p = {out, cap, 0};
    put_str(&p, "bad field \"");
    put(&p, text, len);
    put_str(&p, "\" of ");
    put(&p, name, nlen);
    put_str(&p, ": must be ");
    for (uint32_t i = 0; i < d->count; i++) {
        if (i) put_str(&p, d->count > 2 ? (i + 1 == d->count ? ", or " : ", ") : " or ");
        put_str(&p, d->fields[i].name);
    }
    return done(&p);
}

/* ---- Texts of references ------------------------------------------------ */

static bool name_char(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_';
}

static bool begins_0x(const char *part, size_t len)
{
    return len >= 2 && part[0] == '0' && part[1] == 'x';
}

dgxt_ref_form_t dgxt_ref_form(const char *text, size_t len, size_t *klen, uintptr_t *addr, bool *hex_part)
{
    size_t parts = 0, first = 0;
    *hex_part = false;
    if (len < 2 || text[0] != '&') return DGXT_REF_NONE;
    /* parts of letters, digits and _ joined by dots, none empty */
    for (size_t i = 1, start = 1; i <= len; i++) {
        if (i < len && text[i] != '.') {
            if (!name_char(text[i])) return DGXT_REF_NONE;
            continue;
        }
        if (i == start) return DGXT_REF_NONE;
        *hex_part = *hex_part || begins_0x(text + start, i - start);
        if (!parts++) first = i;
        start = i + 1;
    }
    if (!*hex_part) return DGXT_REF_NAME;
    /* the text of one without a name: a type, then 0x and the address in hex as a pointer prints, no 0 before it */
    const char *hex = text + first + 3;
    size_t      n   = len - first - 3;
    if (parts != 2 || begins_0x(text + 1, first - 1) || !n || n > 2 * sizeof(uintptr_t) || *hex == '0') return DGXT_REF_NONE;
    uintptr_t a = 0;
    for (size_t i = 0; i < n; i++) {
        char ch = hex[i];
        if (ch >= '0' && ch <= '9') a = a << 4 | (uintptr_t)(ch - '0');
        else if (ch >= 'a' && ch <= 'f') a = a << 4 | (uintptr_t)(ch - 'a' + 10);
        else return DGXT_REF_NONE;
    }
    *klen = first - 1;
    *addr = a;
    return DGXT_REF_AUTO;
}

bool dgxt_type_name_ok(const char *name)
{
    if (!name || !*name) return false;
    for (; *name; name++)
        if (!name_char(*name)) return false;
    return true;
}

dgxt_path_form_t dgxt_path_form(const char *text, size_t len)
{
    if (!len || text[0] != '.') return DGXT_PATH_NONE;
    if (len == 1) return DGXT_PATH_ROOT;
    /* parts of letters, digits and _ after dots, none empty */
    for (size_t i = 1, start = 1; i <= len; i++) {
        if (i < len && text[i] != '.') {
            if (!name_char(text[i])) return DGXT_PATH_NONE;
            continue;
        }
        if (i == start) return DGXT_PATH_NONE;
        start = i + 1;
    }
    return DGXT_PATH;
}

bool dgxt_path_like(const char *text, size_t len)
{
    if (!len || text[0] != '.') return false;
    for (size_t i = 1; i < len; i++)
        if (text[i] == ' ' || (text[i] >= '\t' && text[i] <= '\r')) return false;
    return true;
}

const char *dgxt_path_bad(const char *text, size_t len)
{
    switch (dgxt_path_form(text, len)) {
    case DGXT_PATH:
        return NULL;
    case DGXT_PATH_ROOT:
        return "the root . is no instance a script makes";
    default:
        return "a path is a dot and parts of letters, digits and _ joined by dots, as .f.ok";
    }
}

bool dgxt_object_form(const char *text, size_t len, bool *made)
{
    size_t i = 0;
    *made    = false;
    while (i < len && name_char(text[i]))
        i++;
    if (!i) return false;
    if (i == len) return true;
    /* class#N, a name OBJ_NEW gives: the class, # and digits */
    if (text[i] != '#' || i + 1 == len) return false;
    for (size_t k = i + 1; k < len; k++)
        if (text[k] < '0' || text[k] > '9') return false;
    *made = true;
    return true;
}

const char *dgxt_object_bad_name(const char *text, size_t len)
{
    bool made;
    if (dgxt_object_form(text, len, &made) && !made) return NULL;
    return len ? "an object is named by letters, digits and _" : "object name must not be empty";
}

const char *dgxt_ref_bad_name(const char *text, size_t len)
{
    size_t    klen;
    uintptr_t addr;
    bool      hex;
    if (dgxt_ref_form(text, len, &klen, &addr, &hex) == DGXT_REF_NAME) return NULL;
    if (hex) return "no part of a name may begin with 0x, which only a reference without a name has";
    return "a reference is named & and parts of letters, digits and _ joined by dots";
}

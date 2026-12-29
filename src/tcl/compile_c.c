/*
 * compile_c.c
 *
 *  Calls of commands in C, compiled by their descriptions (tcmd.c). An
 *  option is a word written as it is and equal to one the description
 *  declares; a word that comes from a substitution is a value, the words of
 *  {*} take places of positional words, and after a word -options written
 *  as it is the words are pairs of an option and its value, sorted out when
 *  the call runs. A call whose words the compiler can lay out by the
 *  description, as most are, runs by INVOKE_C, which only converts them
 *  and calls; the others by INVOKE_C_X, which the executor lays out.
 *  Literal words are checked against their kinds here.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

/* a word of a call, as the compiler sees it */
typedef struct
{
    const char *text; /* its value when it is written as it is, else NULL */
    size_t      len;
    bool        expand;
} cword_t;

/* a word of a call sorted out: what it is, and the word of the description it gives, -1 when known only when it runs */
typedef struct
{
    uint32_t word; /* in the words of the call */
    uint8_t  tag;  /* DGXT_CWORD_* */
    int16_t  slot;
    bool     flag; /* a flag written: its value is 1, no word gives it */
} item_t;

/* the words of a call laid out */
typedef struct
{
    const dgx_tcl_command_t *d;
    cword_t                 *words;
    uint32_t                 n;
    item_t                  *items;
    uint32_t                 nitems;
    bool                     lists; /* a word of {*} takes positional places: their count is known only when it runs */
    bool                     pairs; /* -options was written */
    const char              *path;  /* a subcommand of a class: the path of the instance, word 0 of the description; else NULL */
    size_t                   plen;
    /*
     * The constructor of a class of objects: CTOR_NEW, its word 0 the name of the class in path, which gives the object a
     * name of its own; CTOR_CREATE, the name a word gives; else 0.
     */
    uint8_t ctor;
    /*
     * SELF_MY, SELF_NEXT: word 0 is the object of the method being compiled, its local 0, which my or next calls a method
     * in C of, or the constructor in C of its class with next; else 0.
     */
    uint8_t self;
} call_layout_t;

#define CTOR_NEW    1u
#define CTOR_CREATE 2u
#define SELF_MY     1u
#define SELF_NEXT   2u

/* word 0 of a call whose description names the object: the path of the call, the name of the class, or the object of the method */
static bool push_self(dgxt_comp_t *c, const call_layout_t *l)
{
    return l->self ? dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0) : dgxt_comp_push_string(c, l->path, l->plen);
}

/* the words of the description that take places, in order, those that must be given first, and args, -1 when none; from word from on */
static uint32_t places(const dgx_tcl_command_t *d, uint32_t from, uint8_t *slots, uint32_t *required, int *args)
{
    uint32_t n = 0;
    *required  = 0;
    *args      = -1;
    for (uint32_t i = from > dgxt_path_optional(d) ? from : dgxt_path_optional(d); i < d->nwords; i++) {
        const dgx_tcl_word_t *w = &d->words[i];
        if ((w->flags & DGX_TCL_WORD_OPTION) || dgxt_word_hidden(w)) continue;
        if (w->kind == DGX_TCL_ARGS) *args = (int)i;
        else {
            slots[n++] = (uint8_t)i;
            *required += !(w->flags & DGX_TCL_WORD_OPTIONAL);
        }
    }
    return n;
}

/* wrong # args of the command at pos, called by its path for a subcommand of a class, or as class new and class create */
static bool wrong_args(dgxt_comp_t *c, const call_layout_t *l, uint32_t pos)
{
    char text[DGXT_COMPILE_ERROR_MAX];
    if (l->self) dgxt_cdesc_usage_self(l->d, l->self == SELF_NEXT, text, sizeof text);
    else if (l->ctor) dgxt_cdesc_usage_ctor(l->d, NULL, 0, l->ctor == CTOR_CREATE, text, sizeof text);
    else dgxt_cdesc_usage_as(l->d, l->path, l->plen, text, sizeof text);
    return dgxt_comp_fail(c, pos, text, NULL);
}

/* whether a description has options or flags */
static bool has_options(const dgx_tcl_command_t *d)
{
    for (uint32_t i = 0; i < d->nwords; i++)
        if (d->words[i].flags & DGX_TCL_WORD_OPTION) return true;
    return false;
}

/*
 * A word of a call written as an option, -txt, which the command has not,
 * in a call whose words do not fit its description: bad option "-txt":
 * must be ..., as Tk says, rather than wrong # args.
 */
static bool bad_option(dgxt_comp_t *c, const dgx_tcl_command_t *d, const cword_t *w, uint32_t pos)
{
    char text[DGXT_COMPILE_ERROR_MAX];
    dgxt_cdesc_option_error(d, w->text, w->len, text, sizeof text);
    return dgxt_comp_fail(c, pos, text, NULL);
}

/*
 * The words of a call, up to word upto, do not fit its description. The
 * first of them written as an option is, a - and more, that is no option
 * of the command, no value given to one, and no number, as -5 in a place
 * may be, is the word to blame when the command has options; else wrong #
 * args.
 */
static bool no_fit(dgxt_comp_t *c, const call_layout_t *l, uint32_t upto, uint32_t pos)
{
    if (has_options(l->d))
        for (uint32_t i = 0; i <= upto && i < l->n; i++) {
            const cword_t *w = &l->words[i];
            dgxt_num_t     num;
            bool           value = false;
            for (uint32_t k = 0; k < l->nitems && !value; k++)
                value = l->items[k].word == i && l->items[k].tag >= DGXT_CWORD_OPTION && !l->items[k].flag;
            if (value || !w->text || w->len < 2 || w->text[0] != '-' || dgxt_cdesc_option_find(l->d, w->text, w->len) >= 0 ||
                dgxt_num_parse(w->text, w->len, &num) != DGXT_NUM_NONE)
                continue;
            return bad_option(c, l->d, w, pos);
        }
    return wrong_args(c, l, pos);
}

/* whether a word of a description is code the compiler compiles, or checks, where the command is written */
static bool is_code(const dgx_tcl_word_t *w)
{
    return w->kind == DGX_TCL_BODY || w->kind == DGX_TCL_EXPR || w->kind == DGX_TCL_SCRIPT || w->kind == DGX_TCL_CALLBACK;
}

static const char *code_name(const dgx_tcl_word_t *w)
{
    return w->kind == DGX_TCL_BODY ? "body" : w->kind == DGX_TCL_EXPR ? "expression" : w->kind == DGX_TCL_SCRIPT ? "script" : "callback";
}

/*
 * Sorts the words of a call out: options, pairs, words in their places; an
 * error of their count when it is known. written: the words of a call
 * written in a script, whose options are those written as they are; the
 * words of a callback are laid out as when it runs, each in its place but
 * for the pairs after -options. After {*} the places of the words are known
 * only when they run, but for a word of code that is the last place and
 * the last word, which is compiled where it is written.
 */
static bool lay_out(dgxt_comp_t *c, call_layout_t *l, uint32_t pos, bool written)
{
    const dgx_tcl_command_t *d = l->d;
    uint8_t                  slots[DGX_TCL_WORDS_MAX];
    uint32_t                 required, npos = 0, known = 0;
    int                      args;
    uint32_t                 nplaces = places(d, l->ctor == CTOR_NEW, slots, &required, &args);
    bool                     path    = dgxt_path_optional(d); /* the first word in a place may still be the path */
    l->nitems                        = 0;
    l->lists = l->pairs = false;
    for (uint32_t i = 0; i < l->n; i++) {
        const cword_t *w    = &l->words[i];
        item_t        *item = &l->items[l->nitems++];
        *item               = (item_t){.word = i, .tag = DGXT_CWORD_POS, .slot = -1};
        if (l->pairs) {
            item->tag = w->expand ? DGXT_CWORD_PAIR_LIST : DGXT_CWORD_PAIR;
            continue;
        }
        if (w->text && w->len == 8 && !memcmp(w->text, "-options", 8)) {
            l->pairs = true;
            l->nitems--;
            continue;
        }
        int k = written && w->text ? dgxt_cdesc_option_find(d, w->text, w->len) : -1;
        if (k >= 0) {
            item->tag  = (uint8_t)(DGXT_CWORD_OPTION + (unsigned)k);
            item->slot = (int16_t)k;
            if (d->words[k].flags & DGX_TCL_WORD_FLAG) {
                item->flag = true;
                continue;
            }
            if (i + 1 == l->n) return dgxt_comp_fail(c, pos, "value for \"", w->text, "\" missing", NULL);
            if (l->words[i + 1].expand) return dgxt_comp_fail(c, pos, "the value of option \"", w->text, "\" cannot come from {*}", NULL);
            item->word = ++i;
            continue;
        }
        if (w->expand) {
            /* the path, if it is there, is the first of the words of {*}, told when the call runs */
            path      = false;
            item->tag = DGXT_CWORD_POS_LIST;
            if (!l->lists) known = npos;
            l->lists = true;
            continue;
        }
        if (l->lists) {
            /* with every place filled before {*}, a word after it can only be one of the words left over */
            if (args >= 0 && known == nplaces) item->slot = (int16_t)args;
            continue;
        }
        if (path) {
            /* a word from a substitution, or one written as a path is, is the path: options are written as they are */
            path = false;
            if (!w->text || dgxt_path_like(w->text, w->len)) {
                item->tag  = DGXT_CWORD_OPTION;
                item->slot = 0;
                continue;
            }
        }
        if (npos < nplaces) item->slot = slots[npos++];
        else if (args >= 0) item->slot = (int16_t)args;
        else return no_fit(c, l, i, pos);
    }
    if (!l->lists && npos < required) return no_fit(c, l, l->n, pos);
    if (!l->lists || !written) return true;
    /* the words of code among the places {*} may reach */
    int      code  = -1;
    uint32_t ncode = 0;
    for (uint32_t i = known; i < nplaces; i++)
        if (is_code(&d->words[slots[i]])) code = slots[i], ncode++;
    if (!ncode) return true;
    item_t *last = l->nitems ? &l->items[l->nitems - 1] : NULL;
    if (ncode > 1 || code != slots[nplaces - 1] || args >= 0 || !last || last->tag != DGXT_CWORD_POS || last->slot >= 0) {
        return dgxt_comp_fail(c, pos, "{*} cannot come before the ", code_name(&d->words[code]), " of \"", d->name, d->sub ? " " : "",
                              d->sub ? d->sub : "", "\" unless it is the last word", NULL);
    }
    last->slot = (int16_t)code;
    return true;
}

/* an integer of a literal, an error unless it is one */
static bool literal_int(dgxt_comp_t *c, const char *text, size_t len, bool u32, int32_t *v, uint32_t pos)
{
    dgxt_num_t num;
    switch (u32 ? dgxt_num_parse_u32(text, len, &num) : dgxt_num_parse(text, len, &num)) {
    case DGXT_NUM_INT:
        *v = num.i;
        return true;
    case DGXT_NUM_OVERFLOW:
        return dgxt_comp_fail(c, pos, "integer overflow", NULL);
    default:
        return dgxt_comp_fail(c, pos, "expected integer but got \"", text, "\"", NULL);
    }
}

static bool literal_int64(dgxt_comp_t *c, const char *text, size_t len, int64_t *v, uint32_t pos)
{
    dgxt_num_t num;
    switch (dgxt_num_parse_64(text, len, v, &num)) {
    case DGXT_NUM_INT:
        return true;
    case DGXT_NUM_OVERFLOW:
        return dgxt_comp_fail(c, pos, "integer overflow", NULL);
    default:
        return dgxt_comp_fail(c, pos, "expected integer but got \"", text, "\"", NULL);
    }
}

static bool literal_float(dgxt_comp_t *c, const char *text, size_t len, float *v, uint32_t pos)
{
    dgxt_num_t num;
    switch (dgxt_num_parse(text, len, &num)) {
    case DGXT_NUM_INT:
        *v = (float)num.i;
        return true;
    case DGXT_NUM_FLOAT:
        if (num.f != num.f) return dgxt_comp_fail(c, pos, dgxt_num_status_text(DGXT_NUM_ERR_NAN), NULL);
        *v = num.f;
        return true;
    case DGXT_NUM_OVERFLOW:
        return dgxt_comp_fail(c, pos, "integer overflow", NULL);
    default:
        return dgxt_comp_fail(c, pos, "expected floating-point number but got \"", text, "\"", NULL);
    }
}

static bool literal_bool(dgxt_comp_t *c, const char *text, size_t len, bool *v, uint32_t pos)
{
    switch (dgxt_num_bool(text, len)) {
    case DGXT_BOOL_TRUE:
        *v = true;
        return true;
    case DGXT_BOOL_FALSE:
        *v = false;
        return true;
    case DGXT_BOOL_NAN:
        return dgxt_comp_fail(c, pos, dgxt_num_status_text(DGXT_NUM_ERR_NAN), NULL);
    case DGXT_BOOL_OVERFLOW:
        return dgxt_comp_fail(c, pos, "integer overflow", NULL);
    default:
        return dgxt_comp_fail(c, pos, "expected boolean value but got \"", text, "\"", NULL);
    }
}

static bool literal_enum(dgxt_comp_t *c, const dgx_tcl_word_t *w, const char *text, size_t len, int *v, uint32_t pos)
{
    *v = dgxt_cdesc_enum_find(w, text, len);
    if (*v >= 0) return true;
    char msg[DGXT_COMPILE_ERROR_MAX];
    dgxt_cdesc_enum_error(w, text, len, *v == -2, msg, sizeof msg);
    return dgxt_comp_fail(c, pos, msg, NULL);
}

/* a literal of a reference: its text, a name or one of a reference without a name, or the empty string of a word that may be left out */
static bool literal_ref(dgxt_comp_t *c, const dgx_tcl_word_t *w, const char *text, size_t len, uint32_t pos)
{
    size_t    klen;
    uintptr_t a;
    bool      hex;
    if (dgxt_ref_form(text, len, &klen, &a, &hex) != DGXT_REF_NONE || (!len && (w->flags & DGX_TCL_WORD_OPTIONAL))) return true;
    /* the path of an instance, or an object the module makes, whose class may be of the type, which the executor tells */
    if (dgxt_path_form(text, len) == DGXT_PATH || dgxt_comp_object(c, text, len) || dgxt_comp_later(c)) return true;
    char   quoted[DGXT_COMPILE_ERROR_MAX / 2];
    size_t n = len < sizeof quoted ? len : sizeof quoted - 1;
    memcpy(quoted, text, n);
    quoted[n] = 0;
    return dgxt_comp_fail(c, pos, "expected reference to ", w->type->name, " but got \"", quoted, "\"", NULL);
}

/*
 * A literal path of an instance a command makes, or the name of an object
 * of a class with a constructor: the module makes it, of the class of the
 * word, which a call of it anywhere calls
 */
static bool literal_path(dgxt_comp_t *c, const dgx_tcl_word_t *w, const char *text, size_t len, uint32_t pos)
{
    if (w->cls->ctor) {
        const char *bad = dgxt_object_bad_name(text, len);
        if (!bad) return dgxt_comp_declare(c, text, len, w->cls, pos);
        char   quoted[DGXT_COMPILE_ERROR_MAX / 2];
        size_t n = len < sizeof quoted ? len : sizeof quoted - 1;
        memcpy(quoted, text, n);
        quoted[n] = 0;
        return dgxt_comp_fail(c, pos, "can't create object \"", quoted, "\": ", bad, NULL);
    }
    const char *why = dgxt_path_bad(text, len);
    if (!why) return dgxt_comp_declare(c, text, len, w->cls, pos);
    char   quoted[DGXT_COMPILE_ERROR_MAX / 2];
    size_t n = len < sizeof quoted ? len : sizeof quoted - 1;
    memcpy(quoted, text, n);
    quoted[n] = 0;
    return dgxt_comp_fail(c, pos, "bad path \"", quoted, "\": ", why, NULL);
}

/* a literal of the kind bytes, an error at its first character above U+00FF, as when it runs */
static bool literal_bytes(dgxt_comp_t *c, const char *text, size_t len, uint32_t pos)
{
    size_t chars = 0;
    for (size_t p = 0, step; p < len; p += step, chars++) {
        uint32_t cp;
        step = dgxt_utf8_get(text + p, len - p, &cp);
        if (cp <= 0xff) continue;
        char num[DGXT_NUM_TEXT_MAX], ch[DGXT_UTF8_MAX + 1], hex[] = "U+000000";
        dgxt_num_int_text((int32_t)chars, num);
        memcpy(ch, text + p, step);
        ch[step] = 0;
        for (int k = 0; k < 6; k++)
            hex[7 - k] = "0123456789ABCDEF"[cp >> 4 * k & 15];
        return dgxt_comp_fail(c, pos, "expected byte sequence but character ", num, " was '", ch, "' (", hex, ")", NULL);
    }
    return true;
}

/* checks a literal word against the kind of word w of the description */
static bool check_literal(dgxt_comp_t *c, const dgx_tcl_word_t *w, const char *text, size_t len, uint32_t pos)
{
    int32_t  i;
    int64_t  wide;
    float    f;
    bool     b;
    int      e;
    uint32_t list;
    switch (w->kind) {
    case DGX_TCL_INT:
    case DGX_TCL_UINT32:
        return literal_int(c, text, len, w->kind == DGX_TCL_UINT32, &i, pos);
    case DGX_TCL_INT64:
        return literal_int64(c, text, len, &wide, pos);
    case DGX_TCL_FLOAT:
        return literal_float(c, text, len, &f, pos);
    case DGX_TCL_BOOL:
        return literal_bool(c, text, len, &b, pos);
    case DGX_TCL_ENUM:
        return literal_enum(c, w, text, len, &e, pos);
    case DGX_TCL_LIST:
        return dgxt_comp_split(c, text, len, pos, &list);
    case DGX_TCL_CALLBACK:
        /* checked as the call was laid out, which wrote the names of members in it as numbers (compile_call) */
        return true;
    case DGX_TCL_REF:
        return literal_ref(c, w, text, len, pos);
    case DGX_TCL_NEW:
        return literal_path(c, w, text, len, pos);
    case DGX_TCL_PROC:
        return dgxt_comp_proc_word(c, text, len, pos);
    case DGX_TCL_METHOD: {
        uint16_t n;
        return dgxt_comp_method_word(c, text, len, pos, &n);
    }
    case DGX_TCL_BYTES:
        return literal_bytes(c, text, len, pos);
    case DGX_TCL_ARGS:
        /* each of the words left over an integer, a member of an enum already its number */
        return !(w->flags & DGX_TCL_WORD_INTS) || literal_int(c, text, len, false, &i, pos);
    default:
        return true;
    }
}

/* pushes an integer as the compiler pushes literals: in a byte when it fits */
static bool push_int(dgxt_comp_t *c, int32_t v)
{
    if (v >= INT8_MIN && v <= INT8_MAX) return dgxt_comp_emit8(c, DGXT_I_PUSH_INT, (uint8_t)v);
    return dgxt_comp_emit32(c, DGXT_I_PUSH_I32, v);
}

static bool push_float(dgxt_comp_t *c, float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof bits);
    return dgxt_comp_emit32(c, DGXT_I_PUSH_FLOAT, (int32_t)bits);
}

/* pushes a constant text converted to the kind of word w; an enum as its number, or as its text when enum_text */
static bool push_const(dgxt_comp_t *c, const dgx_tcl_word_t *w, const char *text, size_t len, bool enum_text, uint32_t pos)
{
    int32_t  i;
    int64_t  wide;
    float    f;
    bool     b;
    int      e;
    uint32_t k;
    switch (w->kind) {
    case DGX_TCL_INT:
    case DGX_TCL_UINT32:
        return literal_int(c, text, len, w->kind == DGX_TCL_UINT32, &i, pos) && push_int(c, i);
    case DGX_TCL_INT64:
        /* one past 32 bits goes as its text, which the call reads */
        if (!literal_int64(c, text, len, &wide, pos)) return false;
        return wide == (int32_t)wide ? push_int(c, (int32_t)wide) : dgxt_comp_push_string(c, text, len);
    case DGX_TCL_FLOAT:
        return literal_float(c, text, len, &f, pos) && push_float(c, f);
    case DGX_TCL_BOOL:
        return literal_bool(c, text, len, &b, pos) && push_int(c, b);
    case DGX_TCL_ENUM:
        if (enum_text) return dgxt_comp_push_string(c, text, len);
        return literal_enum(c, w, text, len, &e, pos) && push_int(c, e);
    case DGX_TCL_LIST:
    case DGX_TCL_CALLBACK:
    case DGX_TCL_ARGS:
        if (!len) return dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
        if (!dgxt_comp_list_const(c, text, len, &k)) return false;
        if (k == UINT32_MAX) return dgxt_comp_push_string(c, text, len);
        return dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, (uint16_t)k);
    case DGX_TCL_VALUE:
        return dgxt_comp_push_text(c, text, len);
    case DGX_TCL_PROC: {
        /* the number of the name of the procedure, -1 for none; as its text where the executor lays the words out */
        uint16_t n;
        if (enum_text) return dgxt_comp_push_string(c, text, len);
        if (!len) return push_int(c, -1);
        return dgxt_comp_proc_name(c, text, len, &n) && push_int(c, n);
    }
    case DGX_TCL_METHOD: {
        /* the number of the name of the method, a method of the module or a place of the tables of the classes, laid out or not */
        uint16_t n;
        return dgxt_comp_method_word(c, text, len, pos, &n) && push_int(c, n);
    }
    case DGX_TCL_PHRASE:
        /* its number, however the words are laid out */
        return dgxt_comp_phrase(c, text, len, pos, &i) && push_int(c, i);
    default:
        /* text that a command reads as text is kept a string, which needs no memory when it runs */
        return dgxt_comp_push_string(c, text, len);
    }
}

/*
 * The cell of a number for word w: of text, len bytes written as they are
 * or the default of w, or of the zero of its kind when text is NULL. false
 * when w takes no number, or text is none of its kind, whose error the
 * push of the word then gives.
 */
static bool cell_of(const dgx_tcl_word_t *w, const char *text, size_t len, dgxt_ucell_t *cell)
{
    dgxt_num_t num = {.kind = DGXT_NUM_INT, .i = 0};
    int        e;
    *cell = (dgxt_ucell_t){.kind = DGXT_CELL_INT, .bits = 0};
    switch (w->kind) {
    case DGX_TCL_INT:
    case DGX_TCL_UINT32:
    case DGX_TCL_INT64:
        if (text && (w->kind == DGX_TCL_UINT32 ? dgxt_num_parse_u32(text, len, &num) : dgxt_num_parse(text, len, &num)) != DGXT_NUM_INT) return false;
        cell->bits = (uint32_t)num.i;
        return true;
    case DGX_TCL_FLOAT: {
        float f = 0.0f;
        if (text) {
            dgxt_num_kind_t k = dgxt_num_parse(text, len, &num);
            if (k == DGXT_NUM_INT) f = (float)num.i;
            else if (k == DGXT_NUM_FLOAT && num.f == num.f) f = num.f;
            else return false;
        }
        cell->kind = DGXT_CELL_FLOAT;
        memcpy(&cell->bits, &f, sizeof f);
        return true;
    }
    case DGX_TCL_BOOL:
        if (!text) return true;
        e = dgxt_num_bool(text, len);
        if (e != DGXT_BOOL_TRUE && e != DGXT_BOOL_FALSE) return false;
        cell->bits = e == DGXT_BOOL_TRUE;
        return true;
    case DGX_TCL_ENUM:
        if (!text) return true;
        e = dgxt_cdesc_enum_find(w, text, len);
        if (e < 0) return false;
        cell->bits = (uint32_t)e;
        return true;
    case DGX_TCL_PHRASE:
        /* none; the number of a phrase written is pushed */
        cell->bits = (uint32_t)-1;
        return !len;
    default:
        return false;
    }
}

/*
 * The words of a call laid out in order that end it with numbers written as
 * they are, flags written, numbers left out, or the options given, given:
 * their cells, from word *numbers of the description on, which is the
 * count of words when there are none.
 */
static void number_cells(const call_layout_t *l, uint32_t given, dgxt_ucell_t *cells, uint32_t *numbers)
{
    const dgx_tcl_command_t *d  = l->d;
    uint32_t                 at = l->nitems;
    *numbers                    = d->nwords;
    for (uint32_t s = d->nwords; s-- > 0;) {
        const dgx_tcl_word_t *w    = &d->words[s];
        const item_t         *item = at && l->items[at - 1].slot == (int)s ? &l->items[--at] : NULL;
        bool                  ok;
        if (w->kind == DGX_TCL_ARGS || w->kind == DGX_TCL_SELF) return;
        if (w->kind == DGX_TCL_GIVEN) {
            cells[s] = (dgxt_ucell_t){.kind = DGXT_CELL_INT, .bits = given};
            *numbers = s;
            continue;
        }
        if (!item) ok = cell_of(w, w->def, w->def ? strlen(w->def) : 0, &cells[s]);
        else if (item->flag) ok = cell_of(w, "1", 1, &cells[s]);
        else ok = l->words[item->word].text && cell_of(w, l->words[item->word].text, l->words[item->word].len, &cells[s]);
        if (!ok) return;
        *numbers = s;
    }
}

/* pushes the value a word of the description takes when the call leaves it out */
static bool push_default(dgxt_comp_t *c, const dgx_tcl_word_t *w, uint32_t pos)
{
    if (w->def) return push_const(c, w, w->def, strlen(w->def), false, pos);
    switch (w->kind) {
    case DGX_TCL_INT:
    case DGX_TCL_UINT32:
    case DGX_TCL_BOOL:
    case DGX_TCL_ENUM:
    case DGX_TCL_INT64:
        return push_int(c, 0);
    case DGX_TCL_PHRASE:
        return push_int(c, -1);
    case DGX_TCL_FLOAT:
        return push_float(c, 0.0f);
    default:
        return dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
    }
}

/* pushes word i of the call for word w of the description, or as it is when w is NULL */
static bool push_word(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const cword_t *cw, const dgx_tcl_word_t *w, bool enum_text)
{
    uint32_t pos = dgxt_comp_pos(c, cmd, i);
    if (w && (w->kind == DGX_TCL_BODY || w->kind == DGX_TCL_EXPR || w->kind == DGX_TCL_SCRIPT)) {
        static const char *const what[] = {[DGX_TCL_BODY] = "body", [DGX_TCL_EXPR] = "expression", [DGX_TCL_SCRIPT] = "script"};
        static const uint8_t     kind[] = {[DGX_TCL_BODY] = DGXT_BLOCK_BODY, [DGX_TCL_EXPR] = DGXT_BLOCK_EXPR, [DGX_TCL_SCRIPT] = DGXT_BLOCK_SCRIPT};
        /* a script made while a script runs is a list, which runs as one command */
        if (w->kind == DGX_TCL_SCRIPT && !cw->text) {
            dgxt_comp_by_name(c, NULL, 0, NULL, 0, pos);
            return dgxt_comp_push(c, cmd, i, false);
        }
        return dgxt_comp_code_block(c, cmd, i, (dgxt_block_kind_t)kind[w->kind], what[w->kind]);
    }
    if (!cw->text && w && w->kind == DGX_TCL_VAR) dgxt_comp_finds_vars(c);
    if (cw->text && w && w->kind == DGX_TCL_VAR && !dgxt_comp_check_var(c, cw->text, cw->len, false, pos)) return false;
    if (!cw->text && w && w->kind == DGX_TCL_METHOD)
        return dgxt_comp_fail(c, pos, "word \"", w->name, "\" of the kind method is the name of a method written as it is", NULL);
    if (!cw->text && w && w->kind == DGX_TCL_PHRASE) return dgxt_comp_fail(c, pos, "word \"", w->name, DGXT_PHRASE_TEXT, NULL);
    if (cw->text && w) return push_const(c, w, cw->text, cw->len, enum_text, pos);
    if (cw->text) return dgxt_comp_push_text(c, cw->text, cw->len);
    /* a callback made while a script runs names its command then, and a procedure made so may be any of them */
    if (w && w->kind == DGX_TCL_CALLBACK) dgxt_comp_by_name(c, NULL, 0, NULL, 0, pos);
    if (w && w->kind == DGX_TCL_PROC) dgxt_comp_all_names(c);
    return dgxt_comp_push(c, cmd, i, w && (w->kind == DGX_TCL_LIST || w->kind == DGX_TCL_CALLBACK));
}

/* the options and flags of the description a call laid out in order gives: bit i for the i-th of them, for a word of the kind given */
static uint32_t given_mask(const call_layout_t *l)
{
    uint32_t mask = 0, bit = 0;
    for (uint32_t k = 0; k < l->d->nwords && bit < 32; k++) {
        if (!(l->d->words[k].flags & DGX_TCL_WORD_OPTION)) continue;
        for (uint32_t i = 0; i < l->nitems; i++)
            if (l->items[i].slot == (int)k) mask |= 1u << bit;
        bit++;
    }
    return mask;
}

/* whether the compiler lays the words out itself: each in its place, in the order of the description, an enum written as it is */
static bool in_order(const call_layout_t *l, uint32_t *nargs)
{
    int last = -1;
    *nargs   = 0;
    if (l->lists || l->pairs) return false;
    for (uint32_t i = 0; i < l->nitems; i++) {
        const item_t         *item = &l->items[i];
        const dgx_tcl_word_t *w    = &l->d->words[item->slot];
        bool                  args = w->kind == DGX_TCL_ARGS;
        if (item->slot < last || (item->slot == last && !args)) return false;
        /* an enum or a procedure known only when it runs is a text the executor reads */
        if ((w->kind == DGX_TCL_ENUM || w->kind == DGX_TCL_PROC) && !item->flag && !l->words[item->word].text) return false;
        *nargs += args;
        last = item->slot;
    }
    return *nargs <= DGXT_MAX_WORDS;
}

/* pushes an item of a call as INVOKE_C_X takes it */
static bool push_item(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, const call_layout_t *l, const item_t *item)
{
    const dgx_tcl_word_t *w = item->slot >= 0 ? &d->words[item->slot] : NULL;
    if (item->flag) return push_int(c, 1);
    if (item->tag == DGXT_CWORD_POS_LIST || item->tag == DGXT_CWORD_PAIR_LIST) return dgxt_comp_push(c, cmd, first + item->word, true);
    return push_word(c, cmd, first + item->word, &l->words[item->word], w && w->kind != DGX_TCL_ARGS ? w : NULL, true);
}

/*
 * The values of a run of a call joined into one list, its words gathered
 * into lists of up to 255 and the lists of {*} as they are, all joined by
 * LIST_CONCAT 255 at a time.
 */
typedef struct
{
    uint32_t pieces, words;
} pack_t;

/* room for one more piece: the pieces joined so far become one */
static bool pack_room(dgxt_comp_t *c, pack_t *p)
{
    if (p->pieces < DGXT_MAX_WORDS) return true;
    p->pieces = 1;
    return dgxt_comp_emit8(c, DGXT_I_LIST_CONCAT, DGXT_MAX_WORDS);
}

/* the words gathered become a list */
static bool pack_close(dgxt_comp_t *c, pack_t *p)
{
    uint32_t n = p->words;
    p->words   = 0;
    return !n || dgxt_comp_emit8(c, DGXT_I_LIST, (uint8_t)n);
}

/* before a word is pushed */
static bool pack_word(dgxt_comp_t *c, pack_t *p)
{
    if (p->words == DGXT_MAX_WORDS && !pack_close(c, p)) return false;
    if (!p->words++) {
        if (!pack_room(c, p)) return false;
        p->pieces++;
    }
    return true;
}

/* before a list is pushed */
static bool pack_list(dgxt_comp_t *c, pack_t *p)
{
    if (!pack_close(c, p) || !pack_room(c, p)) return false;
    p->pieces++;
    return true;
}

static bool pack_end(dgxt_comp_t *c, pack_t *p)
{
    if (!pack_close(c, p)) return false;
    if (!p->pieces) return dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
    return p->pieces == 1 || dgxt_comp_emit8(c, DGXT_I_LIST_CONCAT, (uint8_t)p->pieces);
}

/* whether an item of a call is the path that may be left out, word 0, which is no option */
static bool path_item(const dgx_tcl_command_t *d, const item_t *item)
{
    return item->tag == DGXT_CWORD_OPTION && item->slot == 0 && d->words[0].kind == DGX_TCL_NEW;
}

static bool too_many(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0),
                          "too many words in a call of a command in C: options and words in their places alternate more than 255 times", NULL);
}

/*
 * A call of more words than an instruction counts: each run of words in
 * their places becomes one list of them, and each run of options and pairs
 * one list of pairs, an option written as it is giving its name and its
 * value, a flag its name and 1. The words are still pushed in their order.
 */
static bool compile_packed(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, const call_layout_t *l, char *shape,
                           uint32_t self)
{
    uint32_t cells = self;
    for (uint32_t i = 0; i < l->nitems;) {
        bool   pairs = l->items[i].tag != DGXT_CWORD_POS && l->items[i].tag != DGXT_CWORD_POS_LIST;
        pack_t p     = {0, 0};
        /* the path that may be left out goes alone, as word 0, being no option */
        if (path_item(d, &l->items[i])) {
            if (cells == DGXT_MAX_WORDS) return too_many(c, cmd);
            if (!push_item(c, cmd, d, first, l, &l->items[i++])) return false;
            shape[cells++] = (char)DGXT_CWORD_OPTION;
            continue;
        }
        for (; i < l->nitems; i++) {
            const item_t *item = &l->items[i];
            bool          list = item->tag == DGXT_CWORD_POS_LIST || item->tag == DGXT_CWORD_PAIR_LIST;
            if ((item->tag != DGXT_CWORD_POS && item->tag != DGXT_CWORD_POS_LIST) != pairs || path_item(d, item)) break;
            if (item->tag >= DGXT_CWORD_OPTION) {
                /* an option written as it is goes as a pair: its name, then its value */
                const char *name = d->words[item->slot].name;
                if (!pack_word(c, &p) || !dgxt_comp_push_string(c, "-", 1) || !dgxt_comp_push_string(c, name, strlen(name)) ||
                    !dgxt_comp_emit8(c, DGXT_I_CONCAT, 2))
                    return false;
            }
            if (!(list ? pack_list(c, &p) : pack_word(c, &p)) || !push_item(c, cmd, d, first, l, item)) return false;
        }
        if (!pack_end(c, &p)) return false;
        if (cells == DGXT_MAX_WORDS) return too_many(c, cmd);
        shape[cells++] = (char)(pairs ? DGXT_CWORD_PAIR_LIST : DGXT_CWORD_POS_LIST);
    }
    return dgxt_comp_invoke_c(c, d, (uint8_t)cells, shape);
}

/*
 * The names and values of the words of a call laid out in l as the text of
 * a list: of its phrases, their numbers, or of its other words written as
 * they are, code left out, a flag 1, the words left over a list of them
 * unless one of them is known only when the call runs. *found tells of a
 * phrase that is not the empty text.
 */
static bool call_words(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t first, const call_layout_t *l, bool phrases, bool *found, const char **text)
{
    size_t       size  = (2 * (size_t)l->nitems + 1) * (sizeof(const char *) + sizeof(size_t)), len;
    const char **items = dgxt_alloc(dgxt_comp_mem(c), size);
    uint32_t     n     = 0;
    bool         ok    = true;
    if (!items) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0), "out of memory", NULL);
    size_t *lens = (size_t *)(void *)(items + 2 * (size_t)l->nitems + 1);
    for (uint32_t i = 0; ok && i < l->nitems; i++) {
        const item_t *item = &l->items[i];
        if (item->slot < 0) continue;
        const dgx_tcl_word_t *w  = &l->d->words[item->slot];
        const cword_t        *cw = &l->words[item->word];
        if ((w->kind == DGX_TCL_PHRASE) != phrases || is_code(w) || (!item->flag && w->kind != DGX_TCL_ARGS && !cw->text)) continue;
        items[n]     = w->name;
        lens[n]      = strlen(w->name);
        items[n + 1] = item->flag ? "1" : cw->text;
        lens[n + 1]  = item->flag ? 1 : cw->len;
        if (phrases) {
            char    num[DGXT_NUM_TEXT_MAX];
            int32_t k;
            /* a list of one number is its text, which the compiler keeps */
            const char *one = num;
            ok              = dgxt_comp_phrase(c, cw->text, cw->len, dgxt_comp_pos(c, cmd, first + item->word), &k);
            size_t m        = dgxt_num_int_text(k, num);
            ok              = ok && dgxt_comp_list_join(c, &one, &m, 1, &items[n + 1], &lens[n + 1]);
            *found          = *found || k >= 0;
        } else if (w->kind == DGX_TCL_ARGS) {
            /* the words left over: those from here to the end of their run, in the place of items not used yet */
            uint32_t m   = 0;
            bool     all = true;
            for (; i + m < l->nitems && l->items[i + m].slot == item->slot; m++) {
                const cword_t *a = &l->words[l->items[i + m].word];
                all              = all && a->text;
                items[n + 1 + m] = a->text;
                lens[n + 1 + m]  = a->len;
            }
            i += m - 1;
            if (!all) continue;
            ok = dgxt_comp_list_join(c, &items[n + 1], &lens[n + 1], m, &items[n + 1], &lens[n + 1]);
        }
        n += 2;
    }
    ok = ok && dgxt_comp_list_join(c, items, lens, n, text, &len);
    dgxt_free(dgxt_comp_mem(c), items, size);
    return ok;
}

/* tells of a call that has phrases, once it is compiled, when the calls are wanted */
static bool phrase_call(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t first, const call_layout_t *l)
{
    const char *phrases, *words;
    bool        found = false, takes = false;
    for (uint32_t k = 0; k < l->d->nwords; k++)
        takes = takes || l->d->words[k].kind == DGX_TCL_PHRASE;
    if (!takes || !dgxt_comp_phrase_calls(c)) return true;
    if (!call_words(c, cmd, first, l, true, &found, &phrases)) return false;
    return !found ||
           (call_words(c, cmd, first, l, false, &found, &words) && dgxt_comp_phrase_call(c, l->d, phrases, words, dgxt_comp_pos(c, cmd, 0)));
}

/* compiles the call whose words are in l, from word first of the command on */
/* ELEM_CALL (code.h) before a call of vector get with an index and no count, or of vector set, whose n words lie on the stack */
static bool one_element(dgxt_comp_t *c, const dgx_tcl_command_t *d, uint32_t n)
{
    if (!d->sub || strcmp(d->name, "vector")) return true;
    bool set = !strcmp(d->sub, "set");
    if (n != (set ? 3u : 2u) || (!set && strcmp(d->sub, "get"))) return true;
    return dgxt_comp_emit8(c, DGXT_I_ELEM_CALL, set);
}

static bool compile_call(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, call_layout_t *l, char *shape)
{
    uint32_t       pos   = dgxt_comp_pos(c, cmd, 0), nargs;
    const cword_t *words = l->words;
    if (!lay_out(c, l, pos, true)) return false;
    /* the name of a member of an enum of numbers written for a word of its kind: its number; in a callback as well */
    for (uint32_t i = 0; i < l->nitems; i++) {
        const item_t *item = &l->items[i];
        cword_t      *cw   = &l->words[item->word];
        uint32_t      at   = dgxt_comp_pos(c, cmd, first + item->word);
        if (item->slot < 0 || item->flag || !cw->text) continue;
        if (d->words[item->slot].kind == DGX_TCL_CALLBACK ? !dgxt_comp_callback(c, &cw->text, &cw->len, at)
                                                          : !dgxt_comp_enum_word(c, &d->words[item->slot], &cw->text, &cw->len, at))
            return false;
    }
    /* the literal words of known places checked, wherever they lie */
    for (uint32_t i = 0; i < l->nitems; i++) {
        const item_t *item = &l->items[i];
        if (item->slot >= 0 && !item->flag && words[item->word].text &&
            !check_literal(c, &d->words[item->slot], words[item->word].text, words[item->word].len, dgxt_comp_pos(c, cmd, first + item->word)))
            return false;
    }

    if (in_order(l, &nargs)) {
        /* each word of the description in its place: what the call gives, else its default; the numbers that end it as cells */
        dgxt_ucell_t cells[DGX_TCL_WORDS_MAX];
        uint32_t     at = 0, numbers, given = given_mask(l);
        number_cells(l, given, cells, &numbers);
        for (uint32_t s = 0; s < numbers; s++) {
            const dgx_tcl_word_t *w = &d->words[s];
            if (w->kind == DGX_TCL_SELF || (!s && l->ctor == CTOR_NEW)) {
                if (!push_self(c, l)) return false;
                continue;
            }
            if (w->kind == DGX_TCL_GIVEN) {
                if (!push_int(c, (int32_t)given)) return false;
                continue;
            }
            if (w->kind == DGX_TCL_ARGS) {
                uint32_t m = 0;
                for (; at < l->nitems && l->items[at].slot == (int)s; at++, m++) {
                    const cword_t *cw = &words[l->items[at].word];
                    int32_t        v;
                    /* an integer written as it is goes as one, which the executor need not read */
                    if ((w->flags & DGX_TCL_WORD_INTS) && cw->text) {
                        if (!literal_int(c, cw->text, cw->len, false, &v, pos) || !push_int(c, v)) return false;
                    } else if (!push_word(c, cmd, first + l->items[at].word, cw, NULL, false)) return false;
                }
                if (!(m ? dgxt_comp_emit8(c, DGXT_I_LIST, (uint8_t)m) : dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY))) return false;
                continue;
            }
            if (at < l->nitems && l->items[at].slot == (int)s) {
                const item_t *item = &l->items[at++];
                if (!(item->flag ? push_int(c, 1) : push_word(c, cmd, first + item->word, &words[item->word], w, false))) return false;
                continue;
            }
            if (!push_default(c, w, pos)) return false;
        }
        if (!one_element(c, d, numbers)) return false;
        if (numbers < d->nwords) return dgxt_comp_invoke_c_k(c, d, (uint8_t)numbers, &cells[numbers], d->nwords - numbers);
        return dgxt_comp_invoke_c(c, d, d->nwords, NULL);
    }

    /* the words as written, which the executor lays out: an enum as its text; the path of an instance first, as word 0 */
    uint32_t self = l->path != NULL;
    if (self) {
        if (!push_self(c, l)) return false;
        /*
         * the object of a constructor next calls, and the name of the class new gives, are its first word in a place, which
         * word 0 of the constructor takes; the path of an instance, and that which may be left out, go to word 0 as they are
         */
        shape[0] = (char)(l->ctor ? DGXT_CWORD_POS : DGXT_CWORD_OPTION);
    }
    if (l->nitems + self > DGXT_MAX_WORDS) return compile_packed(c, cmd, d, first, l, shape, self);
    for (uint32_t i = 0; i < l->nitems; i++) {
        const item_t *item = &l->items[i];
        if (!push_item(c, cmd, d, first, l, item)) return false;
        shape[self + i] = (char)item->tag;
    }
    return dgxt_comp_invoke_c(c, d, (uint8_t)(l->nitems + self), shape);
}

/* a name without the colons of the global namespace before it */
static void strip_colons(const char **name, size_t *len)
{
    if (*len >= 2 && (*name)[0] == ':' && (*name)[1] == ':')
        while (*len && **name == ':')
            (*name)++, (*len)--;
}

/* room for the words of a call of n words: the words, their items and the string of their kinds; NULL without memory */
static void *call_room(dgxt_comp_t *c, uint32_t n, call_layout_t *l, char **shape, size_t *size)
{
    *size   = (size_t)n * (sizeof(cword_t) + sizeof(item_t)) + n + 1;
    char *p = dgxt_alloc(dgxt_comp_mem(c), *size);
    if (!p) {
        dgxt_comp_fail(c, dgxt_comp_here_pos(c), "out of memory", NULL);
        return NULL;
    }
    l->words = (cword_t *)(void *)p;
    l->items = (item_t *)(void *)(p + (size_t)n * sizeof(cword_t));
    *shape   = p + (size_t)n * (sizeof(cword_t) + sizeof(item_t));
    return p;
}

/* the call of a command in C laid out in l, its words from word first of the command on */
static bool ccall(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, call_layout_t l)
{
    uint32_t n = cmd->nwords - first;
    size_t   size;
    char    *shape;
    if (!dgxt_comp_phrase_fixed(c, cmd, d, first)) return false;
    void    *p = call_room(c, n + 1, &l, &shape, &size);
    if (!p) return false;
    cword_t *words = l.words;
    bool     ok    = true;
    for (uint32_t i = 0; ok && i < n; i++) {
        words[i] = (cword_t){NULL, 0, dgxt_comp_word(c, cmd, first + i).expand};
        /* the word of a method is known by its place among the words, which {*} hides */
        for (uint32_t k = 0; words[i].expand && ok && k < d->nwords; k++)
            if (d->words[k].kind == DGX_TCL_METHOD)
                ok = dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, first + i), "a call of a command that takes a method has no {*}: word \"",
                                    d->words[k].name, "\" is the name of a method written as it is", NULL);
        if (!dgxt_comp_const(c, cmd, first + i, &words[i].text, &words[i].len)) {
            ok            = !dgxt_comp_failed(c);
            words[i].text = NULL;
        }
    }
    ok = ok && compile_call(c, cmd, d, first, &l, shape) && phrase_call(c, cmd, first, &l);
    dgxt_free(dgxt_comp_mem(c), p, size);
    return ok;
}

bool dgxt_compile_ccall(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first)
{
    call_layout_t l = {.d = d, .n = cmd->nwords - first};
    if (d->sub && !strcmp(d->name, "vector")) {
        const bool reduce = !strcmp(d->sub, "reduce");
        if ((reduce || !strcmp(d->sub, "for")) && cmd->nwords == first + 3 + reduce && !dgxt_comp_word(c, cmd, first).expand &&
            !(reduce && dgxt_comp_word(c, cmd, first + 2).expand))
            return dgxt_comp_vector_for(c, cmd, d, first, reduce);
    }
    /* the path a subcommand of a class is called by, word 0, ::.l naming .l */
    if (d->nwords && d->words[0].kind == DGX_TCL_SELF) {
        if (!dgxt_comp_const(c, cmd, 0, &l.path, &l.plen)) return false;
        strip_colons(&l.path, &l.plen);
    }
    return ccall(c, cmd, d, first, l);
}

bool dgxt_compile_cnew(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, bool create)
{
    call_layout_t l = {.d = d, .n = cmd->nwords - 2, .ctor = (uint8_t)(create ? CTOR_CREATE : CTOR_NEW)};
    /* new: word 0 is the name of the class, which the executor takes for a name of its own */
    if (!create) l.path = d->name, l.plen = strlen(d->name);
    return ccall(c, cmd, d, 2, l);
}

bool dgxt_compile_cself(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, bool next)
{
    /* the path is no text then: it marks word 0 as one the call gives, before the words written */
    bool          ctor = d->nwords && d->words[0].kind == DGX_TCL_NEW;
    call_layout_t l    = {.d = d, .n = cmd->nwords - first, .ctor = (uint8_t)(ctor ? CTOR_NEW : 0), .self = (uint8_t)(next ? SELF_NEXT : SELF_MY)};
    l.path             = next ? "next" : "my";
    l.plen             = next ? 4 : 2;
    return ccall(c, cmd, d, first, l);
}

bool dgxt_comp_callback_words(dgxt_comp_t *c, const dgx_tcl_command_t *d, uint32_t list, uint32_t first, uint32_t pos, const char **text,
                              size_t *len)
{
    uint32_t      count = dgxt_comp_split_count(c, list), n = count - first + 1;
    size_t        size;
    char         *shape;
    call_layout_t l = {.d = d, .n = n};
    /* a subcommand of a class is named by its path, the first word */
    if (d->nwords && d->words[0].kind == DGX_TCL_SELF) {
        l.path = dgxt_comp_split_item(c, list, 0, &l.plen);
        strip_colons(&l.path, &l.plen);
    }
    void *p = call_room(c, n, &l, &shape, &size);
    if (!p) return false;
    cword_t *words = l.words;
    for (uint32_t i = 0; i + 1 < n; i++) {
        words[i].text   = dgxt_comp_split_item(c, list, first + i, &words[i].len);
        words[i].expand = false;
    }
    /* the value of the event, added when it runs; a path called by its name has its options told when it runs, as they are written */
    words[n - 1] = (cword_t){NULL, 0, false};
    bool ok      = lay_out(c, &l, pos, l.path != NULL), numbers = false;
    /* the names of members of enums of numbers: their numbers, which the callback then holds in place of them */
    for (uint32_t i = 0; ok && i < l.nitems; i++) {
        const item_t *item = &l.items[i];
        const char   *was  = words[item->word].text;
        if (item->slot < 0 || item->flag || !was || d->words[item->slot].kind == DGX_TCL_CALLBACK) continue;
        ok      = dgxt_comp_enum_word(c, &d->words[item->slot], &words[item->word].text, &words[item->word].len, pos);
        numbers = numbers || words[item->word].text != was;
    }
    for (uint32_t i = 0; ok && i < l.nitems; i++) {
        const item_t *item = &l.items[i];
        if (item->slot < 0 || item->flag) continue;
        const dgx_tcl_word_t *w = &d->words[item->slot];
        /* a method is one of the class of the object whose method runs, and a callback runs in no method */
        if (w->kind == DGX_TCL_METHOD)
            ok = dgxt_comp_fail(c, pos, "a callback cannot give a command a method, which only a method of a class names", NULL);
        /* a phrase is numbered when the call is compiled, and a callback is a list of texts */
        else if (w->kind == DGX_TCL_PHRASE)
            ok = dgxt_comp_fail(c, pos, "a callback cannot give a command its phrase, which only a call written in a script has", NULL);
        /* a body or an expression is compiled where the command is written, which a callback is not */
        else if (w->kind == DGX_TCL_BODY || w->kind == DGX_TCL_EXPR)
            ok = dgxt_comp_fail(c, pos, "a callback cannot give a command its ", w->kind == DGX_TCL_BODY ? "body" : "expression",
                                ": it is compiled where the command is written", NULL);
        /* a callback of a callback is checked when it is given */
        else if (words[item->word].text && w->kind != DGX_TCL_CALLBACK) ok = check_literal(c, w, words[item->word].text, words[item->word].len, pos);
    }
    if (ok && numbers) {
        /* the list again: its first elements as they are, then the words, the value of the event not among them */
        size_t       asize = (size_t)count * (sizeof(const char *) + sizeof(size_t));
        const char **items = dgxt_alloc(dgxt_comp_mem(c), asize);
        if (!items) ok = dgxt_comp_fail(c, pos, "out of memory", NULL);
        else {
            size_t *lens = (size_t *)(void *)(items + count);
            for (uint32_t i = 0; i < count; i++)
                if (i < first) items[i] = dgxt_comp_split_item(c, list, i, &lens[i]);
                else items[i] = words[i - first].text, lens[i] = words[i - first].len;
            ok = dgxt_comp_list_join(c, items, lens, count, text, len);
            dgxt_free(dgxt_comp_mem(c), items, asize);
        }
    }
    dgxt_free(dgxt_comp_mem(c), p, size);
    return ok;
}

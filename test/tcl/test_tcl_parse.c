/*
 * test_tcl_parse.c
 *
 *  Parsing of Tcl scripts: commands, words and their parts by the rules of
 *  Tcl 8.6, the place and text of each error, the room the caller gives,
 *  the limit of nesting, line numbers; and texts cut short or spoiled
 *  byte by byte, which must fail cleanly. The texts of errors are those
 *  tclsh 8.6 gives for the same scripts.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_tcl_priv.h"
#include "asan_cap.h"

#define ROOM 512

static dgxt_word_t words[ROOM];
static dgxt_part_t parts[ROOM];

static void setup(dgxt_parse_t *p, const char *src, size_t len)
{
    dgxt_parse_init(p, src, (uint32_t)len);
    p->words     = words;
    p->parts     = parts;
    p->words_cap = ROOM;
    p->parts_cap = ROOM;
}

typedef struct
{
    char   s[8192];
    size_t n;
} buf_t;

static void bput(buf_t *b, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b->s + b->n, sizeof b->s - b->n, fmt, ap);
    va_end(ap);
    if (n > 0) b->n += (size_t)n;
    if (b->n >= sizeof b->s) b->n = sizeof b->s - 1;
}

/* parts as T'text' S'\n' V'name' E'name'(index parts) X'script' M'expression' */
static void dump_parts(buf_t *b, const dgxt_parse_t *p, uint32_t first, uint32_t count)
{
    for (uint32_t i = first; i < first + count; i++) {
        const dgxt_part_t *t = &p->parts[i];
        if (i > first) bput(b, " ");
        bput(b, "%c'%.*s'", "TSVEXM"[t->kind], (int)t->len, p->src + t->start);
        if (t->kind == DGXT_PART_ELEM) {
            bput(b, "(");
            dump_parts(b, p, i + 1, t->count);
            bput(b, ")");
            i += t->count;
        }
    }
}

/* a word as B[...] bare, C[...] braced, Q[...] quoted, with * before it after {*} */
static void dump_word(buf_t *b, const dgxt_parse_t *p, const dgxt_word_t *w)
{
    bput(b, "%s%c[", w->expand ? "*" : "", "BCQ"[w->kind]);
    dump_parts(b, p, w->part, w->nparts);
    bput(b, "]");
}

/* what a parse put down must lie inside the range it was given, in order */
static bool sane_command(const dgxt_parse_t *p, uint32_t pos, uint32_t end, const dgxt_cmd_t *cmd, uint32_t nwords0, uint32_t nparts0)
{
    if (cmd->word != nwords0 || cmd->word + cmd->nwords != p->nwords) return false;
    if (!cmd->nwords) return cmd->next == end && p->nparts == nparts0;
    if (cmd->start < pos || cmd->start > cmd->end || cmd->end > cmd->next || cmd->next > end || cmd->next <= pos) return false;
    uint32_t part = nparts0, at = cmd->start;
    for (uint32_t i = cmd->word; i < cmd->word + cmd->nwords; i++) {
        const dgxt_word_t *w = &p->words[i];
        if (w->start < at || w->start + w->len > cmd->end || w->part != part || w->kind > DGXT_WORD_QUOTE) return false;
        uint32_t from = w->start;
        for (uint32_t k = w->part; k < w->part + w->nparts; k++) {
            const dgxt_part_t *t = &p->parts[k];
            if (t->kind > DGXT_PART_EXPR || t->start < from || t->start + t->len > w->start + w->len) return false;
            if (t->kind == DGXT_PART_ELEM && k + t->count >= w->part + w->nparts) return false;
            if (t->kind != DGXT_PART_ELEM && t->count) return false;
            from = t->kind == DGXT_PART_ELEM ? t->start : t->start + t->len;
        }
        part += w->nparts;
        at = w->start + w->len;
    }
    return part == p->nparts;
}

/*
 * The commands of a script, words apart by spaces and commands by " | ";
 * or ERR: the error's text @ its place.
 */
static const char *dump(const char *src)
{
    static buf_t b;
    dgxt_parse_t p;
    size_t       len = strlen(src);
    setup(&p, src, len);
    b.n    = 0;
    b.s[0] = '\0';
    for (uint32_t pos = 0;;) {
        dgxt_cmd_t cmd;
        p.nwords = p.nparts = 0;
        if (dgxt_parse_command(&p, pos, p.len, 0, &cmd) != DGXT_PARSE_OK) {
            char msg[256];
            dgxt_parse_error(&p, msg, sizeof msg);
            b.n = 0;
            bput(&b, "ERR: %s @%u", msg, p.err_pos);
            CHECK(p.nwords == 0 && p.nparts == 0);
            return b.s;
        }
        CHECK(sane_command(&p, pos, p.len, &cmd, 0, 0));
        if (!cmd.nwords) return b.s;
        if (b.n) bput(&b, " | ");
        for (uint32_t i = 0; i < cmd.nwords; i++) {
            if (i) bput(&b, " ");
            dump_word(&b, &p, &words[cmd.word + i]);
        }
        pos = cmd.next;
    }
}

static void check_dump(const char *src, const char *want)
{
    const char *got = dump(src);
    if (strcmp(got, want)) fprintf(stderr, "script \"%s\"\n  got  %s\n  want %s\n", src, got, want);
    CHECK(!strcmp(got, want));
}

static void test_words(void)
{
    static const struct
    {
        const char *src, *want;
    } cases[] = {
        /* words and commands */
        {"set x 1",                      "B[T'set'] B[T'x'] B[T'1']"                                },
        {"",                             ""                                                         },
        {" \t\n;;\n ",                   ""                                                         },
        {"a b;c\nd",                     "B[T'a'] B[T'b'] | B[T'c'] | B[T'd']"                      },
        {"a\vb\fc\rd\te",                "B[T'a'] B[T'b'] B[T'c'] B[T'd'] B[T'e']"                  },
        {"a\x01b",                       "B[T'a\x01b']"                                             },
        {"a;",                           "B[T'a']"                                                  },
        {"a\r\nb",                       "B[T'a'] | B[T'b']"                                        },
        /* comments only where a command begins */
        {"# c\na",                       "B[T'a']"                                                  },
        {"  # c\na",                     "B[T'a']"                                                  },
        {"a;# c d\nb",                   "B[T'a'] | B[T'b']"                                        },
        {"a #b",                         "B[T'a'] B[T'#b']"                                         },
        {"#c\\\nx\ny",                   "B[T'y']"                                                  },
        {"#c\\\\\nx",                    "B[T'x']"                                                  },
        {"#c {\nx",                      "B[T'x']"                                                  },
        {"\\\n#c\nx",                    "B[T'x']"                                                  },
        {"#",                            ""                                                         },
        /* backslash-newline: white space between words, a space in braces and quotes */
        {"a\\\n  b",                     "B[T'a'] B[T'b']"                                          },
        {"a\\\nb",                       "B[T'a'] B[T'b']"                                          },
        {"\\\n a",                       "B[T'a']"                                                  },
        {"{a\\\n  b}",                   "C[T'a' S'\\\n  ' T'b']"                                   },
        {"\"a\\\n \t b\"",               "Q[T'a' S'\\\n \t ' T'b']"                                 },
        {"{a {b\\\n c}}",                "C[T'a {b' S'\\\n ' T'c}']"                                },
        {"{\\\n}",                       "C[S'\\\n']"                                               },
        {"a\\",                          "B[T'a' S'\\']"                                            },
        {"\\",                           "B[S'\\']"                                                 },
        /* braces */
        {"{a b} {} {{a} b}",             "C[T'a b'] C[] C[T'{a} b']"                                },
        {"{a\\{b} {a\\}b} {a\\\\}",      "C[T'a\\{b'] C[T'a\\}b'] C[T'a\\\\']"                      },
        {"{$a [b] \\n}",                 "C[T'$a [b] \\n']"                                         },
        {"{a;b\nc}",                     "C[T'a;b\nc']"                                             },
        {"{a}\\\nb",                     "C[T'a'] B[T'b']"                                          },
        {"a{b}",                         "B[T'a{b}']"                                               },
        {"}",                            "B[T'}']"                                                  },
        /* quotes */
        {"\"a b\" \"\"",                 "Q[T'a b'] Q[]"                                            },
        {"\"a;b\nc\"",                   "Q[T'a;b\nc']"                                             },
        {"\"a\\\"b\"",                   "Q[T'a' S'\\\"' T'b']"                                     },
        {"\"$a [b c] \\n\"",             "Q[V'a' T' ' X'b c' T' ' S'\\n']"                          },
        {"a\"b",                         "B[T'a\"b']"                                               },
        {"\"a\"\tb",                     "Q[T'a'] B[T'b']"                                          },
        {"\"a\";b",                      "Q[T'a'] | B[T'b']"                                        },
        /* backslash sequences */
        {"\\x41\\u00e9\\101\\n\\q",      "B[S'\\x41' S'\\u00e9' S'\\101' S'\\n' S'\\q']"            },
        {"\\\\ \\{ \\$a \\[x\\]",        "B[S'\\\\'] B[S'\\{'] B[S'\\$' T'a'] B[S'\\[' T'x' S'\\]']"},
        {"\\uD83D\\uDE00",               "B[S'\\uD83D\\uDE00']"                                     },
        /* variables */
        {"$a ${a b} $a(x)",              "B[V'a'] B[V'a b'] B[E'a'(T'x')]"                          },
        {"$a$b x$a.y",                   "B[V'a' V'b'] B[T'x' V'a' T'.y']"                          },
        {"$a:b $a::b $::a $a:::b $a::",  "B[V'a' T':b'] B[V'a::b'] B[V'::a'] B[V'a:::b'] B[V'a::']" },
        {"$ $: $; a$ \"$\"",             "B[T'$'] B[T'$:'] B[T'$'] | B[T'a$'] Q[T'$']"              },
        {"$(x) ${} $::",                 "B[M'x'] B[V''] B[V'::']"                                  },
        {"${a(b)} ${a\\} ${$x}",         "B[V'a(b)'] B[V'a\\'] B[V'$x']"                            },
        /* [dgx] $(expression): its text up to the ) that closes it */
        {"$($x + 1) a$(1)b",             "B[M'$x + 1'] B[T'a' M'1' T'b']"                           },
        {"$((a) (b)) $([)] \")\" {)})",  "B[M'(a) (b)'] B[M'[)] \")\" {)}']"                        },
        {"$(${)} $a()) $a($(b)) $()",    "B[M'${)} $a()'] B[E'a'(M'b')] B[M'']"                     },
        {"\"$(a \"b\")\" {$(a)} \\$(a)", "Q[M'a \"b\"'] C[T'$(a)'] B[S'\\$' T'(a)']"                },
        {"$a(b c;d\ne)",                 "B[E'a'(T'b c;d\ne')]"                                     },
        {"$a($b(c)) $a()",               "B[E'a'(E'b'(T'c'))] B[E'a'()]"                            },
        {"$a([b]\\n$c)x",                "B[E'a'(X'b' S'\\n' V'c') T'x']"                           },
        {"$a(x\\\ny)",                   "B[E'a'(T'x' S'\\\n' T'y')]"                               },
        {"$a((b) $a(\"x\")",             "B[E'a'(T'(b')] B[E'a'(T'\"x\"')]"                         },
        {"$é",                           "B[T'$é']"                                                 },
        {"$x—",                          "B[V'x' T'—']"                                             },
        /* commands in brackets */
        {"a[b c]d",                      "B[T'a' X'b c' T'd']"                                      },
        {"[a [b] c]",                    "B[X'a [b] c']"                                            },
        {"[] [ ] a[]b",                  "B[X''] B[X' '] B[T'a' X'' T'b']"                          },
        {"[a {]} \"]\" $b(])]",          "B[X'a {]} \"]\" $b(])']"                                  },
        {"[a]]",                         "B[X'a' T']']"                                             },
        {"[a {b}]",                      "B[X'a {b}']"                                              },
        {"[a \"b\"]x",                   "B[X'a \"b\"' T'x']"                                       },
        {"[# c ]\n b]",                  "B[X'# c ]\n b']"                                          },
        {"[a;b\nc]",                     "B[X'a;b\nc']"                                             },
        {"[a {*}]",                      "B[X'a {*}']"                                              },
        {"[a]\"b\"",                     "B[X'a' T'\"b\"']"                                         },
        /* {*} before a word that is not white space */
        {"{*}{a b} {*}$x {*}\"a\" {*}a", "*C[T'a b'] *B[V'x'] *Q[T'a'] *B[T'a']"                    },
        {"{*} {*};{*}\\\na",             "C[T'*'] C[T'*'] | C[T'*'] B[T'a']"                        },
        {"{*}} {*}{} {*}[a]",            "*B[T'}'] *C[] *B[X'a']"                                   },
        {"x{*}a \"{*}\"",                "B[T'x{*}a'] Q[T'{*}']"                                    },
        {"[a {*}]",                      "B[X'a {*}']"                                              },
        {"{*}]",                         "*B[T']']"                                                 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        check_dump(cases[i].src, cases[i].want);
}

/* where words begin and end, and where commands do */
static void test_places(void)
{
    const char  *src = "  set x {a b} ;# c\n puts \"q\"\\\n  [y]\n";
    dgxt_parse_t p;
    dgxt_cmd_t   cmd;
    setup(&p, src, strlen(src));
    CHECK(dgxt_parse_command(&p, 0, p.len, 0, &cmd) == DGXT_PARSE_OK);
    CHECK(cmd.nwords == 3 && cmd.start == 2 && cmd.end == 13 && cmd.next == 15);
    CHECK(words[0].start == 2 && words[0].len == 3);
    CHECK(words[2].start == 8 && words[2].len == 5 && words[2].kind == DGXT_WORD_BRACE && parts[words[2].part].start == 9);
    CHECK(dgxt_parse_command(&p, cmd.next, p.len, 0, &cmd) == DGXT_PARSE_OK);
    CHECK(cmd.word == 3 && cmd.nwords == 3 && cmd.start == 20 && cmd.end == 35 && cmd.next == 36);
    CHECK(words[4].start == 25 && words[4].len == 3 && words[4].kind == DGXT_WORD_QUOTE);
    CHECK(words[5].start == 32 && words[5].len == 3 && parts[words[5].part].kind == DGXT_PART_CMD && parts[words[5].part].start == 33);
    CHECK(dgxt_parse_command(&p, cmd.next, p.len, 0, &cmd) == DGXT_PARSE_OK);
    CHECK(cmd.nwords == 0 && cmd.next == p.len && cmd.word == 6);

    /* a range inside the source: the inside of a body, parsed with its offsets */
    const char *body = "if 1 {\n  set a 1\n  set b [list $a]\n}";
    setup(&p, body, strlen(body));
    CHECK(dgxt_parse_command(&p, 0, p.len, 0, &cmd) == DGXT_PARSE_OK && cmd.nwords == 3);
    uint32_t from = words[2].start + 1, to = words[2].start + words[2].len - 1;
    p.nwords = p.nparts = 0;
    CHECK(dgxt_parse_command(&p, from, to, 1, &cmd) == DGXT_PARSE_OK && cmd.nwords == 3 && dgxt_parse_line(&p, cmd.start) == 2);
    CHECK(dgxt_parse_command(&p, cmd.next, to, 1, &cmd) == DGXT_PARSE_OK && cmd.nwords == 3 && dgxt_parse_line(&p, cmd.start) == 3);
    const dgxt_part_t *sub = &parts[words[cmd.word + 2].part];
    CHECK(sub->kind == DGXT_PART_CMD);
    uint32_t inner_from = sub->start, inner_to = sub->start + sub->len;
    CHECK(dgxt_parse_command(&p, inner_from, inner_to, 2, &cmd) == DGXT_PARSE_OK && cmd.nwords == 2);
    CHECK(parts[words[cmd.word + 1].part].kind == DGXT_PART_VAR && dgxt_parse_line(&p, parts[words[cmd.word + 1].part].start) == 3);
    CHECK(dgxt_parse_command(&p, cmd.next, inner_to, 2, &cmd) == DGXT_PARSE_OK && cmd.nwords == 0);

    /* a range given past the source is cut to it */
    setup(&p, "a b", 3);
    CHECK(dgxt_parse_command(&p, 0, 1000, 0, &cmd) == DGXT_PARSE_OK && cmd.nwords == 2 && cmd.next == 3);
    CHECK(dgxt_parse_command(&p, 9, 1000, 0, &cmd) == DGXT_PARSE_OK && cmd.nwords == 0);
}

static void test_errors(void)
{
    static const struct
    {
        const char *src, *text;
        uint32_t    pos;
    } cases[] = {
        {"set x {a",                       "missing close-brace",                                       6 },
        {"set x {a {b}",                   "missing close-brace",                                       6 },
        {"list {a\\\\\\}",                 "missing close-brace",                                       5 },
        {"list {\\",                       "missing close-brace",                                       5 },
        {"set x [list a",                  "missing close-bracket",                                     6 },
        {"set x \"a",                      "missing \"",                                                6 },
        {"list \"\\",                      "missing \"",                                                5 },
        {"set x {a}b",                     "extra characters after close-brace",                        9 },
        {"set x {a}]",                     "extra characters after close-brace",                        9 },
        {"list {a}\\x",                    "extra characters after close-brace",                        8 },
        {"list {a}\\",                     "extra characters after close-brace",                        8 },
        {"list {a}{b}",                    "extra characters after close-brace",                        8 },
        {"list {*}{*}x",                   "extra characters after close-brace",                        11},
        {"list {*}{a b}c",                 "extra characters after close-brace",                        13},
        {"set x \"a\"b",                   "extra characters after close-quote",                        9 },
        {"list \"a\"\\;",                  "extra characters after close-quote",                        8 },
        {"list {*}\"a b\"c",               "extra characters after close-quote",                        13},
        {"list \"a b\"]",                  "extra characters after close-quote",                        10},
        {"set x $a(b",                     "missing )",                                                 6 },
        {"set x \"a $b(c\"",               "missing )",                                                 9 },
        {"list $a($b($c(",                 "missing )",                                                 11},
        {"set x ${a",                      "missing close-brace for variable name",                     6 },
        {"set x \"a ${b\"",                "missing close-brace for variable name",                     9 },
        {"list [list ${a]",                "missing close-brace for variable name",                     11},
        /* an error inside [script] is that script's; a ] inside braces or quotes does not close it */
        {"set x \"a [list b\"",            "missing close-bracket",                                     9 },
        {"set x [list \"a]",               "missing \"",                                                12},
        {"set x [list {a]",                "missing close-brace",                                       12},
        {"list [list {a}x]",               "extra characters after close-brace",                        14},
        {"list [list $a(]",                "missing )",                                                 11},
        {"list [# c ]\n list x",           "missing close-bracket",                                     5 },
        {"list [[[[a]]]",                  "missing close-bracket",                                     5 },
        {"list a\nlist {b}c",              "extra characters after close-brace",                        15},
        {"#c\\\nlist a\nlist {b",          "missing close-brace",                                       16},
        /* a brace in a comment that may spoil the count */
        {"proc p {} {\n # {\n set x 1\n}", "missing close-brace: possible unbalanced brace in comment", 10},
        {"list {a\n# {\n}",                "missing close-brace: possible unbalanced brace in comment", 5 },
        {"list {a # {\n",                  "missing close-brace: possible unbalanced brace in comment", 5 },
        {"list {a #x{",                    "missing close-brace: possible unbalanced brace in comment", 5 },
        {"list {a\n  \t#{",                "missing close-brace: possible unbalanced brace in comment", 5 },
        {"list {a\v#{",                    "missing close-brace: possible unbalanced brace in comment", 5 },
        {"list {a\n# {}\n{",               "missing close-brace: possible unbalanced brace in comment", 5 },
        {"list {a\n # \\{\n",              "missing close-brace: possible unbalanced brace in comment", 5 },
        {"list [list {a # {]",             "missing close-brace: possible unbalanced brace in comment", 11},
        {"list {a { #x",                   "missing close-brace",                                       5 },
        {"list { #x",                      "missing close-brace",                                       5 },
        {"list {# {",                      "missing close-brace",                                       5 },
        {"list {a;# {",                    "missing close-brace",                                       5 },
        {"list {a\n#x\n{",                 "missing close-brace",                                       5 },
        {"list {a\n# }\n{",                "missing close-brace",                                       12},
        {"list {\n#\n{",                   "missing close-brace",                                       5 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char want[256];
        snprintf(want, sizeof want, "ERR: %s @%u", cases[i].text, cases[i].pos);
        check_dump(cases[i].src, want);
    }

    /* the text is cut to the room given, and its whole length returned */
    dgxt_parse_t p;
    dgxt_cmd_t   cmd;
    char         msg[8];
    setup(&p, "list {a", 7);
    CHECK(dgxt_parse_command(&p, 0, p.len, 0, &cmd) == DGXT_PARSE_ERROR && p.err == DGXT_PERR_BRACE);
    CHECK(dgxt_parse_error(&p, msg, sizeof msg) == strlen("missing close-brace") && !strcmp(msg, "missing"));
    CHECK(dgxt_parse_error(&p, NULL, 0) == strlen("missing close-brace"));
    CHECK(dgxt_parse_error(&p, msg, 1) == strlen("missing close-brace") && msg[0] == '\0');
}

static void test_lines(void)
{
    const char  *src = "a\nb \\\nc\n\nd";
    dgxt_parse_t p;
    setup(&p, src, strlen(src));
    CHECK(dgxt_parse_line(&p, 0) == 1);
    CHECK(dgxt_parse_line(&p, 1) == 1);
    CHECK(dgxt_parse_line(&p, 2) == 2);
    CHECK(dgxt_parse_line(&p, 6) == 3);
    CHECK(dgxt_parse_line(&p, 9) == 5);
    CHECK(dgxt_parse_line(&p, 1000) == 5);
    CHECK(dgxt_parse_newlines(&p, 2, 9) == 3);
    CHECK(dgxt_parse_newlines(&p, 9, 2) == 0);

    /* the line of an error is that of the brace left open */
    const char *open = "list a\nlist {\nb\nc";
    dgxt_cmd_t  cmd;
    setup(&p, open, strlen(open));
    CHECK(dgxt_parse_command(&p, 0, p.len, 0, &cmd) == DGXT_PARSE_OK);
    CHECK(dgxt_parse_command(&p, cmd.next, p.len, 0, &cmd) == DGXT_PARSE_ERROR && dgxt_parse_line(&p, p.err_pos) == 2);
}

static void test_text(void)
{
    const char  *src = "a\\x41\\n{b} \"c\\\n  d\" $x \\uD83D\\uDE00 \\";
    dgxt_parse_t p;
    dgxt_cmd_t   cmd;
    char         out[32];
    setup(&p, src, strlen(src));
    CHECK(dgxt_parse_command(&p, 0, p.len, 0, &cmd) == DGXT_PARSE_OK && cmd.nwords == 5);
    size_t n = dgxt_parse_text(&p, words[0].part, words[0].nparts, out, sizeof out);
    CHECK(n == 6 && !memcmp(out, "aA\n{b}", 6));
    n = dgxt_parse_text(&p, words[1].part, words[1].nparts, out, sizeof out);
    CHECK(n == 3 && !memcmp(out, "c d", 3));
    CHECK(dgxt_parse_text(&p, words[2].part, words[2].nparts, out, sizeof out) == DGXT_PARSE_SUBST);
    n = dgxt_parse_text(&p, words[3].part, words[3].nparts, out, sizeof out);
    CHECK(n == 4 && !memcmp(out, "\xf0\x9f\x98\x80", 4));
    n = dgxt_parse_text(&p, words[4].part, words[4].nparts, out, sizeof out);
    CHECK(n == 1 && out[0] == '\\');
    /* cut to the room, the whole length returned */
    memset(out, '.', sizeof out);
    CHECK(dgxt_parse_text(&p, words[0].part, words[0].nparts, out, 3) == 6 && !memcmp(out, "aA\n.", 4));
    CHECK(dgxt_parse_text(&p, words[0].part, 0, out, sizeof out) == 0);
}

/* the parse of one command into arrays of exactly the room given, which ASan watches */
static dgxt_parse_status_t parse_in_room(const char *src, uint32_t wcap, uint32_t pcap, uint32_t *nwords, uint32_t *nparts)
{
    dgxt_parse_t p;
    dgxt_cmd_t   cmd;
    dgxt_parse_init(&p, src, (uint32_t)strlen(src));
    p.words                = wcap ? malloc(wcap * sizeof *p.words) : NULL;
    p.parts                = pcap ? malloc(pcap * sizeof *p.parts) : NULL;
    p.words_cap            = wcap;
    p.parts_cap            = pcap;
    dgxt_parse_status_t st = dgxt_parse_command(&p, 0, p.len, 0, &cmd);
    *nwords                = p.nwords;
    *nparts                = p.nparts;
    if (st == DGXT_PARSE_FULL) CHECK(p.err == DGXT_PERR_FULL && p.nwords == 0 && p.nparts == 0 && cmd.nwords == 0);
    if (st == DGXT_PARSE_OK) CHECK(sane_command(&p, 0, p.len, &cmd, 0, 0));
    free(p.words);
    free(p.parts);
    return st;
}

static void test_room(void)
{
    static const char *const scripts[] = {
        "set x 1",
        "puts \"a $b(c[d]) \\n e\" {f\\\n g} [h {i}]",
        "a $x($y($z)) {*}$l ${q} \"\" {}",
        "if {$a} {\n  b\n} else {\n  c [d [e]]\n}",
    };
    for (size_t i = 0; i < sizeof scripts / sizeof scripts[0]; i++) {
        uint32_t nw, np, w, q;
        CHECK(parse_in_room(scripts[i], ROOM, ROOM, &nw, &np) == DGXT_PARSE_OK);
        CHECK(parse_in_room(scripts[i], nw, np, &w, &q) == DGXT_PARSE_OK && w == nw && q == np);
        for (uint32_t cap = 0; cap < nw; cap++)
            CHECK(parse_in_room(scripts[i], cap, np, &w, &q) == DGXT_PARSE_FULL);
        for (uint32_t cap = 0; cap < np; cap++)
            CHECK(parse_in_room(scripts[i], nw, cap, &w, &q) == DGXT_PARSE_FULL);
    }

    /* a parse adds after the entries in use, and a failure leaves them as they were */
    dgxt_parse_t p;
    dgxt_cmd_t   cmd;
    char         msg[64];
    setup(&p, "a {b} c\nd {", 11);
    p.nwords = 5;
    p.nparts = 7;
    CHECK(dgxt_parse_command(&p, 0, p.len, 0, &cmd) == DGXT_PARSE_OK && cmd.word == 5 && cmd.nwords == 3);
    CHECK(p.nwords == 8 && p.nparts == 10 && words[6].part == 8);
    CHECK(dgxt_parse_command(&p, cmd.next, p.len, 0, &cmd) == DGXT_PARSE_ERROR && p.nwords == 8 && p.nparts == 10);
    CHECK(cmd.nwords == 0);
    p.words_cap = 9;
    CHECK(dgxt_parse_command(&p, 0, p.len, 0, &cmd) == DGXT_PARSE_FULL && p.nwords == 8 && p.nparts == 10);
    dgxt_parse_error(&p, msg, sizeof msg);
    CHECK(!strcmp(msg, "out of memory"));
}

static dgxt_parse_status_t parse_deep(const char *src, uint32_t depth, uint32_t depth_max, uint32_t *err_pos)
{
    dgxt_parse_t p;
    dgxt_cmd_t   cmd;
    setup(&p, src, strlen(src));
    if (depth_max) p.depth_max = depth_max;
    dgxt_parse_status_t st = dgxt_parse_command(&p, 0, p.len, depth, &cmd);
    *err_pos               = p.err_pos;
    if (st != DGXT_PARSE_OK) {
        char msg[64];
        dgxt_parse_error(&p, msg, sizeof msg);
        CHECK(p.err != DGXT_PERR_DEEP || !strcmp(msg, "nesting too deep"));
    }
    return st == DGXT_PARSE_ERROR && p.err != DGXT_PERR_DEEP ? (dgxt_parse_status_t)99 : st;
}

/* brackets or indexes nested n deep: "a [[[x]]]", "a $a($a($a(x)))" */
static const char *nested(int n, bool index)
{
    static char s[4096];
    size_t      k = 0;
    s[k++] = 'a', s[k++] = ' ';
    for (int i = 0; i < n; i++)
        if (index) s[k++] = '$', s[k++] = 'a', s[k++] = '(';
        else s[k++] = '[';
    s[k++] = 'x';
    for (int i = 0; i < n; i++)
        s[k++] = index ? ')' : ']';
    s[k] = '\0';
    return s;
}

static void test_depth(void)
{
    uint32_t at;
    CHECK(parse_deep(nested(DGXT_PARSE_DEPTH, false), 0, 0, &at) == DGXT_PARSE_OK);
    CHECK(parse_deep(nested(DGXT_PARSE_DEPTH + 1, false), 0, 0, &at) == DGXT_PARSE_ERROR && at == 2 + DGXT_PARSE_DEPTH);
    CHECK(parse_deep(nested(DGXT_PARSE_DEPTH, true), 0, 0, &at) == DGXT_PARSE_OK);
    CHECK(parse_deep(nested(DGXT_PARSE_DEPTH + 1, true), 0, 0, &at) == DGXT_PARSE_ERROR && at == 2 + 3 * DGXT_PARSE_DEPTH);
    /* the depth of the range counts: a body two levels down has two fewer */
    CHECK(parse_deep(nested(DGXT_PARSE_DEPTH - 2, false), 2, 0, &at) == DGXT_PARSE_OK);
    CHECK(parse_deep(nested(DGXT_PARSE_DEPTH - 1, false), 2, 0, &at) == DGXT_PARSE_ERROR);
    CHECK(parse_deep("a", DGXT_PARSE_DEPTH, 0, &at) == DGXT_PARSE_OK);
    CHECK(parse_deep("a", DGXT_PARSE_DEPTH + 1, 0, &at) == DGXT_PARSE_ERROR);
    /* a limit the caller sets; brackets and indexes count together */
    CHECK(parse_deep("a [$b([c])]", 0, 3, &at) == DGXT_PARSE_OK);
    CHECK(parse_deep("a [$b([c])]", 0, 2, &at) == DGXT_PARSE_ERROR && at == 6);
    CHECK(parse_deep("a [b]", 0, 1, &at) == DGXT_PARSE_OK);
    CHECK(parse_deep("a [b]", 1, 1, &at) == DGXT_PARSE_ERROR);
    CHECK(parse_deep("a $b(c) {[[[d]]]}", 1, 1, &at) == DGXT_PARSE_ERROR && at == 2);
    CHECK(parse_deep("a $b {[[[d]]]}", 1, 1, &at) == DGXT_PARSE_OK);
    /* nesting far past the limit stops at the limit */
    CHECK(parse_deep(nested(DGXT_PARSE_DEPTH * 4, false), 0, 0, &at) == DGXT_PARSE_ERROR);
}

/* a small generator of its own, so that a failure repeats */
static uint64_t rng_state = 0x2545f4914f6cdd1dull;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 16);
}

/* whether a text is whole, as a console asks before it compiles: the answers info complete of tclsh 8.6 gives */
static const struct
{
    const char *text;
    bool        whole;
} complete_texts[] = {
    {"",                                  true },
    {"\n",                                true },
    {"puts a\n",                          true },
    {"puts {a\n",                         false},
    {"puts {a}\n",                        true },
    {"puts \"a\n",                        false},
    {"puts [a\n",                         false},
    {"puts [a {]}\n",                     false},
    {"if 1 \"set x \\{\"\n",              true },
    {"set x [expr {1 +}]; proc p {} {\n", false},
    {"set x \"a\"b {\n",                  true },
    {"set x {a}b {\n",                    true },
    {"set a $b(\n",                       false},
    {"set a ${b\n",                       false},
    {"set a([x\n",                        false},
    {"# {\n",                             true },
    {"# a\\\n",                           false},
    {"puts a\\\n",                        false},
    {"puts a\\\\\n",                      true },
    {"puts a\\\n\n",                      true },
    {"puts {a\\\n",                       false},
    {"puts \"a\\\"\n",                    false},
    {"puts {a\\}\n",                      false},
    {"puts {{a}\n",                       false},
    {"puts {a}}\n",                       true },
    {"puts [list \"]\"\n",                false},
    {"puts [list {]}\n",                  false},
    {"list {a\n# {\n}\n",                 false},
    {"proc p {} {\n  # {\n",              false},
    {"puts $a([b])\n",                    true },
    {"puts $a([b)\n",                     false},
    {"}\n",                               true },
    {"]\n",                               true },
    {"puts a; puts {\n",                  false},
    {"puts {\n}; puts [\n", false},
    {"\\\n", false},
    {"x {*}{a\n", false},
};

static void test_complete(void)
{
    for (size_t i = 0; i < sizeof complete_texts / sizeof complete_texts[0]; i++) {
        const char *t    = complete_texts[i].text;
        bool        good = dgxt_parse_complete(t, (uint32_t)strlen(t), DGXT_PARSE_DEPTH) == complete_texts[i].whole;
        if (!good) fprintf(stderr, "complete \"%s\": want %d\n", t, complete_texts[i].whole);
        CHECK(good);
    }
    /* brackets nested deeper than the compiler takes: whole, its error told when it is compiled, the scan as deep as that */
    const char *deep = "puts [a [b [c [d [e [f\n", *shallow = "puts [a [b\n";
    CHECK(dgxt_parse_complete(deep, (uint32_t)strlen(deep), 4) && !dgxt_parse_complete(shallow, (uint32_t)strlen(shallow), 4));
}

/*
 * Parses every command of text, len bytes in a block of its own size, so
 * that reading past it is caught; checks what a parse puts down, and that
 * a failure leaves nothing.
 */
static void parse_all(const char *text, size_t len)
{
    char *copy = malloc(len ? len : 1);
    memcpy(copy, text, len);
    dgxt_parse_t p;
    setup(&p, copy, len);
    p.depth_max = 8;
    for (uint32_t pos = 0, guard = 0; guard <= len + 1; guard++) {
        dgxt_cmd_t          cmd;
        uint32_t            nw = p.nwords, np = p.nparts;
        dgxt_parse_status_t st = dgxt_parse_command(&p, pos, p.len, 0, &cmd);
        if (st != DGXT_PARSE_OK) {
            char msg[128];
            CHECK(st == DGXT_PARSE_ERROR || st == DGXT_PARSE_FULL);
            CHECK(p.nwords == nw && p.nparts == np && p.err_pos <= len);
            CHECK(dgxt_parse_error(&p, msg, sizeof msg) < sizeof msg);
            break;
        }
        CHECK(sane_command(&p, pos, p.len, &cmd, nw, np));
        if (!cmd.nwords) break;
        char out[64];
        for (uint32_t i = cmd.word; i < cmd.word + cmd.nwords; i++)
            dgxt_parse_text(&p, words[i].part, words[i].nparts, out, sizeof out);
        pos = cmd.next;
        if (p.nwords > ROOM / 2 || p.nparts > ROOM / 2) p.nwords = p.nparts = 0;
    }
    free(copy);
}

static const char *const corpus[] = {
    "set x {a b}; puts \"x is $x\"\n",
    "proc p {a {b 1} args} {\n  # comment {\n  return [expr {$a + $b}]\n}\n",
    "foreach {k v} $d {\n  lappend r \"$k=$v\" [string length $k]\n}",
    "set a($i,[incr j]) ${b c}\\\n  $::g(x) {*}[list 1 2]",
    "if {$x} {a} elseif {[b]} \"c\" else {\\{ \\} \\\\}",
    "# c \\\n still c\nputs [a [b [c \"d [e]\" {f]}]] $g($h($i))]",
    "set s \"\\x41\\u00e9\\U0001F600\\101\\n\\\n\"; set t {\\\n}",
    "a$b$c(d)$e [f]g{h}\"i\" $:: ${} $(x) $ \\$",
    "list {a\n# {\n} \"b\" [c {d}]x",
    "x {*}{a b} {*}$y {*} {*}\"c\" {*}[d]",
};

static void test_spoiled(void)
{
    for (size_t i = 0; i < sizeof corpus / sizeof corpus[0]; i++) {
        const char *s   = corpus[i];
        size_t      len = strlen(s);
        for (size_t n = 0; n <= len; n++)
            parse_all(s, n);
        char *t = malloc(len);
        for (size_t at = 0; at < len; at++)
            for (int b = 0; b < 256; b++) { /* every value of every byte */
                memcpy(t, s, len);
                t[at] = (char)b;
                parse_all(t, len);
                dgxt_parse_complete(t, (uint32_t)len, 4);
            }
        free(t);
    }
    static const char *const pieces[] = {"a", " ", "\t", "\n", ";",   "{",  "}",  "[",   "]",    "\"",  "$", "\\",   "\\\n", "#",
                                         "(", ")", ":",  "::", "{*}", "$a", "${", "$a(", "\\x4", "\\u", "é", "\xff", "\0"};
    for (int i = 0; i < 30000; i++) {
        char   text[128];
        size_t n = 0;
        for (int k = (int)(rng() % 24); k >= 0; k--) {
            const char *piece = pieces[rng() % (sizeof pieces / sizeof pieces[0])];
            size_t      len   = *piece ? strlen(piece) : 1;
            memcpy(text + n, piece, len);
            n += len;
        }
        parse_all(text, n);
        dgxt_parse_complete(text, (uint32_t)n, 4);
    }
}

int main(void)
{
    test_words();
    test_places();
    test_errors();
    test_lines();
    test_text();
    test_room();
    test_depth();
    test_complete();
    test_spoiled();
    CHECK_DONE();
}

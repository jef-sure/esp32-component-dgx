/*
 * test_tcl_expr.c
 *
 *  Parsing of Tcl expressions: the tree of operators of Tcl 8.6 with their
 *  precedence and associativity, operands, math functions, the place and
 *  text of each error, the room the caller gives, the limit of nesting; and
 *  texts cut short or spoiled byte by byte, which must fail cleanly. The
 *  texts of errors are those tclsh 8.6 gives for the same expressions,
 *  first line and the line that quotes the expression; cases marked [dgx]
 *  are where this Tcl differs from Tcl 8.6 on purpose.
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

#define ROOM 1024

static dgxt_word_t words[ROOM];
static dgxt_part_t parts[ROOM];
static dgxt_expr_t nodes[ROOM];

static void setup(dgxt_parse_t *p, const char *src, size_t len)
{
    dgxt_parse_init(p, src, (uint32_t)len);
    p->words     = words;
    p->parts     = parts;
    p->nodes     = nodes;
    p->words_cap = ROOM;
    p->parts_cap = ROOM;
    p->nodes_cap = ROOM;
}

/* ~~n{text} in a case stands for text written n times */
static const char *expand(const char *s)
{
    static char out[4096];
    size_t      n = 0;
    while (*s) {
        if (s[0] == '~' && s[1] == '~') {
            char  *end;
            long   times = strtol(s + 2, &end, 10);
            size_t len   = strcspn(end + 1, "}");
            for (long i = 0; i < times; i++, n += len)
                memcpy(out + n, end + 1, len);
            s = end + 1 + len + 1;
        } else out[n++] = *s++;
    }
    out[n] = '\0';
    return out;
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

static const char *const op_names[] = {
    [DGXT_OP_NEG] = "-",     [DGXT_OP_PLUS] = "+",    [DGXT_OP_NOT] = "!",     [DGXT_OP_BITNOT] = "~",  [DGXT_OP_POW] = "**",
    [DGXT_OP_MUL] = "*",     [DGXT_OP_DIV] = "/",     [DGXT_OP_MOD] = "%",     [DGXT_OP_ADD] = "+",     [DGXT_OP_SUB] = "-",
    [DGXT_OP_SHL] = "<<",    [DGXT_OP_SHR] = ">>",    [DGXT_OP_SHLU] = "<<<",  [DGXT_OP_SHRU] = ">>>",  [DGXT_OP_LT] = "<",
    [DGXT_OP_GT] = ">",      [DGXT_OP_LE] = "<=",     [DGXT_OP_GE] = ">=",     [DGXT_OP_EQ] = "==",     [DGXT_OP_NE] = "!=",
    [DGXT_OP_STR_EQ] = "eq", [DGXT_OP_STR_NE] = "ne", [DGXT_OP_STR_LT] = "lt", [DGXT_OP_STR_GT] = "gt", [DGXT_OP_STR_LE] = "le",
    [DGXT_OP_STR_GE] = "ge", [DGXT_OP_IN] = "in",     [DGXT_OP_NI] = "ni",     [DGXT_OP_BITAND] = "&",  [DGXT_OP_BITXOR] = "^",
    [DGXT_OP_BITOR] = "|",   [DGXT_OP_AND] = "&&",    [DGXT_OP_OR] = "||",
};

/* a tree as (op a b), (? a b c), (fn args), numbers as written by Tcl, words as B[...] C[...] Q[...] */
static void dump_node(buf_t *b, const dgxt_parse_t *p, uint32_t n)
{
    const dgxt_expr_t *e = &p->nodes[n];
    char               text[DGXT_NUM_TEXT_MAX];
    switch (e->kind) {
    case DGXT_EXPR_INT:
        bput(b, "%d", (int)e->i);
        break;
    case DGXT_EXPR_FLOAT:
        dgxt_num_float_text(e->f, text);
        bput(b, "%s", text);
        break;
    case DGXT_EXPR_WORD: {
        const dgxt_word_t *w = &p->words[e->word];
        bput(b, "%c[", "BCQ"[w->kind]);
        dump_parts(b, p, w->part, w->nparts);
        bput(b, "]");
        break;
    }
    case DGXT_EXPR_UNARY:
    case DGXT_EXPR_BINARY:
        bput(b, "(%s ", op_names[e->op]);
        dump_node(b, p, e->a);
        if (e->kind == DGXT_EXPR_BINARY) {
            bput(b, " ");
            dump_node(b, p, e->b);
        }
        bput(b, ")");
        break;
    case DGXT_EXPR_COND:
        bput(b, "(? ");
        dump_node(b, p, e->a);
        bput(b, " ");
        dump_node(b, p, e->b);
        bput(b, " ");
        dump_node(b, p, e->c);
        bput(b, ")");
        break;
    case DGXT_EXPR_ELSE:
        bput(b, "(?? ");
        dump_node(b, p, e->a);
        bput(b, " ");
        dump_node(b, p, e->b);
        bput(b, ")");
        break;
    case DGXT_EXPR_CALL:
        bput(b, "(%s", e->op < DGXT_FN_COUNT ? dgxt_fns[e->op].name : "?");
        for (uint32_t a = e->a; a != DGXT_PARSE_NONE; a = p->nodes[a].next) {
            bput(b, " ");
            dump_node(b, p, a);
        }
        bput(b, ")");
        break;
    default:
        bput(b, "<kind %d>", e->kind);
        break;
    }
}

/*
 * The nodes of one expression, first to root: each one's operands come
 * right before it, subtree after subtree, and name it as their parent; all
 * lie inside the expression, and so do their words.
 */
static bool sane_tree(const dgxt_parse_t *p, uint32_t first, uint32_t root, uint32_t from, uint32_t to)
{
    static uint32_t size[ROOM];
    if (root + 1 != p->nnodes || root < first || p->nodes[root].parent != DGXT_PARSE_NONE) return false;
    for (uint32_t k = first; k <= root; k++) {
        const dgxt_expr_t *e = &p->nodes[k];
        uint32_t           kids[ROOM], n = 0;
        if (e->start < from || e->start + e->len > to) return false;
        switch (e->kind) {
        case DGXT_EXPR_INT:
        case DGXT_EXPR_FLOAT:
            break;
        case DGXT_EXPR_WORD: {
            if (e->word >= p->nwords) return false;
            const dgxt_word_t *w = &p->words[e->word];
            if (w->start != e->start || w->len != e->len || w->part + w->nparts > p->nparts) return false;
            break;
        }
        case DGXT_EXPR_UNARY:
            if (e->op > DGXT_OP_BITNOT) return false;
            kids[n++] = e->a;
            break;
        case DGXT_EXPR_BINARY:
            if (e->op < DGXT_OP_POW || e->op > DGXT_OP_OR) return false;
            kids[n++] = e->a;
            kids[n++] = e->b;
            break;
        case DGXT_EXPR_COND:
            kids[n++] = e->a;
            kids[n++] = e->b;
            kids[n++] = e->c;
            break;
        case DGXT_EXPR_ELSE:
            kids[n++] = e->a;
            kids[n++] = e->b;
            break;
        case DGXT_EXPR_CALL:
            if (e->op >= DGXT_FN_COUNT) return false;
            for (uint32_t a = e->a; a != DGXT_PARSE_NONE && n < ROOM; a = p->nodes[a].next)
                kids[n++] = a;
            if (n != e->nargs) return false;
            break;
        default:
            return false;
        }
        size[k]       = 1;
        uint32_t next = k; /* where the subtree of the last operand ends, plus one */
        for (uint32_t i = n; i-- > 0;) {
            uint32_t c = kids[i];
            if (c == DGXT_PARSE_NONE || c + 1 != next || c < first || p->nodes[c].parent != k) return false;
            size[k] += size[c];
            next = c + 1 - size[c];
        }
        if (next != k + 1 - size[k]) return false;
    }
    return size[root] == root + 1 - first;
}

/* an expression's tree, or ERR: its error's text @ its place */
static const char *dump(const char *src)
{
    static buf_t b;
    dgxt_parse_t p;
    uint32_t     root;
    setup(&p, src, strlen(src));
    b.n    = 0;
    b.s[0] = '\0';
    if (dgxt_parse_expr(&p, 0, p.len, 0, &root) != DGXT_PARSE_OK) {
        char msg[512];
        dgxt_parse_error(&p, msg, sizeof msg);
        bput(&b, "ERR: %s @%u", msg, p.err_pos);
        CHECK(p.nwords == 0 && p.nparts == 0 && p.nnodes == 0 && root == DGXT_PARSE_NONE);
        return b.s;
    }
    CHECK(sane_tree(&p, 0, root, 0, p.len));
    dump_node(&b, &p, root);
    return b.s;
}

static void check_dump(const char *src, const char *want)
{
    const char *got = dump(src);
    if (strcmp(got, want)) fprintf(stderr, "expression \"%s\"\n  got  %s\n  want %s\n", src, got, want);
    CHECK(!strcmp(got, want));
}

static void test_trees(void)
{
    static const struct
    {
        const char *src, *want;
    } cases[] = {
        /* precedence and associativity */
        {"1 + 2 * 3",                                             "(+ 1 (* 2 3))"                                                                    },
        {"(1 + 2) * 3",                                           "(* (+ 1 2) 3)"                                                                    },
        {"1 - 2 - 3",                                             "(- (- 1 2) 3)"                                                                    },
        {"8 / 4 % 3 * 2",                                         "(* (% (/ 8 4) 3) 2)"                                                              },
        {"2 ** 3 ** 2",                                           "(** 2 (** 3 2))"                                                                  },
        {"-2 ** 2",                                               "(** (- 2) 2)"                                                                     },
        {"2 ** -1",                                               "(** 2 (- 1))"                                                                     },
        {"2**-2**2",                                              "(** 2 (** (- 2) 2))"                                                              },
        {"2 * 3 ** 2 * 4",                                        "(* (* 2 (** 3 2)) 4)"                                                             },
        {"1 < 2 < 3",                                             "(< (< 1 2) 3)"                                                                    },
        {"1 == 2 eq 3 in 4 ni 5 != 6 ne 7",                       "(ne (!= (ni (in (eq (== 1 2) 3) 4) 5) 6) 7)"                                      },
        {"1 lt 2 gt 3 le 4 ge 5 < 6",                             "(< (ge (le (gt (lt 1 2) 3) 4) 5) 6)"                                              },
        {"1 eq 2 lt 3",                                           "(eq 1 (lt 2 3))"                                                                  },
        {"1 << 2 ge 3 == 4",                                      "(== (ge (<< 1 2) 3) 4)"                                                           },
        {"1 << 2 + 1",                                            "(<< 1 (+ 2 1))"                                                                   },
        {"1 >> 2 <= 3 >= 4 > 5",                                  "(> (>= (<= (>> 1 2) 3) 4) 5)"                                                     },
        {"1 | 2 ^ 3 & 4",                                         "(| 1 (^ 2 (& 3 4)))"                                                              },
        {"1 || 2 && 3",                                           "(|| 1 (&& 2 3))"                                                                  },
        {"1 + 2 << 3 < 4 == 5 & 6 ^ 7 | 8 && 9 || 10",            "(|| (&& (| (^ (& (== (< (<< (+ 1 2) 3) 4) 5) 6) 7) 8) 9) 10)"                     },
        {"1 || 2 && 3 | 4 ^ 5 & 6 == 7 < 8 << 9 + 10 * 11 ** 12", "(|| 1 (&& 2 (| 3 (^ 4 (& 5 (== 6 (< 7 (<< 8 (+ 9 (* 10 (** 11 12)))))))))))"      },
        {"1 * 2 + 3 * 4 - 5",                                     "(- (+ (* 1 2) (* 3 4)) 5)"                                                        },
        {"1 ? 2 : 3 ? 4 : 5",                                     "(? 1 2 (? 3 4 5))"                                                                },
        {"1 ? 2 ? 3 : 4 : 5",                                     "(? 1 (? 2 3 4) 5)"                                                                },
        {"0 || 1 ? 2 : 3",                                        "(? (|| 0 1) 2 3)"                                                                 },
        {"1 ? 2 : 3 || 4",                                        "(? 1 2 (|| 3 4))"                                                                 },
        {"(1 ? 2 : 3) ? 4 : 5",                                   "(? (? 1 2 3) 4 5)"                                                                },
        {"((((1))))",                                             "1"                                                                                },
        {"!~-+1",                                                 "(! (~ (- (+ 1))))"                                                                },
        {"- -1",                                                  "(- (- 1))"                                                                        },
        {"1--1",                                                  "(- 1 (- 1))"                                                                      },
        {"1 - - 1",                                               "(- 1 (- 1))"                                                                      },
        {"!$a && !$b",                                            "(&& (! B[V'a']) (! B[V'b']))"                                                     },
        /* operators written together with their operands */
        {"1eq 1",                                                 "(eq 1 1)"                                                                         },
        {"1 eq1",                                                 "(eq 1 1)"                                                                         },
        {"1eq1",                                                  "(eq 1 1)"                                                                         },
        {"1ne2",                                                  "(ne 1 2)"                                                                         },
        {"2in{1 2}",                                              "(in 2 C[T'1 2'])"                                                                 },
        {"1ni{}",                                                 "(ni 1 C[])"                                                                       },
        {"\"a\"eq\"a\"",                                          "(eq Q[T'a'] Q[T'a'])"                                                             },
        {"{a}ne{b}",                                              "(ne C[T'a'] C[T'b'])"                                                             },
        {"1lt2",                                                  "(lt 1 2)"                                                                         },
        {"\"a\"gt\"b\"",                                          "(gt Q[T'a'] Q[T'b'])"                                                             },
        {"{a}le{b}",                                              "(le C[T'a'] C[T'b'])"                                                             },
        {"1ge$a",                                                 "(ge 1 B[V'a'])"                                                                   },
        {"1&&2||3",                                               "(|| (&& 1 2) 3)"                                                                  },
        {"1**2*3",                                                "(* (** 1 2) 3)"                                                                   },
        {"1<<2<=3",                                               "(<= (<< 1 2) 3)"                                                                  },
        /* white space, a backslash-newline among it */
        {"\n 1 \n+\t2 \v\f\r",                                    "(+ 1 2)"                                                                          },
        {"1 *\\\n   2",                                           "(* 1 2)"                                                                          },
        {"1\\\n+\\\n2",                                           "(+ 1 2)"                                                                          },
        /* numbers */
        {"0x1F",                                                  "31"                                                                               },
        {"0b101",                                                 "5"                                                                                },
        {"0o17",                                                  "15"                                                                               },
        {"010",                                                   "10"                                                                               },
        {"1.5",                                                   "1.5"                                                                              },
        {"1e3",                                                   "1000.0"                                                                           },
        {"1.5e3",                                                 "1500.0"                                                                           },
        {".5",                                                    "0.5"                                                                              },
        {"1.",                                                    "1.0"                                                                              },
        {"1.e3",                                                  "1000.0"                                                                           },
        {"Inf",                                                   "Inf"                                                                              },
        {"infinity",                                              "Inf"                                                                              },
        {"nan",                                                   "NaN"                                                                              },
        {"NaN(1f)",                                               "NaN"                                                                              },
        {"2147483647",                                            "2147483647"                                                                       },
        {"-2147483647",                                           "(- 2147483647)"                                                                   },
        {"-2147483648",                                           "-2147483648"                                                                      },
        {"-0x80000000",                                           "-2147483648"                                                                      },
        {"-0b10000000000000000000000000000000",                   "-2147483648"                                                                      },
        {"- -2147483648",                                         "(- -2147483648)"                                                                  },
        {"1 - -2147483648",                                       "(- 1 -2147483648)"                                                                },
        /* [dgx] a float literal is a float: 2147483648.0 is written back with the fewest digits that read as it */
        {"-2147483648.0",                                         "(- 2147483600.0)"                                                                 },
        {"2147483648.0",                                          "2147483600.0"                                                                     },
        {"inf(1)",                                                "ERR: missing operator at _@_\nin expression \"inf_@_(1)\" @3"                     },
        /* operands */
        {"$a",                                                    "B[V'a']"                                                                          },
        {"$a(x) + ${a b} - $::g * $a::b / $(i)",                  "(- (+ B[E'a'(T'x')] B[V'a b']) (/ (* B[V'::g'] B[V'a::b']) B[M'i']))"             },
        {"$a($b) eq $a([c]$d(e))",                                "(eq B[E'a'(V'b')] B[E'a'(X'c' E'd'(T'e'))])"                                      },
        {"[list 1] + [a [b] {c}]",                                "(+ B[X'list 1'] B[X'a [b] {c}'])"                                                 },
        {"\"a $b [c] \\n\" ne {d $e [f] \\n}",                    "(ne Q[T'a ' V'b' T' ' X'c' T' ' S'\\n'] C[T'd $e [f] \\n'])"                      },
        {"{a\\\n b} eq \"c\\\n d\"",                              "(eq C[T'a' S'\\\n ' T'b'] Q[T'c' S'\\\n ' T'd'])"                                 },
        {"\"\" eq {}",                                            "(eq Q[] C[])"                                                                     },
        {"true && no || t || of || Y || FALSE",                   "(|| (|| (|| (|| (&& B[T'true'] B[T'no']) B[T't']) B[T'of']) B[T'Y']) B[T'FALSE'])"},
        {"[a]",                                                   "B[X'a']"                                                                          },
        {"[a)]",                                                  "B[X'a)']"                                                                         },
        /* math functions */
        {"sin(0)",                                                "(sin 0)"                                                                          },
        {"sin (0)",                                               "(sin 0)"                                                                          },
        {"max\n(1)",                                              "(max 1)"                                                                          },
        {"max(1, 2, 3)",                                          "(max 1 2 3)"                                                                      },
        {"rand()",                                                "(rand)"                                                                           },
        {"rand( )",                                               "(rand)"                                                                           },
        {"atan2(1,2) + hypot(max(1,2),min(3,4,5))",               "(+ (atan2 1 2) (hypot (max 1 2) (min 3 4 5)))"                                    },
        {"abs(-2147483648)",                                      "(abs -2147483648)"                                                                },
        {"int(1.5) + double(1) + round(1) + floor(1) + ceil(1)",  "(+ (+ (+ (+ (int 1.5) (double 1)) (round 1)) (floor 1)) (ceil 1))"                },
        {"sqrt(1)*cos(1)*tan(1)*asin(1)*acos(1)*atan(1)",         "(* (* (* (* (* (sqrt 1) (cos 1)) (tan 1)) (asin 1)) (acos 1)) (atan 1))"          },
        {"pow(1,2)*exp(1)*log(1)*log10(1)*fmod(1,2)*bool(1)",     "(* (* (* (* (* (pow 1 2) (exp 1)) (log 1)) (log10 1)) (fmod 1 2)) (bool 1))"      },
        {"srand(1)",                                              "(srand 1)"                                                                        },
        {"bits(-1) + smoothstep(0.5)",                            "(+ (bits (- 1)) (smoothstep 0.5))"                                                },
        {"max(1 ? 2 : 3, (4, 5) ? 6 : 7)",
         "ERR: unexpected \",\" outside function argument list\nin expression \"max(1 ? 2 : 3, (4, 5) ? 6 : 7)\" @17"                                },
        {"max(1 ? 2 : 3, -(4) ? 6 : 7)",                          "(max (? 1 2 3) (? (- 4) 6 7))"                                                    },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        check_dump(cases[i].src, cases[i].want);
}

/* errors and the texts tclsh 8.6 gives for them, with the place each is reported at */
static void test_errors(void)
{
    static const struct
    {
        const char *src, *text;
        uint32_t    pos;
    } cases[] = {
        {"",                                  "empty expression\nin expression \"\"",                                                                          0  },
        {" ",                                 "empty expression\nin expression \" \"",                                                                         0  },
        {"1 +",                               "missing operand at _@_\nin expression \"1 +_@_\"",                                                              3  },
        {"1 2",                               "missing operator at _@_\nin expression \"1 _@_2\"",                                                             2  },
        {"(1",                                "unbalanced open paren\nin expression \"(1\"",                                                                   0  },
        {"1)",                                "unbalanced close paren\nin expression \"1)\"",                                                                  1  },
        {"1,2",                               "unexpected \",\" outside function argument list\nin expression \"1,2\"",                                        1  },
        {"1?2",                               "missing operator \":\" at _@_\nin expression \"1?2_@_\"",                                                       3  },
        {"1:2",                               "unexpected operator \":\" without preceding \"?\"\nin expression \"1:2\"",                                      1  },
        {"1 @ 2",                             "invalid character \"@\"\nin expression \"1 @ 2\"",                                                              2  },
        {"1.5.3",                             "missing operator at _@_\nin expression \"1.5_@_.3\"",                                                           3  },
        {"#1",                                "invalid character \"#\"\nin expression \"#1\"",                                                                 0  },
        {"$",                                 "invalid character \"$\"\nin expression \"$\"",                                                                  0  },
        {"$x$x",                              "missing operator at _@_\nin expression \"$x_@_$x\"",                                                            2  },
        {"[list 1][list 2]",                  "missing operator at _@_\nin expression \"[list 1]_@_[list 2]\"",                                                8  },
        {"$x(",                               "missing )\nin expression \"$x(\"",                                                                              0  },
        {"sin(1,)",                           "missing function argument at _@_\nin expression \"sin(1,_@_)\"",                                                6  },
        {"sin(,1)",                           "missing function argument at _@_\nin expression \"sin(_@_,1)\"",                                                4  },
        {"sin(0,",                            "missing function argument at _@_\nin expression \"sin(0,_@_\"",                                                 6  },
        {"abs(1",                             "unbalanced open paren\nin expression \"abs(1\"",                                                                3  },
        {"abs((1)",                           "unbalanced open paren\nin expression \"abs((1)\"",                                                              3  },
        {"ab(",                               "unbalanced open paren\nin expression \"ab(\"",                                                                  2  },
        {"max(1,,2)",                         "missing operand at _@_\nin expression \"max(1,_@_,2)\"",                                                        6  },
        {"1(2)",                              "missing operator at _@_\nin expression \"1_@_(2)\"",                                                            1  },
        {"1::x",                              "missing operand at _@_\nin expression \"1:_@_:x\"",                                                             2  },
        {"é",                                 "invalid character \"é\"\nin expression \"é\"",                                                                  0  },
        {"_a",                                "invalid character \"_\"\nin expression \"_a\"",                                                                 0  },
        {"sin(0)(1)",                         "missing operator at _@_\nin expression \"sin(0)_@_(1)\"",                                                       6  },
        {"\"a\" \"b\"",                       "missing operator at _@_\nin expression \"\"a\" _@_\"b\"\"",                                                     4  },
        {"{a}{b}",                            "missing operator at _@_\nin expression \"{a}_@_{b}\"",                                                          3  },
        {"eq",                                "missing operand at _@_\nin expression \"_@_eq\"",                                                               0  },
        {"1 eq",                              "missing operand at _@_\nin expression \"1 eq_@_\"",                                                             4  },
        {"in 1",                              "missing operand at _@_\nin expression \"_@_in 1\"",                                                             0  },
        {"1 ? 2",                             "missing operator \":\" at _@_\nin expression \"1 ? 2_@_\"",                                                     5  },
        {"1 ? : 3",                           "missing operand at _@_\nin expression \"1 ? _@_: 3\"",                                                          4  },
        {"? 1",                               "missing operand at _@_\nin expression \"_@_? 1\"",                                                              0  },
        {"()",                                "empty subexpression at _@_\nin expression \"(_@_)\"",                                                           1  },
        {"\"abc",                             "missing \"\nin expression \"\"abc\"",                                                                           0  },
        {"{abc",                              "missing close-brace\nin expression \"{abc\"",                                                                   0  },
        {"[abc",                              "missing close-bracket\nin expression \"[abc\"",                                                                 0  },
        {"${x",                               "missing close-brace for variable name\nin expression \"${x\"",                                                  0  },
        {"\"a\"]",                            "invalid character \"]\"\nin expression \"\"a\"]\"",                                                             3  },
        {"1]",                                "invalid character \"]\"\nin expression \"1]\"",                                                                 1  },
        {"1}",                                "invalid character \"}\"\nin expression \"1}\"",                                                                 1  },
        {"1;",                                "invalid character \";\"\nin expression \"1;\"",                                                                 1  },
        {"1 \\ 2",                            "invalid character \"\\\"\nin expression \"1 \\ 2\"",                                                            2  },
        {"1 eq_1",                            "invalid character \"_\"\nin expression \"1 eq_1\"",                                                             4  },
        {"inf(1)",                            "missing operator at _@_\nin expression \"inf_@_(1)\"",                                                          3  },
        {"le 1",                              "missing operand at _@_\nin expression \"_@_le 1\"",                                                             0  },
        {"$+1",                               "invalid character \"$\"\nin expression \"$+1\"",                                                                0  },
        {"(1,2)",                             "unexpected \",\" outside function argument list\nin expression \"(1,2)\"",                                      2  },
        {"max(1,(2,3))",                      "unexpected \",\" outside function argument list\nin expression \"max(1,(2,3))\"",                               8  },
        {"(1 ? 2 )",                          "missing operator \":\" at _@_\nin expression \"(1 ? 2 _@_)\"",                                                  7  },
        {"1 ? 2 ",                            "missing operator \":\" at _@_\nin expression \"1 ? 2 _@_\"",                                                    6  },
        {".",                                 "invalid character \".\"\nin expression \".\"",                                                                  0  },
        {"1 +   ",                            "missing operand at _@_\nin expression \"1 +   _@_\"",                                                           6  },
        {"(1 + )",                            "missing operand at _@_\nin expression \"(1 + _@_)\"",                                                           5  },
        {"1 + $",                             "invalid character \"$\"\nin expression \"1 + $\"",                                                              4  },
        {"1 $",                               "missing operator at _@_\nin expression \"1 _@_$\"",                                                             2  },
        {"1 = 1",                             "incomplete operator \"=\"\nin expression \"1 = 1\"",                                                            2  },
        {"1 !== 1",                           "incomplete operator \"=\"\nin expression \"1 !== 1\"",                                                          4  },
        {"1 & & 2",                           "missing operand at _@_\nin expression \"1 & _@_& 2\"",                                                          4  },
        {"1 <> 2",                            "missing operand at _@_\nin expression \"1 <_@_> 2\"",                                                           3  },
        {"sin(1,2) 3",                        "missing operator at _@_\nin expression \"sin(1,2) _@_3\"",                                                      9  },
        {"1 ? 2 : (3",                        "unbalanced open paren\nin expression \"1 ? 2 : (3\"",                                                           8  },
        {"((((1)))",                          "unbalanced open paren\nin expression \"((((1)))\"",                                                             0  },
        {"(((1))))",                          "unbalanced close paren\nin expression \"(((1))))\"",                                                            7  },
        {"1 ! 1",                             "missing operator at _@_\nin expression \"1 _@_! 1\"",                                                           2  },
        {"1 ~ 1",                             "missing operator at _@_\nin expression \"1 _@_~ 1\"",                                                           2  },
        {"-",                                 "missing operand at _@_\nin expression \"-_@_\"",                                                                1  },
        {"1 *)",                              "missing operand at _@_\nin expression \"1 *_@_)\"",                                                             3  },
        {"1 ?,",                              "missing operand at _@_\nin expression \"1 ?_@_,\"",                                                             3  },
        {"max(1,)",                           "missing function argument at _@_\nin expression \"max(1,_@_)\"",                                                6  },
        {"abs(,",                             "missing function argument at _@_\nin expression \"abs(_@_,\"",                                                  4  },
        {"(,",                                "missing operand at _@_\nin expression \"(_@_,\"",                                                               1  },
        {")+1",                               "unbalanced close paren\nin expression \")+1\"",                                                                 0  },
        {",",                                 "missing operand at _@_\nin expression \"_@_,\"",                                                                0  },
        {"(1:2)+3",                           "unexpected operator \":\" without preceding \"?\"\nin expression \"(1:2)+3\"",                                  2  },
        {"1:2)",                              "unbalanced close paren\nin expression \"1:2)\"",                                                                3  },
        {"1:(2",                              "unbalanced open paren\nin expression \"1:(2\"",                                                                 2  },
        {"1:2 3",                             "missing operator at _@_\nin expression \"1:2 _@_3\"",                                                           4  },
        {"(1 ? 2",                            "missing operator \":\" at _@_\nin expression \"(1 ? 2_@_\"",                                                    6  },
        {"1 ? (2",                            "unbalanced open paren\nin expression \"1 ? (2\"",                                                               4  },
        {"1:2:3",                             "unexpected operator \":\" without preceding \"?\"\nin expression \"1:2:3\"",                                    3  },
        {"1:2 ? 3",                           "missing operator \":\" at _@_\nin expression \"1:2 ? 3_@_\"",                                                   7  },
        {"1?2:3:",                            "missing operand at _@_\nin expression \"1?2:3:_@_\"",                                                           6  },
        {"1 ? 2:3:4",                         "unexpected operator \":\" without preceding \"?\"\nin expression \"1 ? 2:3:4\"",                                7  },
        {"(1 ? 2 : 3 : 4)",                   "unexpected operator \":\" without preceding \"?\"\nin expression \"(1 ? 2 : 3 : 4)\"",                          11 },
        {"{a {b",                             "missing close-brace\nin expression \"{a {b\"",                                                                  0  },
        {"{a\n# {\n}",                        "missing close-brace: possible unbalanced brace in comment\nin expression \"{a\n# {\n}\"",                       0  },
        {"\"a $b(c",                          "missing )\nin expression \"\"a $b(c\"",                                                                         3  },
        {"\"a ${c",                           "missing close-brace for variable name\nin expression \"\"a ${c\"",                                              3  },
        {"[list {a}x ]",                      "extra characters after close-brace\nin expression \"[list {a}x ]\"",                                            9  },
        {"\"a [list {a}x]\"",                 "extra characters after close-brace\nin expression \"\"a [list {a}x]\"\"",                                       12 },
        {"$a($b($c($d",                       "missing )\nin expression \"$a($b($c($d\"",                                                                      6  },
        {"1 + [list 2",                       "missing close-bracket\nin expression \"1 + [list 2\"",                                                          4  },
        {"1 + \\\n",                          "missing operand at _@_\nin expression \"1 + \\\n_@_\"",                                                         6  },
        {"\\\n",                              "empty expression\nin expression \"\\\n\"",                                                                      0  },
        {"~~60{1+}+",                         "missing operand at _@_\nin expression \"...+1+1+1+1+1+1+1+1+1+1++_@_\"",                                        121},
        {"~~60{1+}2 3",                       "missing operator at _@_\nin expression \"...1+1+1+1+1+1+1+1+1+1+2 _@_3\"",                                      122},
        {"1 2 ~~60{+1}",                      "missing operator at _@_\nin expression \"1 _@_2 +1+1+1+1+1+1+1+1+1+1...\"",                                     2  },
        {"~~30{1+}1 2 ~~60{+1}",              "missing operator at _@_\nin expression \"...1+1+1+1+1+1+1+1+1+1+1 _@_2 +1+1+1+1+1+1+1+1+1+1...\"",              62 },
        {"~~30{1+}1 @ 1",                     "invalid character \"@\"\nin expression \"...1+1+1+1+1+1+1+1+1+1+1 @ 1\"",                                       62 },
        {"~~30{1+}1 + {a ~~300{b}",           "missing close-brace\nin expression \"...1+1+1+1+1+1+1+1+1+1 + {a bbbbbbbbbbbbbbbbbbbb...\"",                    64 },
        {"~~30{é} 2",                         "invalid character \"é\"\nin expression \"éééééééééééé...\"",                                                    0  },
        {"~~12{1+}1 @ 1",                     "invalid character \"@\"\nin expression \"...1+1+1+1+1+1+1+1+1+1+1 @ 1\"",                                       26 },
        {"~~12{1+}1@ 1",                      "invalid character \"@\"\nin expression \"...+1+1+1+1+1+1+1+1+1+1+1@ 1\"",                                       25 },
        {"1 @ ~~12{1+}11",                    "invalid character \"@\"\nin expression \"1 @ 1+1+1+1+1+1+1+1+1+1+1...\"",                                       2  },
        {"1 @ ~~11{1+}11",                    "invalid character \"@\"\nin expression \"1 @ 1+1+1+1+1+1+1+1+1+1+1...\"",                                       2  },
        {"~~20{1+}1 éé ~~20{+1}",             "invalid character \"é\"\nin expression \"...1+1+1+1+1+1+1+1+1+1+1 éé +1+1+1+1+1+1+1+1+1+...\"",                 42 },
        {"~~20{1+}abs((1)",                   "unbalanced open paren\nin expression \"...+1+1+1+1+1+1+1+abs((1)\"",                                            43 },
        {"~~20{1+}1)",                        "unbalanced close paren\nin expression \"...+1+1+1+1+1+1+1+1+1+1+1)\"",                                          41 },
        {"~~20{1+}1,2",                       "unexpected \",\" outside function argument list\nin expression \"...+1+1+1+1+1+1+1+1+1+1+1,2\"",                41 },
        {"~~20{1+}1?2 ~~20{+1}",              "missing operator \":\" at _@_\nin expression \"...+1+1+1+1+1+1+1+1+1+1+1_@_\"",                                 84 },
        {"~~20{1+}sin(,1)~~20{+1}",           "missing function argument at _@_\nin expression \"...1+1+1+1+1+1+1+1+1+sin(_@_,1)+1+1+1+1+1+1+1+1+1+...\"",     44 },
        {"~~20{1+}()~~20{+1}",                "empty subexpression at _@_\nin expression \"...+1+1+1+1+1+1+1+1+1+1+(_@_)+1+1+1+1+1+1+1+1+1+1+...\"",           41 },
        {"~~20{1+}((1)~~20{+1}",              "unbalanced open paren\nin expression \"...+1+1+1+1+1+1+1+1+1+1+1\"",                                            40 },
        {"~~20{1+}(1))~~20{+1}",              "unbalanced close paren\nin expression \"...+1+1+1+1+1+1+1+1+1+(1))+1+1+1+1+1+1+1+1+1+1+1...\"",                 43 },
        {"~~20{1+}$a(~~20{1+}1",              "missing )\nin expression \"...1+1+1+1+1+1+1+1+1+1+$a(1+1+1+1+1+1+1+1+1+1+1+...\"",                              40 },
        {"~~20{1+}1 = ~~20{+1}",              "incomplete operator \"=\"\nin expression \"...1+1+1+1+1+1+1+1+1+1+1 = +1+1+1+1+1+1+1+1+1+1+...\"",              42 },
        {"(1:2)~~20{+1}",                     "unexpected operator \":\" without preceding \"?\"\nin expression \"(1:2)+1+1+1+1+1+1+1+1+1+1+1...\"",           2  },
        {"max(1:2,3)~~20{+1}",                "unexpected operator \":\" without preceding \"?\"\nin expression \"max(1:2,3)+1+1+1+1+1+1+1+1+1+1...\"",        5  },
        {"1:2?3:4~~20{+1}",                   "unexpected operator \":\" without preceding \"?\"\nin expression \"...+1+1+1+1+1+1+1+1+1+1+1\"",                1  },
        {"1?2:3:4:5~~20{+1}",                 "unexpected operator \":\" without preceding \"?\"\nin expression \"1?2:3:4:5+1+1+1+1+1+1+1+1+1+1+...\"",        7  },
        {"~~20{1+}1 + max  (4, 2:3)~~20{+1}",
         "unexpected operator \":\" without preceding \"?\"\nin expression \"...1+1+1+1 + max  (4, 2:3)+1+1+1+1+1+1+1+1+1+1+1...\"",                           54 },
        {"~~20{1+}1:2:3 4",                   "unexpected operator \":\" without preceding \"?\"\nin expression \"...+1+1+1+1+1+1+1+1+1+1:2:3 4\"",            43 },
        {"~~20{1+}[list a ~~30{b}",           "missing close-bracket\nin expression \"...1+1+1+1+1+1+1+1+1+1+1+[list a bbbbbbbbbbbbbbb...\"",                  40 },
        {"~~20{1+}[list {a ~~30{b}",          "missing close-brace\nin expression \"...1+1+1+1+1+1+1+1+[list {a bbbbbbbbbbbbbbbbbbbb...\"",                    46 },
        {"~~20{1+}\"a [list b ~~30{b}",       "missing close-bracket\nin expression \"...+1+1+1+1+1+1+1+1+1+\"a [list b bbbbbbbbbbbbbbb...\"",                 43 },
        {"~~20{1+}{a {b ~~30{b}",             "missing close-brace\nin expression \"...1+1+1+1+1+1+1+1+1+1+1+{a {b bbbbbbbbbbbbbbbbb...\"",                    40 },
        {"~~20{1+}\"a $b(c ~~30{b}",          "missing )\nin expression \"...+1+1+1+1+1+1+1+1+\"a $b(c bbbbbbbbbbbbbbbbbbbb...\"",                             43 },
        {"~~20{1+}\"a ${c ~~30{b}",           "missing close-brace for variable name\nin expression \"...1+1+1+1+1+1+1+1+1+\"a ${c bbbbbbbbbbbbbbbbbbbb...\"",
         43                                                                                                                                                       },
        {"~~20{1+}[list {a}x ]~~30{b}",       "extra characters after close-brace\nin expression \"...+1+1+1+1+1+1+[list {a}x ]bbbbbbbbbbbbbbbbbbb...\"",
         49                                                                                                                                                       },
        {"~~20{1+}\"a [list {a}x]\" ~~30{b}",
         "extra characters after close-brace\nin expression \"...1+1+1+1+1+\"a [list {a}x]\" bbbbbbbbbbbbbbbbbb...\"",                                         52 },
        {"~~20{1+}$a($b($c($d ~~30{b}",       "missing )\nin expression \"...1+1+1+1+1+1+1+$a($b($c($d bbbbbbbbbbbbbbbbbbb...\"",                              46 },
        {"~~20{1+}\"~~30{b}",                 "missing \"\nin expression \"...1+1+1+1+1+1+1+1+1+1+1+\"bbbbbbbbbbbbbbbbbbbbbb...\"",                            40 },
        {"{~~25{b}",                          "missing close-brace\nin expression \"{bbbbbbbbbbbbbbbbbbbbbb...\"",                                             0  },
        {"{~~24{b}",                          "missing close-brace\nin expression \"{bbbbbbbbbbbbbbbbbbbbbbbb\"",                                              0  },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char want[512];
        snprintf(want, sizeof want, "ERR: %s @%u", cases[i].text, cases[i].pos);
        check_dump(expand(cases[i].src), want);
    }
}

/* barewords and what Tcl 8.6 says they should be, after the expression, with the place each is reported at */
static void test_barewords(void)
{
    static const struct
    {
        const char *src, *text;
        uint32_t    pos;
    } cases[] = {
        {"1e5x",      "invalid bareword \"1e5x\"\nin expression \"1e5x\";\nshould be \"$1e5x\" or \"{1e5x}\" or \"1e5x(...)\" or ...",                     0},
        {"0x",        "invalid bareword \"0x\"\nin expression \"0x\";\nshould be \"$0x\" or \"{0x}\" or \"0x(...)\" or ...",                               0},
        {"1a",        "invalid bareword \"1a\"\nin expression \"1a\";\nshould be \"$1a\" or \"{1a}\" or \"1a(...)\" or ...",                               0},
        {"infinite",
         "invalid bareword \"infinite\"\nin expression \"infinite\";\nshould be \"$infinite\" or \"{infinite}\" or \"infinite(...)\" or ...",              0},
        {"o",         "invalid bareword \"o\"\nin expression \"o\";\nshould be \"$o\" or \"{o}\" or \"o(...)\" or ...",                                    0},
        {"1e",        "invalid bareword \"1e\"\nin expression \"1e\";\nshould be \"$1e\" or \"{1e}\" or \"1e(...)\" or ...",                               0},
        {"1true",     "invalid bareword \"1true\"\nin expression \"1true\";\nshould be \"$1true\" or \"{1true}\" or \"1true(...)\" or ...",                0},
        {"1_0",       "invalid bareword \"1_0\"\nin expression \"1_0\";\nshould be \"$1_0\" or \"{1_0}\" or \"1_0(...)\" or ...",                          0},
        {"aé",        "invalid bareword \"a\"\nin expression \"aé\";\nshould be \"$a\" or \"{a}\" or \"a(...)\" or ...",                                   0},
        {"x",         "invalid bareword \"x\"\nin expression \"x\";\nshould be \"$x\" or \"{x}\" or \"x(...)\" or ...",                                    0},
        {"sin",       "invalid bareword \"sin\"\nin expression \"sin\";\nshould be \"$sin\" or \"{sin}\" or \"sin(...)\" or ...",                          0},
        {"{a}b",      "invalid bareword \"b\"\nin expression \"{a}b\";\nshould be \"$b\" or \"{b}\" or \"b(...)\" or ...",                                 3},
        {"\"a\"b",    "invalid bareword \"b\"\nin expression \"\"a\"b\";\nshould be \"$b\" or \"{b}\" or \"b(...)\" or ...",                               3},
        {"$x b",      "invalid bareword \"b\"\nin expression \"$x b\";\nshould be \"$b\" or \"{b}\" or \"b(...)\" or ...",                                 3},
        {"[list 1]b", "invalid bareword \"b\"\nin expression \"[list 1]b\";\nshould be \"$b\" or \"{b}\" or \"b(...)\" or ...",                            8},
        {"1 eqx 1",   "invalid bareword \"eqx\"\nin expression \"1 eqx 1\";\nshould be \"$eqx\" or \"{eqx}\" or \"eqx(...)\" or ...",                      2},
        {"1 let 2",   "invalid bareword \"let\"\nin expression \"1 let 2\";\nshould be \"$let\" or \"{let}\" or \"let(...)\" or ...",                      2},
        {"1 gte 2",   "invalid bareword \"gte\"\nin expression \"1 gte 2\";\nshould be \"$gte\" or \"{gte}\" or \"gte(...)\" or ...",                      2},
        {"sin(1)x",   "invalid bareword \"x\"\nin expression \"sin(1)x\";\nshould be \"$x\" or \"{x}\" or \"x(...)\" or ...",                              6},
        {"1.5x",      "invalid bareword \"x\"\nin expression \"1.5x\";\nshould be \"$x\" or \"{x}\" or \"x(...)\" or ...",                                 3},
        {"1e+5x",     "invalid bareword \"x\"\nin expression \"1e+5x\";\nshould be \"$x\" or \"{x}\" or \"x(...)\" or ...",                                4},
        {"0x1g",      "invalid bareword \"0x1g\"\nin expression \"0x1g\";\nshould be \"$0x1g\" or \"{0x1g}\" or \"0x1g(...)\" or ...",                     0},
        {"(1 ? 2 x",  "invalid bareword \"x\"\nin expression \"(1 ? 2 x\";\nshould be \"$x\" or \"{x}\" or \"x(...)\" or ...",                             7},
        {"1:2 x",     "invalid bareword \"x\"\nin expression \"1:2 x\";\nshould be \"$x\" or \"{x}\" or \"x(...)\" or ...",                                4},
        {"~~25{a}",
         "invalid bareword \"aaaaaaaaaaaaaaaaaaaaaa...\"\nin expression \"aaaaaaaaaaaaaaaaaaaaaa...\";\nshould be \"$aaaaaaaaaaaaaaaaaaaaaa...\" or "
         "\"{aaaaaaaaaaaaaaaaaaaaaa...}\" or \"aaaaaaaaaaaaaaaaaaaaaa...(...)\" or ...",                                                                   0},
        {"~~24{a}",
         "invalid bareword \"aaaaaaaaaaaaaaaaaaaaaaaa\"\nin expression \"aaaaaaaaaaaaaaaaaaaaaaaa\";\nshould be \"$aaaaaaaaaaaaaaaaaaaaaaaa\" or "
         "\"{aaaaaaaaaaaaaaaaaaaaaaaa}\" or \"aaaaaaaaaaaaaaaaaaaaaaaa(...)\" or ...",                                                                     0},
        /* one that begins as a number of 0b or 0o and is none, read up to where Tcl stops: at the 0 alone, or before a digit */
        {"0b",        "invalid bareword \"0b\"\nin expression \"0b\";\nshould be \"$0b\" or \"{0b}\" or \"0b(...)\" or ... (invalid binary number?)",      0},
        {"0b2",       "invalid bareword \"0b2\"\nin expression \"0b2\";\nshould be \"$0b2\" or \"{0b2}\" or \"0b2(...)\" or ... (invalid binary number?)",
         0                                                                                                                                                  },
        {"0b12",
         "invalid bareword \"0b12\"\nin expression \"0b12\";\nshould be \"$0b12\" or \"{0b12}\" or \"0b12(...)\" or ... (invalid binary number?)",         0},
        {"1 + 0o",    "invalid bareword \"0o\"\nin expression \"1 + 0o\";\nshould be \"$0o\" or \"{0o}\" or \"0o(...)\" or ... (invalid octal number?)",
         4                                                                                                                                                  },
        {"0o8",       "invalid bareword \"0o8\"\nin expression \"0o8\";\nshould be \"$0o8\" or \"{0o8}\" or \"0o8(...)\" or ... (invalid octal number?)",
         0                                                                                                                                                  },
        {"0o78",
         "invalid bareword \"0o78\"\nin expression \"0o78\";\nshould be \"$0o78\" or \"{0o78}\" or \"0o78(...)\" or ... (invalid octal number?)",          0},
        /* one whose number stops before a letter, or of another prefix: a bareword alone */
        {"0b1x",      "invalid bareword \"0b1x\"\nin expression \"0b1x\";\nshould be \"$0b1x\" or \"{0b1x}\" or \"0b1x(...)\" or ...",                     0},
        {"0o7x",      "invalid bareword \"0o7x\"\nin expression \"0o7x\";\nshould be \"$0o7x\" or \"{0o7x}\" or \"0o7x(...)\" or ...",                     0},
        {"0B2",       "invalid bareword \"0B2\"\nin expression \"0B2\";\nshould be \"$0B2\" or \"{0B2}\" or \"0B2(...)\" or ...",                          0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char want[512];
        snprintf(want, sizeof want, "ERR: %s @%u", cases[i].text, cases[i].pos);
        check_dump(expand(cases[i].src), want);
    }
}

/* where this Tcl differs from Tcl 8.6 on purpose */
static void test_dgx(void)
{
    static const struct
    {
        const char *src, *want;
    } cases[] = {
        /* [dgx] leading zeros do not make a number octal: 08 is 8, an error in Tcl 8.6 */
        {"08",           "8"                       },
        {"0009 + 1",     "(+ 9 1)"                 },
        /* [dgx] an integer literal outside int32_t is an error, once the expression has no other */
        {"2147483648",   "ERR: integer overflow @0"},
        {"0x80000000",   "ERR: integer overflow @0"},
        {"-2147483649",  "ERR: integer overflow @1"},
        {"- 2147483648", "ERR: integer overflow @2"},
        {"-+2147483648", "ERR: integer overflow @2"},
        {"1-2147483648", "ERR: integer overflow @2"},
        {"-2147483648x", "ERR: invalid bareword \"2147483648x\"\nin expression \"-2147483648x\";\nshould be \"$2147483648x\" or \"{2147483648x}\" or "
         "\"2147483648x(...)\" or ... @1"                           },
        {"2147483648 +",              "ERR: missing operand at _@_\nin expression \"2147483648 +_@_\" @12"},
        {"99999999999 + 2147483648",              "ERR: integer overflow @0"               },
        /* [dgx] the value past the edge of a vector: it follows an element, and binds tighter than all */
        {"$v($i) ?? 1 + 2", "(+ (?? B[E'v'(V'i')] 1) 2)"},
        {"-$v($i,$j) ?? -$w ** 2", "(** (- (?? B[E'v'(V'i' T',' V'j')] (- B[V'w']))) 2)"},
        {"$c ? $v($i)??1 : 2", "(? B[V'c'] (?? B[E'v'(V'i')] 1) 2)"},
        {"$v ?? 1", "ERR: operator \"??\" follows only an element of a vector, $name(index)\nin expression \"$v ?? 1\" @3"},
        {"3 ?? 1", "ERR: operator \"??\" follows only an element of a vector, $name(index)\nin expression \"3 ?? 1\" @2"},
        {"($v($i)) ?? 1", "ERR: operator \"??\" follows only an element of a vector, $name(index)\nin expression \"($v($i)) ?? 1\" @9"},
        {"$v($i) ??", "ERR: missing operand at _@_\nin expression \"$v($i) ??_@_\" @9"},
        {"?? 1", "ERR: missing operand at _@_\nin expression \"_@_?? 1\" @0"},
        {"$v($i) ?? 1 ?? 2", "ERR: operator \"??\" follows only an element of a vector, $name(index)\nin expression \"$v($i) ?? 1 ?? 2\" @12"},
        /* [dgx] a math function is checked when the expression is parsed, not when it runs */
        {"foo(1)",              "ERR: invalid command name \"tcl::mathfunc::foo\" @0"                 },
        {"wide(1)",              "ERR: invalid command name \"tcl::mathfunc::wide\" @0"              },
        {"Abs(1)",              "ERR: invalid command name \"tcl::mathfunc::Abs\" @0"                  },
        {"1 + true(1)",              "ERR: invalid command name \"tcl::mathfunc::true\" @4"         },
        {"1e5x(1)",              "ERR: invalid command name \"tcl::mathfunc::1e5x\" @0"                      },
        {"foo(1) 2",              "ERR: missing operator at _@_\nin expression \"foo(1) _@_2\" @7"        },
        {"foo(2147483648)",              "ERR: integer overflow @4"               },
        {"sin(1,2)",              "ERR: too many arguments for math function \"sin\" @0"               },
        {"sin()",              "ERR: not enough arguments for math function \"sin\" @0"                  },
        {"min()",              "ERR: not enough arguments to math function \"min\" @0"               },
        {"max()",              "ERR: not enough arguments to math function \"max\" @0"                  },
        {"rand(1)",              "ERR: too many arguments for math function \"rand\" @0"             },
        {"1 + srand()",              "ERR: not enough arguments for math function \"srand\" @4"              },
        {"bits(1, 2)",              "ERR: too many arguments for math function \"bits\" @0"              },
        {"smoothstep()",              "ERR: not enough arguments for math function \"smoothstep\" @0"              },
        /* [dgx] a character beyond U+FFFF is one character */
        {"\xf0\x9f\x98\x80", "ERR: invalid character \"\xf0\x9f\x98\x80\"\nin expression \"\xf0\x9f\x98\x80\" @0"        },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
        check_dump(cases[i].src, cases[i].want);

    /* every math function with its counts of arguments, as Tcl words the errors */
    for (int fn = 0; fn < DGXT_FN_COUNT; fn++) {
        const dgxt_fn_info_t *f = &dgxt_fns[fn];
        for (int n = 0; n <= 4; n++) {
            static buf_t src, want;
            src.n = want.n = 0;
            bput(&src, "%s(", f->name);
            for (int a = 0; a < n; a++)
                bput(&src, a ? ",%d" : "%d", a);
            bput(&src, ")");
            if (n < f->min) bput(&want, "ERR: not enough arguments %s math function \"%s\" @0", f->max == DGXT_FN_ANY ? "to" : "for", f->name);
            else if (f->max != DGXT_FN_ANY && n > f->max) bput(&want, "ERR: too many arguments for math function \"%s\" @0", f->name);
            else {
                bput(&want, "(%s", f->name);
                for (int a = 0; a < n; a++)
                    bput(&want, " %d", a);
                bput(&want, ")");
            }
            check_dump(src.s, want.s);
            dgxt_parse_t p;
            uint32_t     root;
            setup(&p, src.s, src.n);
            if (dgxt_parse_expr(&p, 0, p.len, 0, &root) == DGXT_PARSE_OK) CHECK(nodes[root].op == fn && nodes[root].nargs == n);
        }
    }
    CHECK(DGXT_FN_COUNT == 27 && dgxt_fns[DGXT_FN_ABS].min == 1 && dgxt_fns[DGXT_FN_SRAND].max == 1);
}

/* an expression inside a script keeps its offsets and lines; the quote of an error is the expression's own */
static void test_range(void)
{
    const char  *src = "set a 1\nif {\n  $a > 1 &&\n  [f $a]\n} {}\n";
    dgxt_parse_t p;
    uint32_t     root;
    setup(&p, src, strlen(src));
    const char *open = strchr(src, '{'), *close = strchr(open, '}');
    uint32_t    from = (uint32_t)(open + 1 - src), to = (uint32_t)(close - src);
    CHECK(dgxt_parse_expr(&p, from, to, 1, &root) == DGXT_PARSE_OK && sane_tree(&p, 0, root, from, to));
    CHECK(nodes[root].kind == DGXT_EXPR_BINARY && nodes[root].op == DGXT_OP_AND && dgxt_parse_line(&p, nodes[root].start) == 3);
    const dgxt_expr_t *cmd = &nodes[nodes[root].b];
    CHECK(cmd->kind == DGXT_EXPR_WORD && dgxt_parse_line(&p, cmd->start) == 4 && parts[words[cmd->word].part].kind == DGXT_PART_CMD);

    char        msg[256];
    const char *bad = "expr {1 + } ; # a";
    setup(&p, bad, strlen(bad));
    CHECK(dgxt_parse_expr(&p, 6, 10, 0, &root) == DGXT_PARSE_ERROR && p.err_pos == 10);
    dgxt_parse_error(&p, msg, sizeof msg);
    CHECK(!strcmp(msg, "missing operand at _@_\nin expression \"1 + _@_\""));

    /* a parse adds after the entries in use, and a failure leaves them as they were */
    setup(&p, "$a + [b] - {c}", 14);
    p.nwords = 2;
    p.nparts = 3;
    p.nnodes = 4;
    CHECK(dgxt_parse_expr(&p, 0, p.len, 0, &root) == DGXT_PARSE_OK && sane_tree(&p, 4, root, 0, p.len));
    CHECK(p.nwords == 5 && p.nparts == 6 && p.nnodes == 9 && root == 8 && nodes[4].word == 2);
    CHECK(dgxt_parse_expr(&p, 0, 6, 0, &root) == DGXT_PARSE_ERROR && p.nwords == 5 && p.nparts == 6 && p.nnodes == 9);
    CHECK(root == DGXT_PARSE_NONE);
}

/* the parse of an expression into arrays of exactly the room given, which ASan watches */
static dgxt_parse_status_t parse_in_room(const char *src, uint32_t ncap, uint32_t wcap, uint32_t pcap, uint32_t counts[3])
{
    dgxt_parse_t p;
    uint32_t     root;
    dgxt_parse_init(&p, src, (uint32_t)strlen(src));
    p.nodes                = ncap ? malloc(ncap * sizeof *p.nodes) : NULL;
    p.words                = wcap ? malloc(wcap * sizeof *p.words) : NULL;
    p.parts                = pcap ? malloc(pcap * sizeof *p.parts) : NULL;
    p.nodes_cap            = ncap;
    p.words_cap            = wcap;
    p.parts_cap            = pcap;
    dgxt_parse_status_t st = dgxt_parse_expr(&p, 0, p.len, 0, &root);
    counts[0]              = p.nnodes;
    counts[1]              = p.nwords;
    counts[2]              = p.nparts;
    if (st == DGXT_PARSE_FULL) CHECK(p.err == DGXT_PERR_FULL && p.nnodes == 0 && p.nwords == 0 && p.nparts == 0);
    if (st == DGXT_PARSE_OK) CHECK(sane_tree(&p, 0, root, 0, p.len));
    free(p.nodes);
    free(p.words);
    free(p.parts);
    return st;
}

static void test_room(void)
{
    static const char *const exprs[] = {
        "1",
        "$a(x) + \"b $c\" * [d {e}] - {f}",
        "max(1, sin($x), true ? -2147483648 : {a\\\n b}) ** 2",
    };
    for (size_t i = 0; i < sizeof exprs / sizeof exprs[0]; i++) {
        uint32_t need[3], got[3];
        CHECK(parse_in_room(exprs[i], ROOM, ROOM, ROOM, need) == DGXT_PARSE_OK);
        CHECK(parse_in_room(exprs[i], need[0], need[1], need[2], got) == DGXT_PARSE_OK && !memcmp(got, need, sizeof got));
        for (uint32_t cap = 0; cap < need[0]; cap++)
            CHECK(parse_in_room(exprs[i], cap, need[1], need[2], got) == DGXT_PARSE_FULL);
        for (uint32_t cap = 0; cap < need[1]; cap++)
            CHECK(parse_in_room(exprs[i], need[0], cap, need[2], got) == DGXT_PARSE_FULL);
        for (uint32_t cap = 0; cap < need[2]; cap++)
            CHECK(parse_in_room(exprs[i], need[0], need[1], cap, got) == DGXT_PARSE_FULL);
    }
}

/* the status of a parse at a depth, and whether its error is the depth's */
static int parse_deep(const char *src, uint32_t depth, uint32_t depth_max)
{
    dgxt_parse_t p;
    uint32_t     root;
    setup(&p, src, strlen(src));
    if (depth_max) p.depth_max = depth_max;
    dgxt_parse_status_t st = dgxt_parse_expr(&p, 0, p.len, depth, &root);
    if (st == DGXT_PARSE_OK) {
        CHECK(sane_tree(&p, 0, root, 0, p.len));
        return 0;
    }
    char msg[64];
    dgxt_parse_error(&p, msg, sizeof msg);
    return p.err == DGXT_PERR_DEEP && !strcmp(msg, "nesting too deep") ? 1 : 2;
}

/* before written n times, then middle, then after n times */
static const char *repeat(int n, const char *before, const char *middle, const char *after)
{
    static char s[65536];
    size_t      k = 0;
    for (int i = 0; i < n; i++, k += strlen(before))
        memcpy(s + k, before, strlen(before));
    memcpy(s + k, middle, strlen(middle) + 1);
    k += strlen(middle);
    for (int i = 0; i < n; i++, k += strlen(after))
        memcpy(s + k, after, strlen(after) + 1);
    return s;
}

static void test_depth(void)
{
    const int max = DGXT_PARSE_DEPTH;
    /* parentheses, unary operators, functions, ?: and ** each nest */
    CHECK(parse_deep(repeat(max, "(", "1", ")"), 0, 0) == 0);
    CHECK(parse_deep(repeat(max + 1, "(", "1", ")"), 0, 0) == 1);
    CHECK(parse_deep(repeat(max, "-", "1", ""), 0, 0) == 0);
    CHECK(parse_deep(repeat(max + 1, "-", "1", ""), 0, 0) == 1);
    CHECK(parse_deep(repeat(max, "abs(", "1", ")"), 0, 0) == 0);
    CHECK(parse_deep(repeat(max + 1, "abs(", "1", ")"), 0, 0) == 1);
    CHECK(parse_deep(repeat(max, "1?1:", "1", ""), 0, 0) == 0);
    CHECK(parse_deep(repeat(max + 1, "1?1:", "1", ""), 0, 0) == 1);
    CHECK(parse_deep(repeat(max, "1?", "1", ":1"), 0, 0) == 0);
    CHECK(parse_deep(repeat(max + 1, "1?", "1", ":1"), 0, 0) == 1);
    CHECK(parse_deep(repeat(max + 1, "2**", "2", ""), 0, 0) == 0);
    CHECK(parse_deep(repeat(max + 2, "2**", "2", ""), 0, 0) == 1);
    CHECK(parse_deep(repeat(4 * max, "(", "1", ")"), 0, 0) == 1);
    /* a chain of an operator of left associativity does not nest, however long */
    CHECK(parse_deep(repeat(ROOM / 2 - 1, "1+", "1", ""), 0, 0) == 0);
    CHECK(parse_deep(repeat(ROOM / 2 - 1, "1 < ", "1", ""), 0, 0) == 0);
    /* rising precedence nests one level for each step */
    CHECK(parse_deep("1 || 2 && 3 | 4 ^ 5 & 6 == 7 < 8 << 9 + 10 * 11 ** 12", 0, 11) == 0);
    CHECK(parse_deep("1 || 2 && 3 | 4 ^ 5 & 6 == 7 < 8 << 9 + 10 * 11 ** 12", 0, 9) == 1);
    /* the depth of the expression counts, and [script] and $name(index) in an operand go on from it */
    CHECK(parse_deep("(((1)))", max - 3, 0) == 0);
    CHECK(parse_deep("(((1)))", max - 2, 0) == 1);
    CHECK(parse_deep("1", max + 1, 0) == 1);
    CHECK(parse_deep("((([a])))", 0, 4) == 0);
    CHECK(parse_deep("((([a])))", 0, 3) == 1);
    CHECK(parse_deep("(($a($b(c))))", 0, 4) == 0);
    CHECK(parse_deep("(($a($b(c))))", 0, 3) == 1);
    CHECK(parse_deep("{(((((((((((1)))))))))))}", 0, 1) == 0);
}

/* a small generator of its own, so that a failure repeats */
static uint64_t rng_state = 0x5851f42d4c957f2dull;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 16);
}

/* parses text, len bytes in a block of its own size, so that reading past it is caught */
static void parse_one(const char *text, size_t len)
{
    char *copy = malloc(len ? len : 1);
    memcpy(copy, text, len);
    dgxt_parse_t p;
    uint32_t     root;
    setup(&p, copy, len);
    p.depth_max            = 10;
    dgxt_parse_status_t st = dgxt_parse_expr(&p, 0, p.len, 0, &root);
    if (st == DGXT_PARSE_OK) CHECK(sane_tree(&p, 0, root, 0, p.len));
    else {
        char msg[512];
        CHECK(p.nnodes == 0 && p.nwords == 0 && p.nparts == 0 && p.err_pos <= len && root == DGXT_PARSE_NONE);
        CHECK(dgxt_parse_error(&p, msg, sizeof msg) < sizeof msg);
    }
    free(copy);
}

static const char *const corpus[] = {
    "$a + $b(c) * [d e] - \"f $g\" / {h}",           "max(1, 2.5, -2147483648) ** 2 % 3 << 4 >> 5",
    "$x ? sin($y) : cos(\"$z\") eq {w} ? 1 : 2",     "!($a && $b || ~$c) == $d != 1e5 <= 0x1F >= .5",
    "\"a\" in {a b} && {c} ni [list d] ^ 1 | 2 & 3", "true || no && (yes ? on : off) || abs(-1)",
    "1 +\\\n 2 * (3\n - 4) / ${v} - $::g($i,[j])",   "rand() + srand(1) + atan2(1, 2) + hypot(3, 4) + fmod(5, 6)",
};

static void test_spoiled(void)
{
    for (size_t i = 0; i < sizeof corpus / sizeof corpus[0]; i++) {
        const char *s   = corpus[i];
        size_t      len = strlen(s);
        for (size_t n = 0; n <= len; n++)
            parse_one(s, n);
        char *t = malloc(len);
        for (size_t at = 0; at < len; at++)
            for (int b = 0; b < 256; b++) { /* every value of every byte */
                memcpy(t, s, len);
                t[at] = (char)b;
                parse_one(t, len);
            }
        free(t);
    }
    static const char *const pieces[] = {"1", "2.5", "0x1f", "1e", " ",    "\n", "\\\n", "+",    "-",     "*",    "**",         "/",    "%",  "<<",
                                         "<", "<=",  "==",   "!=", "=",    "eq", "in",   "ni",   "&",     "&&",   "|",          "||",   "^",  "!",
                                         "~", "?",   ":",    "(",  ")",    ",",  "abs(", "max(", "rand(", "foo(", "$a",         "$b(",  "${", "\"",
                                         "{", "}",   "[",    "]",  "true", "x",  "_",    "é",    "Inf",   "nan",  "2147483648", "\xff", "\0"};
    for (int i = 0; i < 40000; i++) {
        char   text[256];
        size_t n = 0;
        for (int k = (int)(rng() % 20); k >= 0; k--) {
            const char *piece = pieces[rng() % (sizeof pieces / sizeof pieces[0])];
            size_t      len   = *piece ? strlen(piece) : 1;
            memcpy(text + n, piece, len);
            n += len;
        }
        parse_one(text, n);
    }
}

int main(void)
{
    test_trees();
    test_errors();
    test_barewords();
    test_dgx();
    test_range();
    test_room();
    test_depth();
    test_spoiled();
    CHECK_DONE();
}

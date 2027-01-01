#pragma once
/*
 * dgx_tcl_priv.h
 *
 *  What the files of the Tcl interpreter share: numbers, text, memory and
 *  values, the parsing of scripts and expressions. Names the linker sees
 *  begin with dgxt_; the calls a program makes are in include/dgx_tcl.h.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ---- Numbers: num.c ---------------------------------------------------- */

/*
 * What a text reads as. An integer is an int32_t; a decimal integer, or one
 * written with 0x, 0b or 0o, that does not fit is DGXT_NUM_OVERFLOW, never a
 * float. A text with a point or an exponent is a float, and so are Inf,
 * Infinity and NaN in any case, NaN with 1 to 13 hex digits in parentheses
 * after it or without; a float too large for float is infinite,
 * one too small is zero. Leading zeros do not make a number octal: 010 is 10.
 */
typedef enum
{
    DGXT_NUM_NONE,     /* not a number */
    DGXT_NUM_INT,      /* an integer, in i */
    DGXT_NUM_FLOAT,    /* a float, in f */
    DGXT_NUM_OVERFLOW, /* an integer outside int32_t */
} dgxt_num_kind_t;

typedef struct
{
    dgxt_num_kind_t kind;
    union
    {
        int32_t i;
        float   f;
    };
} dgxt_num_t;

/* dgxt_num_scan(): a leading + or - is part of the number */
#define DGXT_NUM_SIGN 1u
/*
 * dgxt_num_scan(): an integer is 32 bits without a sign, the operand of <<<
 * and >>>: from -2^31 to 2^32 - 1, kept in i as the same 32 bits
 * (0xFFFFFFFF is -1).
 */
#define DGXT_NUM_U32 2u

/* the longest text of a number dgxt_num_int_text() and dgxt_num_float_text() write, with its NUL */
#define DGXT_NUM_TEXT_MAX 24

/*
 * Reads the number that begins at text[0], as long a one as there is, and
 * returns how many bytes it took: 0 when no number begins there. White
 * space is not skipped. What follows is not looked at, so "12abc" gives 12
 * and 2 bytes; "0x" gives 0 and 1 byte. An expression reads its operands
 * with this, its unary minus being an operator.
 */
size_t dgxt_num_scan(const char *text, size_t len, unsigned flags, dgxt_num_t *num);

/*
 * Reads a whole text as a number, as Tcl reads a value: a sign allowed,
 * white space before and after allowed, anything else makes it
 * DGXT_NUM_NONE. An empty text is DGXT_NUM_NONE too. Returns num->kind.
 */
dgxt_num_kind_t dgxt_num_parse(const char *text, size_t len, dgxt_num_t *num);

/* The text of an integer, NUL-terminated; returns its length. */
size_t dgxt_num_int_text(int32_t value, char out[DGXT_NUM_TEXT_MAX]);

/*
 * The text of a float, NUL-terminated; returns its length. The digits are
 * the fewest that read back as the same float, the nearest to it of those.
 * An integral value keeps ".0"; the form is exponential when the first
 * digit stands below 10^-4 or above 10^16, as Tcl prints a double: 0.0001,
 * 1e-5, 10000000000000000.0, 1e+17. Inf, -Inf, NaN; -0.0 keeps its sign.
 */
size_t dgxt_num_float_text(float value, char out[DGXT_NUM_TEXT_MAX]);

/* Truth of a text, as Tcl reads a boolean. */
typedef enum
{
    DGXT_BOOL_NONE, /* neither a boolean word nor a number */
    DGXT_BOOL_FALSE,
    DGXT_BOOL_TRUE,
    DGXT_BOOL_NAN,      /* a number that is NaN */
    DGXT_BOOL_OVERFLOW, /* an integer outside int32_t */
} dgxt_bool_t;

/*
 * true, false, yes, no, on, off in any case, or a unique beginning of one
 * of them ("t", "of"; "o" is not), with no white space; or a number as
 * dgxt_num_parse() reads it, zero false, anything else true.
 */
dgxt_bool_t dgxt_num_bool(const char *text, size_t len);

/* The result of integer arithmetic; dgxt_num_status_text() gives Tcl's text of each error. */
typedef enum
{
    DGXT_NUM_OK,
    DGXT_NUM_ERR_OVERFLOW, /* integer overflow */
    DGXT_NUM_ERR_DIVZERO,  /* divide by zero */
    DGXT_NUM_ERR_NEGSHIFT, /* negative shift argument */
    DGXT_NUM_ERR_ZEROPOW,  /* exponentiation of zero by negative power */
    DGXT_NUM_ERR_NAN,      /* floating point value is Not a Number */
} dgxt_num_status_t;

const char *dgxt_num_status_text(dgxt_num_status_t status);

/*
 * Integer arithmetic of Tcl in 32 bits: a result outside int32_t is an
 * error, never wrapped. Division rounds down and the remainder takes the
 * sign of the divisor. a ** b with b < 0 is 0 unless a is 1 or -1, and an
 * error for a = 0. Shifts by a negative count are an error; a right shift
 * by 32 or more gives 0 or -1, a left shift of anything but 0 by 32 or more
 * overflows. On an error *r is left as it was.
 */
dgxt_num_status_t dgxt_int_add(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_int_sub(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_int_mul(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_int_div(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_int_muldiv(int32_t a, int32_t b, int32_t c, int32_t *r); /* a * b / c, the product in 64 bits */
dgxt_num_status_t dgxt_int_mod(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_int_pow(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_int_shl(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_int_shr(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_int_neg(int32_t a, int32_t *r);
dgxt_num_status_t dgxt_int_abs(int32_t a, int32_t *r);

/*
 * Reads a whole text as dgxt_num_parse() does, an integer in 64 bits, given
 * in *i: DGXT_NUM_OVERFLOW only for one outside int64_t, and num is set for
 * the other kinds.
 */
dgxt_num_kind_t dgxt_num_parse_64(const char *text, size_t len, int64_t *i, dgxt_num_t *num);

/* The text of an integer of 64 bits, NUL-terminated; returns its length. */
size_t dgxt_num_int64_text(int64_t value, char out[DGXT_NUM_TEXT_MAX]);

/* Reads a whole text as dgxt_num_parse() does, an integer as 32 bits without a sign (DGXT_NUM_U32). */
dgxt_num_kind_t dgxt_num_parse_u32(const char *text, size_t len, dgxt_num_t *num);

/*
 * Whether a text that is no number looks like an octal number with a digit
 * 8 or 9, or none, as 0o8 or 0o: spaces, a sign, 0, o, digits, spaces.
 * Tcl names such an operand "invalid octal number" in the errors of expr.
 */
bool dgxt_num_bad_octal(const char *text, size_t len);

/*
 * <<< and >>>: both operands are 32 bits without a sign, bit 31 being no
 * sign, so a count of -1 is 4294967295. <<< drops the bits shifted out, >>>
 * shifts zeros in; a count of 32 or more gives 0. The result is the 32 bits
 * as an int32_t. Neither fails.
 */
dgxt_num_status_t dgxt_bits_shl(int32_t a, int32_t b, int32_t *r);
dgxt_num_status_t dgxt_bits_shr(int32_t a, int32_t b, int32_t *r);

/* int() of a float: toward zero; outside int32_t, infinities included, it overflows. */
dgxt_num_status_t dgxt_float_to_int(float f, int32_t *r);

/* Two numbers in the order of their values, an integer against a float
 * included, which converting either would not give: -1, 0, 1, or 2 when a
 * NaN leaves them unordered. The executor and the folding keep their own
 * copies inline. */
int dgxt_num_cmp(const dgxt_num_t *a, const dgxt_num_t *b);

/* ---- Text: UTF-8 and backslash sequences, text.c ----------------------- */

/*
 * Strings are UTF-8 and counted in characters. A byte that does not begin a
 * well-formed sequence is one character, the one of its own value, so any
 * bytes can be counted and cut. Surrogates written as three bytes, which a
 * \uD800 sequence makes, are read as characters as well.
 */

/* the most bytes one character takes, and the most a backslash sequence stands for */
#define DGXT_UTF8_MAX 4

/* Writes a character as UTF-8 and returns its bytes, 1 to 4. Above U+10FFFF it writes U+FFFD. */
size_t dgxt_utf8_put(uint32_t cp, char out[DGXT_UTF8_MAX]);

/* Reads the character at text[0], len > 0: sets *cp and returns its bytes, 1 to 4. */
size_t dgxt_utf8_get(const char *text, size_t len, uint32_t *cp);

/*
 * The bytes a character of a set can begin with, so that a search passes the
 * bytes of a text that begin none without reading them as characters: one
 * from 0x80 on may begin any character that is not ASCII, and is to be
 * looked at whole. When the set has only characters of ASCII, no byte of
 * another character is in it, and a search may go on byte by byte.
 */
typedef struct
{
    uint32_t bits[8];
} dgxt_starts_t;

static inline void dgxt_starts_add(dgxt_starts_t *s, unsigned char c)
{
    if (c < 0x80) s->bits[c >> 5] |= 1u << (c & 31);
    else s->bits[4] = s->bits[5] = s->bits[6] = s->bits[7] = UINT32_MAX;
}

static inline bool dgxt_starts_has(const dgxt_starts_t *s, unsigned char c)
{
    return s->bits[c >> 5] >> (c & 31) & 1;
}

/* Characters in a text. */
size_t dgxt_utf8_count(const char *text, size_t len);

/* The byte at which character number index begins; len when the text has no more characters. */
size_t dgxt_utf8_offset(const char *text, size_t len, size_t index);

/*
 * The position of the name a text is, or begins and no other name does; -1
 * when it is none or begins several. The names lie in the order of the
 * alphabet, and place gives for each letter from a to z how many begin with
 * a letter before it, and last how many there are: only the names that
 * begin with the letter of the text are looked at.
 */
int dgxt_name_find(const char *const *names, const uint8_t place[27], const char *text, size_t len);

/*
 * The ends of lines of a script read from a file, made as tclsh makes them
 * when it reads one: CR LF and a CR alone become LF, in place. Returns the
 * new length. A text a script is given while it runs keeps its CRs, as in
 * Tcl.
 */
size_t dgxt_text_eol(char *text, size_t len);

/*
 * The backslash sequence at text[0], which is '\\': writes what it stands
 * for into out and returns that many bytes, setting *used to the bytes of
 * text it took. The rules of Tcl 8.6: \a \b \f \n \r \t \v; up to three
 * octal digits, stopping before the value passes 0377; \x with up to two
 * hex digits, \u up to four, \U up to eight stopping before U+10FFFF is
 * passed; \u of a high surrogate followed by \u of a low one is one
 * character. A backslash, a newline and the spaces and tabs after it are
 * one space. \x, \u, \U without a digit are the letter; any other
 * character is itself; a backslash that ends the text is a backslash.
 */
size_t dgxt_backslash(const char *text, size_t len, char out[DGXT_UTF8_MAX], size_t *used);

/* ---- Memory and values: mem.c, value.c, list.c ------------------------- */

#include "dgx_tcl.h"

/*
 * Memory. All allocations go through dgxt_alloc(), and dgxt_free() gets the
 * size that was allocated; the two keep the counters of dgx_tcl_memory_t
 * and enforce its limit. A function that cannot get memory returns
 * DGXT_ERR_NOMEM and leaves everything unchanged.
 */
typedef dgx_tcl_memory_t dgxt_mem_t;

/* NULL when memory has run out or the limit is reached */
void *dgxt_alloc(dgxt_mem_t *m, size_t size);
void  dgxt_free(dgxt_mem_t *m, void *ptr, size_t size);

/*
 * Small pieces, when built with DGXT_PAGES 1, the default: under ESP-IDF
 * the option DGX_TCL_PAGES sets it, elsewhere the flags of the build may
 * set it to 0, every piece then from the functions of the program. A piece of at most
 * DGXT_PIECE_MAX bytes is cut from a page that holds pieces of one class,
 * 16, 24, ... 64 bytes. The first page of a class is a small one,
 * DGXT_FIRST_SIZE bytes, taken on its own; the others are DGXT_PAGE_SIZE
 * bytes and come two at a time, as one piece of the program. What the
 * program gave counts whole in the counters and against the limit while a
 * page of it holds a piece. An empty one is kept, out of the counters, while
 * others hold pieces, so that a piece taken and freed over and over takes
 * nothing from the program each time. A piece for which nothing can be had
 * within the limit is taken on its own.
 */
#ifndef DGXT_PAGES
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#ifdef CONFIG_DGX_TCL_PAGES
#define DGXT_PAGES 1
#else
#define DGXT_PAGES 0
#endif
#else
#define DGXT_PAGES 1
#endif
#endif
#define DGXT_PIECE_MAX  64u
#define DGXT_CLASSES    7    /* 16, 24, ..., 64 bytes */
#define DGXT_PAGE_ROOM  240u /* bytes of pieces in a page */
#define DGXT_PAGE_SIZE  (2 * sizeof(void *) + 8 + DGXT_PAGE_ROOM)  /* 256 bytes on a chip */
#define DGXT_FIRST_ROOM 176u /* bytes of pieces in the first page of a class */
#define DGXT_FIRST_SIZE (2 * sizeof(void *) + 8 + DGXT_FIRST_ROOM) /* 192 bytes on a chip */

/* what dgxt_pages_check() finds */
typedef struct
{
    size_t pages;                /* pages that hold a piece */
    bool   spare;                /* an empty first page, or two empty pages, are kept besides */
    size_t pieces[DGXT_CLASSES]; /* pieces in use, by class */
    size_t bytes;                /* what the pages count in the counters */
} dgxt_pages_info_t;

/*
 * Checks the pages of the memory: their table is in order of address, every
 * page that holds a piece and has a free slot is in the list of its class
 * and no other page is, the empty pages of pairs are in their list, and the
 * counts agree; describes them. For tests.
 */
bool dgxt_pages_check(const dgxt_mem_t *m, dgxt_pages_info_t *info);

/*
 * Checks the free pieces of a block against its map and its lists, and that
 * no two free pieces are adjacent; gives the free bytes and the size of the
 * largest free piece. For tests.
 */
bool dgxt_block_check(const dgx_tcl_block_t *block, size_t *free_bytes, size_t *largest);

/* The result of the functions on values. */
typedef enum
{
    DGXT_OK,
    DGXT_ERR_NOMEM,            /* out of memory */
    DGXT_ERR_LIST_BRACE,       /* unmatched open brace in list */
    DGXT_ERR_LIST_QUOTE,       /* unmatched open quote in list */
    DGXT_ERR_LIST_AFTER_BRACE, /* list element in braces followed by "..." instead of space */
    DGXT_ERR_LIST_AFTER_QUOTE, /* list element in quotes followed by "..." instead of space */
    DGXT_ERR_DICT_ODD,         /* missing value to go with key: a list of an odd number of elements read as a dictionary */
} dgxt_status_t;

/* the most bytes of the text after an element that a message quotes, cut at a character boundary, as Tcl does */
#define DGXT_ERROR_QUOTE_MAX 20
/* the longest message dgxt_error_text() writes, with its NUL */
#define DGXT_ERROR_TEXT_MAX 80

/* An error, with the text its message quotes. */
typedef struct
{
    dgxt_status_t status;
    uint8_t       quote_len;
    char          quote[DGXT_ERROR_QUOTE_MAX];
} dgxt_error_t;

/* Writes the message of an error as Tcl words it, NUL-terminated; returns its length. Empty for DGXT_OK. */
size_t dgxt_error_text(const dgxt_error_t *err, char out[DGXT_ERROR_TEXT_MAX]);

/*
 * Kinds of values. A value is a cell holding a kind and one word: 8 bytes on
 * a chip, 16 on a computer. From DGXT_WIDEBOX on, the word points to an object
 * in the interpreter's memory that begins with a uint32_t reference count;
 * the other kinds own no memory.
 */
typedef enum
{
    DGXT_NONE,   /* no value: an empty slot, or a text not generated yet */
    DGXT_ALIAS,  /* not a value: a variable that stands for another, below */
    DGXT_FIELD,  /* not a value: the record of a variable that stands for a field of another, below */
    DGXT_CVAR,   /* not a value: a global variable that lives in the memory of the program, obj its record (dgxt_clink_t) */
    DGXT_EMPTY,  /* the empty string, which is also the empty list */
    DGXT_INT,    /* i */
    DGXT_FLOAT,  /* f */
    DGXT_USTR,   /* a module string, ustr */
    DGXT_ULIST,  /* a module list, ulist */
    DGXT_CODE,   /* a block of code: the module in mod, the block in aux16 */
    DGXT_CTEXT,  /* a constant text of the program: ctext, its length in aux8 and aux16 (dgxt_ctext_len()) */
    DGXT_WIDE,   /* an int64_t that fits 56 bits: the low 32 in i, the next 16 in aux16, the top 8 in aux8 (dgxt_wide_get()) */
    DGXT_WIDEBOX, /* any other int64_t, wide */
    DGXT_STR,    /* a string, str */
    DGXT_BYTES,  /* bytes, each a character U+0000 to U+00FF, bytes */
    DGXT_LIST = 16, /* a list, list: the processors of the ESP32 and the S3 compare with 16 in one instruction, and with 15 in two */
    DGXT_DICT,   /* a dictionary, dict */
    DGXT_STRUCT, /* a structure, strct */
    DGXT_REF,    /* a reference to an object of a library or of the program, ref its record (dgxt_object_t) */
} dgxt_kind_t;

/* the kind of a cell of the header of a frame on the stack of a context, which holds no value */
#define DGXT_FRAME DGXT_NONE

#define DGXT_COUNTED_FROM  DGXT_WIDEBOX
/* GCC tells a value that owns no memory by one instruction of the ESP32 and the S3 while there are at most 8 such kinds */
_Static_assert(DGXT_COUNTED_FROM - DGXT_EMPTY == 8, "the kinds from DGXT_EMPTY that own no memory are eight");
#define DGXT_COUNTED(kind) ((kind) >= DGXT_COUNTED_FROM)

/* whether a kind is an int64_t */
#define DGXT_IS_WIDE(kind) ((uint32_t)(kind) - DGXT_WIDE <= DGXT_WIDEBOX - DGXT_WIDE)

/*
 * Links. A variable that global or upvar made stands for another one: its
 * cell holds DGXT_ALIAS, link the cell of the other, which outlives it,
 * aux8 DGXT_LINK_GLOBAL when that is the value of a global variable. A
 * variable that stands for a field, upvar 1 p(x) v, links to a record that
 * holds DGXT_FIELD: link the cell of the variable whose field it is, aux8
 * as for an alias, and the name of the field (dgxt_late_t). The kinds of
 * links, then DGXT_CVAR, come right after DGXT_NONE, so that one
 * comparison, kind <= DGXT_CVAR, tells a cell that holds no value of its
 * own.
 */
#define DGXT_LINK_GLOBAL 1u /* link is the value of a global variable, a dgxt_var_t */
#define DGXT_LINK_OWNED  2u /* a global variable that stands for a field owns its record, freed with the link */

static inline bool dgxt_is_link(uint8_t kind)
{
    return kind == DGXT_ALIAS || kind == DGXT_FIELD;
}

/*
 * A module is read in place at an address divisible by 4. Its numbers are
 * little-endian, as on every target.
 *
 * A module string: this record at an offset divisible by 4, followed by len
 * bytes of text and a NUL. num is 0 when no number is given, and the text is
 * parsed on every read; otherwise it is 1 + the dgxt_num_kind_t that
 * dgxt_num_parse() gives for the text, with the number in i or f. exact is
 * DGXT_INT or DGXT_FLOAT when the text is the one that number is written
 * with, "5" and not "0x5", so that the number may stand for the string; else 0.
 */
typedef struct dgxt_ustr
{
    uint32_t len;
    uint8_t  num;
    uint8_t  exact;
    uint8_t  reserved[2]; /* 0 */
    union
    {
        int32_t i;
        float   f;
    };
} dgxt_ustr_t;

/*
 * A module list: this record at an offset divisible by 4, followed by count
 * int32_t offsets of its elements. Its text and its elements are module
 * strings, at signed offsets from the start of this record, so strings can
 * be shared.
 */
typedef struct dgxt_ulist
{
    uint32_t count;
    int32_t  text;
} dgxt_ulist_t;

/* A module string as a C constant, for a text that is not a number: DGXT_USTR_CONST(name, "text"), then &name.ustr. */
#define DGXT_USTR_CONST(name, literal)     \
    static const struct                    \
    {                                      \
        dgxt_ustr_t ustr;                  \
        char        text[sizeof(literal)]; \
    } name = {{.len = sizeof(literal) - 1}, literal}

/*
 * The cell of a value, defined in dgx_tcl.h, as a program passes values to
 * the interpreter and back: kind; aux8 DGXT_CTEXT bits 0-7 of the length,
 * DGXT_ALIAS and DGXT_FIELD DGXT_LINK_*; aux16 DGXT_CTEXT bits 8-23 of the
 * length, DGXT_CODE the block; both of DGXT_REF the mark of a vector, or 0
 * (vector_word() of vm.c); then the word: i, f, str, bytes, list, dict,
 * strct, ustr, ulist, ctext, mod, link, late, obj (an object of a
 * reference-counted kind), word (DGXT_FRAME: the word of state of a command
 * in C).
 */
typedef dgx_tcl_value_t dgxt_value_t;

/*
 * A constant text of the program, DGXT_CTEXT, is kept where it lies, with no
 * copy and no reference count: the program promises it lives as long as the
 * interpreter and has a NUL after it. Its number is not kept, so it is read
 * again each time it is needed. The length fits 24 bits.
 */
#define DGXT_CTEXT_MAX 0xffffffu

static inline uint32_t dgxt_ctext_len(dgxt_value_t v)
{
    return (uint32_t)v.aux8 | (uint32_t)v.aux16 << 8;
}

/* A constant text of len <= DGXT_CTEXT_MAX bytes with a NUL after them; the empty text gives DGXT_EMPTY. */
static inline dgxt_value_t dgxt_value_ctext(const char *text, uint32_t len)
{
    if (!len) return (dgxt_value_t){.kind = DGXT_EMPTY};
    return (dgxt_value_t){.kind = DGXT_CTEXT, .aux8 = (uint8_t)len, .aux16 = (uint16_t)(len >> 8), .ctext = text};
}

/* An int64_t that does not fit the cell of DGXT_WIDE. One that fits is never kept so: a number has one form. */
typedef struct
{
    uint32_t refs;
    uint32_t low;
    int32_t  high;
} dgxt_wide_t;

/* A string in the interpreter's memory. It is modified in place only while it has a single reference. */
typedef struct dgxt_str
{
    uint32_t refs;
    uint32_t len; /* bytes of text */
    uint32_t cap; /* bytes of text there is room for */
    union
    {
        int32_t i;
        float   f;
    };
    uint8_t num;     /* as in dgxt_ustr_t; 0 until the text is first read as a number */
    char    bytes[]; /* len bytes and a NUL, with room for cap bytes and a NUL */
} dgxt_str_t;

/* A list in the interpreter's memory. It is modified in place only while it has a single reference. */
typedef struct dgxt_list
{
    uint32_t refs;
    uint32_t count;
    uint32_t cap; /* elements there is room for */
    /* a value whose text is the list's text: the value the list was parsed from, or the text generated for it;
     * DGXT_NONE when there is none yet, and again after the list changes */
    dgxt_value_t text;
    dgxt_value_t items[];
} dgxt_list_t;

static inline dgxt_value_t dgxt_value_none(void)
{
    return (dgxt_value_t){.kind = DGXT_NONE};
}

static inline dgxt_value_t dgxt_value_empty(void)
{
    return (dgxt_value_t){.kind = DGXT_EMPTY};
}

static inline dgxt_value_t dgxt_value_int(int32_t i)
{
    return (dgxt_value_t){.kind = DGXT_INT, .i = i};
}

/* the number of an integer: of DGXT_INT, DGXT_WIDE or DGXT_WIDEBOX */
static inline int64_t dgxt_wide_get(dgxt_value_t v)
{
    if (v.kind == DGXT_INT) return v.i;
    if (v.kind != DGXT_WIDE) {
        const dgxt_wide_t *w = v.obj;
        return (int64_t)((uint64_t)(uint32_t)w->high << 32 | w->low);
    }
    const int32_t high = (int32_t)((uint32_t)v.aux8 << 24 | (uint32_t)v.aux16 << 8) >> 8;
    return (int64_t)((uint64_t)(uint32_t)high << 32 | (uint32_t)v.i);
}

static inline dgxt_value_t dgxt_value_float(float f)
{
    return (dgxt_value_t){.kind = DGXT_FLOAT, .f = f};
}

static inline dgxt_value_t dgxt_value_ustr(const dgxt_ustr_t *u)
{
    return (dgxt_value_t){.kind = DGXT_USTR, .ustr = u};
}

static inline dgxt_value_t dgxt_value_ulist(const dgxt_ulist_t *l)
{
    return (dgxt_value_t){.kind = DGXT_ULIST, .ulist = l};
}

static inline const char *dgxt_ustr_bytes(const dgxt_ustr_t *u)
{
    return (const char *)(u + 1);
}

static inline const dgxt_ustr_t *dgxt_ulist_text(const dgxt_ulist_t *l)
{
    return (const dgxt_ustr_t *)(const void *)((const char *)l + l->text);
}

static inline const dgxt_ustr_t *dgxt_ulist_item(const dgxt_ulist_t *l, size_t i)
{
    return (const dgxt_ustr_t *)(const void *)((const char *)l + ((const int32_t *)(l + 1))[i]);
}

/* Element i as a value: the number, when its text is that of a number, as the elements of a list made of a text are. */
static inline __attribute__((always_inline)) dgxt_value_t dgxt_ulist_value(const dgxt_ulist_t *l, size_t i)
{
    const dgxt_ustr_t *s = dgxt_ulist_item(l, i);
    return s->exact ? (dgxt_value_t){.kind = s->exact, .i = s->i} : (dgxt_value_t){.kind = DGXT_USTR, .ustr = s};
}

/* Adds a reference to a value; returns the value. */
static inline __attribute__((always_inline)) dgxt_value_t dgxt_ref(dgxt_value_t v)
{
    if (DGXT_COUNTED(v.kind)) ++*(uint32_t *)v.obj;
    return v;
}

/*
 * Releases a reference to a value. The last one frees the value and
 * everything only it referenced; lists, dictionaries and structures nested
 * to any depth are freed without recursion.
 */
void dgxt_drop(dgxt_mem_t *m, dgxt_value_t v);

/* Stores a value in a slot with a reference of its own, and releases the value the slot held. */
static inline void dgxt_set(dgxt_mem_t *m, dgxt_value_t *slot, dgxt_value_t v)
{
    /* the old value goes last: the function of an object let go with it may read and write the slot */
    dgxt_value_t old = *slot;
    *slot            = dgxt_ref(v);
    dgxt_drop(m, old);
}

/*
 * Functions that store a value in *out hand the caller a new reference.
 * Functions that keep a value they are given add a reference of their own,
 * so the caller's references stay as they were, whether the call succeeds
 * or fails.
 */

/*
 * A value with a copy of the text, which lies in one place as long as the
 * value lives (dgxt_text_stays()): a string, but for the texts that take no
 * memory: the empty one gives DGXT_EMPTY, a character of ASCII a DGXT_CTEXT.
 */
dgxt_status_t dgxt_str_new(dgxt_mem_t *m, const char *text, size_t len, dgxt_value_t *out);

/* A string with a single reference and len > 0 bytes, which the caller fills in before it is read; NULL without memory. */
dgxt_str_t *dgxt_str_alloc(dgxt_mem_t *m, size_t len);

/*
 * Appends text to the value in *v, which becomes a string: in place when it
 * is a string with a single reference and enough room; otherwise a new
 * string, with room to grow, replaces it. The text may point into *v itself.
 */
dgxt_status_t dgxt_str_append(dgxt_mem_t *m, dgxt_value_t *v, const char *text, size_t len);

/*
 * Bytes in the interpreter's memory, DGXT_BYTES: each byte a character
 * U+0000 to U+00FF, as a byte array of Tcl 8.6, so that a value of N bytes
 * takes about N bytes. Its text, UTF-8, is the bytes below 0x80 as they are
 * and two bytes for each one from 0x80 on: bytes with none of those, high
 * 0, are their own text, and the text of any others is made when first
 * asked for and kept, as that of a list. Bytes are modified in place only
 * while they have a single reference, and the text they kept goes then.
 * There are never 0 bytes: none are the empty string.
 */
typedef struct dgxt_bytes
{
    uint32_t     refs;
    uint32_t     len;    /* bytes */
    uint32_t     cap;    /* bytes there is room for */
    uint32_t     high;   /* bytes from 0x80 on, each two bytes of the text */
    dgxt_value_t text;   /* a string, the text, once made; DGXT_NONE until then, and always while high is 0 */
    uint8_t      data[]; /* len bytes and a NUL, with room for cap bytes and a NUL */
} dgxt_bytes_t;

/* Bytes with a single reference and len > 0 bytes, which the caller fills in and then counts with dgxt_bytes_done(); NULL without memory. */
dgxt_bytes_t *dgxt_bytes_alloc(dgxt_mem_t *m, size_t len);

/* Counts the bytes from 0x80 on of bytes filled in, and puts the NUL after them; returns them as a value. */
dgxt_value_t dgxt_bytes_done(dgxt_bytes_t *b);

/* Bytes with a copy of the data; none give DGXT_EMPTY, which takes no memory. */
dgxt_status_t dgxt_bytes_new(dgxt_mem_t *m, const uint8_t *data, size_t len, dgxt_value_t *out);

/*
 * Makes *v, bytes or the empty string, bytes with a single reference and
 * room for add more: as they are when they have that, else new bytes with
 * room to grow, which take the place of *v. On a failure *v is unchanged.
 */
dgxt_status_t dgxt_bytes_room(dgxt_mem_t *m, dgxt_value_t *v, size_t add);

/*
 * Appends data to the bytes in *v, which is bytes or the empty string: in
 * place when they have a single reference and room, else new bytes with
 * room to grow. The data may point into *v itself.
 */
dgxt_status_t dgxt_bytes_append(dgxt_mem_t *m, dgxt_value_t *v, const uint8_t *data, size_t len);

/* Makes the text of bytes and keeps it, unless they have it or are their own. */
dgxt_status_t dgxt_bytes_text(dgxt_mem_t *m, dgxt_bytes_t *b);

/*
 * The bytes a value stands for, each of its characters a byte, as Tcl 8.6
 * reads a value as a byte array: in place, in *t, for bytes and for a text
 * whose characters are all below U+0080, a number among them; else made
 * anew, a value of bytes in *made, which the caller lets go, and in *t.
 * *made is DGXT_NONE when nothing is made. A character above U+00FF makes
 * no bytes: *wide is then its number among the characters, and *cp the
 * character; SIZE_MAX when there is none.
 */
typedef struct
{
    const uint8_t *data;
    size_t         len;
    char           buf[DGXT_NUM_TEXT_MAX]; /* the text of a number */
} dgxt_bin_t;

dgxt_status_t dgxt_bytes_of(dgxt_mem_t *m, dgxt_value_t v, dgxt_bin_t *t, dgxt_value_t *made, size_t *wide, uint32_t *cp);

/* The text of a value: NUL-terminated, valid while the value is unchanged and the dgxt_text_t is in scope. */
typedef struct
{
    const char *bytes;
    size_t      len;
    char        buf[DGXT_NUM_TEXT_MAX]; /* the text of a number */
} dgxt_text_t;

/*
 * Whether the text of a value lies in a place of its own, which stays while the value does: not a number, nor a list, a
 * dictionary or a structure. That of bytes stays once made, which dgxt_text_of() does.
 */
static inline bool dgxt_text_stays(dgxt_value_t v)
{
    const uint32_t stays = 1u << DGXT_STR | 1u << DGXT_USTR | 1u << DGXT_CTEXT | 1u << DGXT_EMPTY | 1u << DGXT_ULIST | 1u << DGXT_BYTES;
    return stays >> v.kind & 1;
}

/* The text of a value, when it is available without memory: false for a list whose text is not generated yet. */
bool dgxt_text_peek(dgxt_value_t v, dgxt_text_t *t);

/* The text of a value. The text of a list is generated once and kept until the list changes. */
dgxt_status_t dgxt_text_of(dgxt_mem_t *m, dgxt_value_t v, dgxt_text_t *t);

/*
 * The number a value reads as, as dgxt_num_parse() reads its text; returns
 * num->kind. It takes no memory and never parses the same text twice: a
 * string caches its number, and a module string has it from the compiler.
 */
dgxt_num_kind_t dgxt_num_of(dgxt_value_t v, dgxt_num_t *num);

/* The truth of a value, as dgxt_num_bool() reads its text; it takes no memory. */
dgxt_bool_t dgxt_bool_of(dgxt_value_t v);

/* The message of an error as a value: a new string, or a constant module string when there is no memory for one. */
dgxt_value_t dgxt_error_value(dgxt_mem_t *m, const dgxt_error_t *err);

/*
 * References. A value DGXT_REF points to the record of its object, which
 * counts the values that refer to it and, while it has a name, the name.
 * The text of one with a name is the name; that of one without, made when
 * first needed and kept, is &, the name of its type, .0x and the address of
 * the record in hex. The interpreter keeps the records whose objects live
 * in two arrays, those without a name in the order of their addresses, so
 * that the address of a text is taken only when it is that of a record of
 * its own, and those with a name in the order of their names.
 */
typedef struct dgxt_object dgxt_object_t;

/*
 * The elements of the objects of a type, dgx_tcl_type_t::elements: what
 * $v(3), $v($x,$y), set v(3) 5 and incr v(3) read and write when v holds a
 * reference to one. Every such object is a dgx_tcl_vector_t: the executor
 * reads and writes a number of one by itself, and leaves the rest, colors,
 * conversions and what does not fit, to at. The vectors (vector/vector.c)
 * are linked only into a program that has their type.
 */
typedef enum
{
    DGXT_ELEM_FIND,  /* whether there is such an element: DGX_TCL_OK or DGXT_ELEM_OUTSIDE */
    DGXT_ELEM_READ,  /* its value in *v */
    DGXT_ELEM_WRITE, /* *v written to it, and in *v the value it has then */
} dgxt_elem_op_t;

#define DGXT_ELEM_OUTSIDE (-102) /* no such element; why tells of it */
#define DGXT_ELEM_REFUSED (-103) /* the object takes no such index, or no writes; why tells of it */
#define DGXT_ELEM_WHY     72     /* the bytes a reason takes at most, with its NUL */

typedef struct dgxt_elements
{
    /*
     * op of the element at[0] of object, or of the one of column at[0] and row at[1] for n of 2: DGX_TCL_OK; an error of
     * the value, the message in *out; or one of the two above with the reason, which ends a message about the variable,
     * in why when that is not NULL
     */
    int32_t (*at)(struct dgxt_ctx *x, void *object, dgxt_elem_op_t op, const int32_t *at, uint32_t n, dgxt_value_t *v, char *why, dgxt_value_t *out);
} dgxt_elements_t;

/* The steps of vector for and vector reduce kept from call to call (vector/vector_kept.c), dgx_tcl_t::kept. */
typedef struct dgxt_kept_all_t
{
    /* told of a vector the interpreter lets go of; with NULL frees all of them, and this */
    void (*drop)(dgx_tcl_t *tcl, const void *vector);
    struct dgxt_kept_t *first;
    uint32_t            size, calls; /* the bytes they take, and the calls of both commands so far */
} dgxt_kept_all_t;

#define DGXT_OBJECT_NAMED 1u /* its text is its name, and the names of the interpreter hold it */
#define DGXT_OBJECT_OWNED 2u /* the interpreter lets the object go by its type; the program owns one it lent */
#define DGXT_OBJECT_DEAD  4u /* destroyed, or of an interpreter that ended: in no array, and ptr NULL */
/*
 * The path of a call that makes an instance, which the word of the kind
 * new of the call holds: dead, its made the number of the call, among the
 * pending of the interpreter until dgx_tcl_return_instance() makes it an
 * instance, or its value goes.
 */
#define DGXT_OBJECT_PENDING 8u

/*
 * An object of a class of a module (code.h, DGXT_CLASS_OBJECTS): a
 * reference with a name whose record is followed by a dgxt_oo_t, the class
 * and the variables of the object, which live as long as the record does,
 * so that a method that destroyed its object reads them still, as in TclOO;
 * the record holds the module of the class while the object lives. Its type
 * is dgxt_oo_type, which lets nothing go, and ptr the dgxt_oo_t while it
 * lives.
 */
#define DGXT_OBJECT_OO    16u
#define DGXT_OBJECT_DYING 32u /* its destructor runs: destroy takes its name away, and it goes when the destructor ends */
/*
 * The record a word of the kind new makes for a constructor in C called for
 * an object of a class of a module below its class, by next or at once:
 * pending as that of a path, its text a reference to the object, which
 * dgx_tcl_return_instance() gives the object in C, ptr, its type and its
 * class staying those of the class in C from the object's making on.
 */
#define DGXT_OBJECT_ATTACH 64u
/*
 * Of an object of a class below a class in C: new or create of a class
 * whose family has no constructor of the scripts calls the constructor in C
 * at once, now. Of a record of ATTACH: that call paused, and the object goes
 * when the record does, if the constructor in C made no object in C: the
 * type of the record then lets the record go, its release function called
 * with the record, as a record of a value has no link to what kills one.
 */
#define DGXT_OBJECT_DIRECT 128u

typedef struct
{
    struct dgxt_module *mod;
    uint16_t            cls;   /* the number of its class in mod */
    uint16_t            nvars; /* of the class */
    dgxt_value_t        vars[];
} dgxt_oo_t;

static inline dgxt_oo_t *dgxt_oo_of(dgxt_object_t *o)
{
    return (dgxt_oo_t *)(void *)(o + 1);
}

/*
 * The number a reference made now takes, dgx_tcl_t::made, which goes up:
 * the task of the interpreter alone writes it, and dgx_tcl_method_post()
 * reads it from any task, so it is written whole.
 */
static inline uint32_t dgxt_made_next(dgx_tcl_t *tcl)
{
    uint32_t n = tcl->made;
    __atomic_store_n(&tcl->made, n + 1u, __ATOMIC_RELAXED);
    return n;
}

extern const dgx_tcl_type_t dgxt_oo_type;

/* the longest name new gives an object, its NUL included: the name of a longer class is cut */
#define DGXT_OBJECT_NAME_MAX 128

/* Makes the text of a reference without a name, unless it has one; v is a DGXT_REF. */
dgxt_status_t dgxt_object_text(dgxt_mem_t *m, dgxt_value_t v);

/* The place of an address among the records without a name, by halving: where it is, or where it would go. */
uint32_t dgxt_object_place(const dgx_tcl_t *tcl, uintptr_t a);

/*
 * Takes the entry at of an array of records of the interpreter, of *count
 * entries and room for *cap, out of it: an array left a quarter full gives back half
 * of it, and an empty one all of it.
 */
void dgxt_objects_remove(dgx_tcl_t *tcl, dgxt_object_t ***array, uint32_t *count, uint32_t *cap, uint32_t at);

/* Takes the record of a live reference without a name out of the array of its interpreter, when its last value goes or it is destroyed. */
void dgxt_object_unlist(dgx_tcl_t *tcl, dgxt_object_t *o);

/*
 * Lets go of a live object: it is dead, its pointer NULL, and when the
 * interpreter owns it the function of its type runs, inside its
 * interpreter, which meanwhile refuses what a watch may not do. The record
 * stays where it is, in its array too.
 */
void dgxt_object_let_go(dgxt_object_t *o);

/* The kinds that are lists already: DGXT_EMPTY, DGXT_LIST and DGXT_ULIST. */
static inline bool dgxt_is_list(dgxt_value_t v)
{
    return v.kind == DGXT_EMPTY || v.kind == DGXT_LIST || v.kind == DGXT_ULIST;
}

/* A list of the values, as the list command makes it; no values give DGXT_EMPTY. */
dgxt_status_t dgxt_list_new(dgxt_mem_t *m, const dgxt_value_t *items, size_t count, dgxt_value_t *out);

/*
 * Converts the value in *v to a list, parsing its text by the rules of Tcl
 * unless it is a list already. The parsed value is kept as the text of the
 * list, so the text stays exactly as it was (" a  b " remains " a  b ") and
 * is never parsed again. An element whose text is the canonical text of an
 * integer or a float is stored as that number. On an error *v is unchanged,
 * and err, unless NULL, describes the error.
 */
dgxt_status_t dgxt_list_get(dgxt_mem_t *m, dgxt_value_t *v, dgxt_error_t *err);

/* The number of elements of a list, and element i < count, borrowed: no reference is added. */
size_t       dgxt_list_count(dgxt_value_t v);
dgxt_value_t dgxt_list_item(dgxt_value_t v, size_t i);

/*
 * Makes *v a DGXT_LIST with a single reference and room for `room` more
 * elements, for the caller to modify in place. A shared list, or a module
 * list, is copied. The text the list kept is released, since the list is
 * about to change.
 */
dgxt_status_t dgxt_list_unique(dgxt_mem_t *m, dgxt_value_t *v, size_t room, dgxt_error_t *err);

/*
 * Finds the element of the text of a list at or after text[*at]: *found,
 * and then where its text begins and how long it is, inside its braces or
 * quotes, and whether that is its value as written, with no backslash
 * sequence to substitute; *at past it. The errors of a text that is no list.
 */
dgxt_status_t dgxt_list_element(const char *text, size_t len, size_t *at, size_t *start, size_t *elen, bool *literal, bool *found, dgxt_error_t *err);

/* The number, DGXT_INT or DGXT_FLOAT, whose text is exactly this one, "5" and not "0x5"; false when there is none. */
bool dgxt_exact_number(const char *text, size_t len, dgxt_value_t *out);

/* Appends an element to the list in *v, as lappend does. */
dgxt_status_t dgxt_list_append(dgxt_mem_t *m, dgxt_value_t *v, dgxt_value_t item, dgxt_error_t *err);

/*
 * Generates the text of a list, a dictionary or a structure, unless it has
 * one, and keeps it; v is a DGXT_LIST, a DGXT_DICT or a DGXT_STRUCT, or a
 * DGXT_REF, whose text is made as dgxt_object_text() makes it, or
 * DGXT_BYTES, as dgxt_bytes_text() makes it. They may be nested to any
 * depth in one another: without recursion.
 */
dgxt_status_t dgxt_container_text(dgxt_mem_t *m, dgxt_value_t v);
dgxt_status_t dgxt_list_text(dgxt_mem_t *m, dgxt_list_t *list);

/*
 * Frees a list, a dictionary or a structure (v is a DGXT_LIST, a DGXT_DICT
 * or a DGXT_STRUCT) with no references left, and everything only it
 * referenced, however deep they are nested in one another, without
 * recursion.
 */
void dgxt_container_free(dgxt_mem_t *m, dgxt_value_t v);
void dgxt_list_free(dgxt_mem_t *m, dgxt_list_t *list);

/* How an element is written in the text of a list; Tcl 8.6 makes the same choice. */
typedef enum
{
    DGXT_QUOTE_NONE,   /* as it is */
    DGXT_QUOTE_BRACE,  /* in braces */
    DGXT_QUOTE_MASK,   /* a backslash before each ] and ", the braces left as they are */
    DGXT_QUOTE_ESCAPE, /* a backslash before every character that is special in a list */
} dgxt_quote_t;

/* How an element is to be written. first: the element starts the list, where a leading # must be quoted. */
dgxt_quote_t dgxt_quote_scan(const char *text, size_t len, bool first);

/* Writes an element as quote says, into out unless it is NULL; returns its length. */
size_t dgxt_quote_write(const char *text, size_t len, dgxt_quote_t quote, bool first, char *out);

/* ---- Parsing of scripts and expressions: parse.c, expr.c --------------- */

/*
 * The parser reads Tcl text into commands, words and the parts of words,
 * and an expression into a tree, by the rules of Tcl 8.6. It copies
 * nothing: every place is an offset into the source and a length, so a
 * [script] or a braced body is parsed later by the same calls over its own
 * range of the same source, and keeps its line numbers. It skips comments
 * and knows no command: what the words mean is the compiler's.
 *
 * The parser takes no memory. The caller gives arrays of words, parts and
 * expression nodes with their capacities; a parse adds after the entries in
 * use. When an array is full the parse fails with DGXT_PARSE_FULL and
 * writes nothing past it; any failure leaves the counts in use as they
 * were.
 *
 * Nesting is limited by depth_max: a [script] in a word, an index of
 * $name(index) holding another, and in an expression parentheses, unary
 * operators, function arguments, the branches of ?: and an operand of an
 * operator that binds tighter than the one before it. Each level costs the
 * parser 100 to 300 bytes of C stack on an ESP32, built with -Os. A caller
 * that parses a body or a [script] found inside other text passes that
 * text's depth plus one, so that the limit holds over the whole nesting.
 */

#define DGXT_PARSE_DEPTH 32         /* depth_max unless the caller sets another */
#define DGXT_PARSE_NONE  UINT32_MAX /* no node, no part */
#define DGXT_PARSE_SUBST SIZE_MAX   /* dgxt_parse_text(): the parts substitute a variable or a command */

typedef enum
{
    DGXT_PARSE_OK,
    DGXT_PARSE_ERROR, /* an error of the text, or nesting deeper than depth_max: err says which */
    DGXT_PARSE_FULL,  /* an array of the caller is full; err is DGXT_PERR_FULL */
} dgxt_parse_status_t;

/* An error and its text, as Tcl 8.6 words it where Tcl has the same error. */
typedef enum
{
    DGXT_PERR_NONE,
    DGXT_PERR_FULL,          /* out of memory */
    DGXT_PERR_DEEP,          /* nesting too deep */
    DGXT_PERR_BRACE,         /* missing close-brace */
    DGXT_PERR_BRACE_COMMENT, /* missing close-brace: possible unbalanced brace in comment */
    DGXT_PERR_BRACKET,       /* missing close-bracket */
    DGXT_PERR_QUOTE,         /* missing " */
    DGXT_PERR_EXTRA_BRACE,   /* extra characters after close-brace */
    DGXT_PERR_EXTRA_QUOTE,   /* extra characters after close-quote */
    DGXT_PERR_PAREN,         /* missing ) */
    DGXT_PERR_VARBRACE,      /* missing close-brace for variable name */
    DGXT_PERR_EMPTY,         /* empty expression */
    DGXT_PERR_EMPTY_SUB,     /* empty subexpression at _@_ */
    DGXT_PERR_OPERAND,       /* missing operand at _@_ */
    DGXT_PERR_OPERATOR,      /* missing operator at _@_ */
    DGXT_PERR_COLON,         /* missing operator ":" at _@_ */
    DGXT_PERR_STRAY_COLON,   /* unexpected operator ":" without preceding "?" */
    DGXT_PERR_ELSE,          /* operator "??" follows only an element of a vector, $name(index) */
    DGXT_PERR_COMMA,         /* unexpected "," outside function argument list */
    DGXT_PERR_OPEN_PAREN,    /* unbalanced open paren */
    DGXT_PERR_CLOSE_PAREN,   /* unbalanced close paren */
    DGXT_PERR_ARG,           /* missing function argument at _@_ */
    DGXT_PERR_CHAR,          /* invalid character "@" */
    DGXT_PERR_INCOMPLETE,    /* incomplete operator "=" */
    DGXT_PERR_BAREWORD,      /* invalid bareword "word" */
    DGXT_PERR_OVERFLOW,      /* integer overflow: an integer literal outside int32_t */
    DGXT_PERR_FN_UNKNOWN,    /* invalid command name "tcl::mathfunc::name" */
    DGXT_PERR_FN_FEW,        /* not enough arguments for math function "sin"; "to" for min and max */
    DGXT_PERR_FN_MANY,       /* too many arguments for math function "sin" */
    DGXT_PERR_BAD_BINARY,    /* invalid bareword "0b2", one that begins as a number of 0b and is none: (invalid binary number?) */
    DGXT_PERR_BAD_OCTAL,     /* invalid bareword "0o8", the same of 0o: (invalid octal number?) */
} dgxt_perr_t;

/*
 * A part of a word. A word is a run of parts whose values joined give its
 * value: text, backslash sequences and substitutions, in the order written.
 * The name of $name is ASCII letters, digits and _, with runs of two or
 * more colons, ::name and a::b included, which the parser leaves to the
 * compiler; one colon ends the name. A $ that begins no name, and is not
 * followed by ( or {, is text.
 */
typedef enum
{
    DGXT_PART_TEXT, /* text as it is */
    DGXT_PART_BS,   /* a backslash sequence, which dgxt_backslash() reads; in braces only backslash-newline is one */
    DGXT_PART_VAR,  /* $name or ${name}: start, len are the name; in ${name} any text but }, parentheses as well */
    DGXT_PART_ELEM, /* $name(index): start, len are the name; the count parts after it are the index */
    DGXT_PART_CMD,  /* [script]: start, len are the script between the brackets */
    DGXT_PART_EXPR, /* $(expression), a difference from Tcl: start, len are the expression between the parentheses */
} dgxt_part_kind_t;

typedef struct
{
    uint32_t start; /* offset in the source */
    uint32_t len;
    uint32_t count; /* DGXT_PART_ELEM: the parts of its index, those of indexes in it included; else 0 */
    uint8_t  kind;  /* dgxt_part_kind_t */
} dgxt_part_t;

typedef enum
{
    DGXT_WORD_BARE,  /* neither braced nor quoted */
    DGXT_WORD_BRACE, /* {...}: no substitution; the parts are TEXT and the BS of backslash-newlines */
    DGXT_WORD_QUOTE, /* "..." */
} dgxt_word_kind_t;

typedef struct
{
    uint32_t start;  /* the word as written, its braces or quotes included and a {*} before it not */
    uint32_t len;    /* a braced body is start + 1 to start + len - 1 */
    uint32_t part;   /* its first part in parts */
    uint32_t nparts; /* its parts, those of indexes included; a word may have none: {} and "" */
    uint8_t  kind;   /* dgxt_word_kind_t */
    uint8_t  expand; /* written after {*} */
} dgxt_word_t;

typedef struct
{
    uint32_t start;  /* its first word */
    uint32_t end;    /* the end of its last word */
    uint32_t next;   /* where the next command may begin: after the ; or newline that ended this one */
    uint32_t word;   /* its first word in words */
    uint32_t nwords; /* 0: no command before the end of the range */
} dgxt_cmd_t;

/*
 * An expression is a tree of nodes. The nodes of one expression lie
 * together in the array in post-order: the operands of a node come before
 * it, left to right, and the root is the last, so walking them in order
 * evaluates them on a stack. depth_max bounds the nesting the text writes,
 * which is the depth of the right-hand side of the tree; a chain of an
 * operator of left associativity, a + b + c + ..., makes a tree as deep as
 * the chain is long. A compiler that must not recurse that deep walks the
 * nodes in order, using parent to see where && || ?: need their jumps.
 */
typedef enum
{
    DGXT_EXPR_INT,    /* an integer literal: i */
    DGXT_EXPR_FLOAT,  /* a float literal, Inf and NaN among them: f */
    DGXT_EXPR_WORD,   /* "...", {...}, $name, $name(index), [script], or a boolean word such as true: words[word] */
    DGXT_EXPR_UNARY,  /* op a */
    DGXT_EXPR_BINARY, /* a op b */
    DGXT_EXPR_COND,   /* a ? b : c */
    DGXT_EXPR_CALL,   /* the math function op of nargs arguments: the first is a, each one's next the one after it */
    DGXT_EXPR_ELSE,   /* a ?? b, not in Tcl: a, a word $name(index), or b when that is past the edge of a vector; binds tightest */
} dgxt_expr_kind_t;

/* Operators; the comment gives precedence, 1 binding loosest. */
typedef enum
{
    DGXT_OP_NEG,    /* -  unary, 13 */
    DGXT_OP_PLUS,   /* +  unary, 13 */
    DGXT_OP_NOT,    /* !  unary, 13 */
    DGXT_OP_BITNOT, /* ~  unary, 13 */
    DGXT_OP_POW,    /* ** 12, of right associativity */
    DGXT_OP_MUL,    /* *  11 */
    DGXT_OP_DIV,    /* /  11 */
    DGXT_OP_MOD,    /* %  11 */
    DGXT_OP_ADD,    /* +  10 */
    DGXT_OP_SUB,    /* -  10 */
    DGXT_OP_SHL,    /* << 9 */
    DGXT_OP_SHR,    /* >> 9 */
    DGXT_OP_SHLU,   /* <<< 9: the bits of 32 without a sign, shifted; not in Tcl */
    DGXT_OP_SHRU,   /* >>> 9 */
    DGXT_OP_LT,     /* <  8 */
    DGXT_OP_GT,     /* >  8 */
    DGXT_OP_LE,     /* <= 8 */
    DGXT_OP_GE,     /* >= 8 */
    DGXT_OP_EQ,     /* == 7 */
    DGXT_OP_NE,     /* != 7 */
    DGXT_OP_STR_EQ, /* eq 7 */
    DGXT_OP_STR_NE, /* ne 7 */
    DGXT_OP_STR_LT, /* lt 8: strings in order, as in Tcl 9 */
    DGXT_OP_STR_GT, /* gt 8 */
    DGXT_OP_STR_LE, /* le 8 */
    DGXT_OP_STR_GE, /* ge 8 */
    DGXT_OP_IN,     /* in 7 */
    DGXT_OP_NI,     /* ni 7 */
    DGXT_OP_BITAND, /* &  6 */
    DGXT_OP_BITXOR, /* ^  5 */
    DGXT_OP_BITOR,  /* |  4 */
    DGXT_OP_AND,    /* && 3 */
    DGXT_OP_OR,     /* || 2 */
                    /* ?: 1, of right associativity: DGXT_EXPR_COND */
} dgxt_expr_op_t;

/*
 * A node of an integer literal above 2^31 - 1 that fits 32 bits without a
 * sign has this in op, and the 32 bits in i: an operand of <<< or >>>.
 */
#define DGXT_EXPR_U32 1
/* That of any other literal which fits 64 bits: the argument of int64_t(), which reads its text. One of 32 bits without a sign may be too. */
#define DGXT_EXPR_I64 2

/* The math functions; a node of a call keeps the number in op. */
typedef enum
{
    DGXT_FN_ABS,
    DGXT_FN_INT,
    DGXT_FN_DOUBLE,
    DGXT_FN_ROUND,
    DGXT_FN_FLOOR,
    DGXT_FN_CEIL,
    DGXT_FN_SQRT,
    DGXT_FN_SIN,
    DGXT_FN_COS,
    DGXT_FN_TAN,
    DGXT_FN_ASIN,
    DGXT_FN_ACOS,
    DGXT_FN_ATAN,
    DGXT_FN_ATAN2,
    DGXT_FN_POW,
    DGXT_FN_EXP,
    DGXT_FN_LOG,
    DGXT_FN_LOG10,
    DGXT_FN_FMOD,
    DGXT_FN_HYPOT,
    DGXT_FN_MIN,
    DGXT_FN_MAX,
    DGXT_FN_BOOL,
    DGXT_FN_RAND,
    DGXT_FN_SRAND,
    DGXT_FN_BITS,
    DGXT_FN_SMOOTHSTEP,
    DGXT_FN_MULDIV,
    DGXT_FN_INT64, /* compiled as the command int64_t: no CALL_FN has it */
    DGXT_FN_COUNT
} dgxt_fn_t;

#define DGXT_FN_ANY 255 /* the most arguments of a function that takes any number */

typedef struct
{
    const char *name;
    uint8_t     min; /* the fewest arguments */
    uint8_t     max; /* the most, or DGXT_FN_ANY */
} dgxt_fn_info_t;

/* The math functions by number, in expr.c. */
extern const dgxt_fn_info_t dgxt_fns[DGXT_FN_COUNT];

/*
 * A node of an expression. start and len place it in the source: a literal
 * or operand as written, the - of -2147483648 included; an operator; the ?
 * of ?:; the name of a function. A boolean word, true or no, is an operand
 * of a bare word of one TEXT part, its value the word as written. A
 * [script] operand is parsed by dgxt_parse_command() over its own range.
 */
typedef struct
{
    uint32_t start;
    uint32_t len;
    uint32_t a; /* the operands, node numbers, or DGXT_PARSE_NONE */
    uint32_t b;
    uint32_t c;
    uint32_t next;   /* an argument of a call: the next one, or DGXT_PARSE_NONE */
    uint32_t parent; /* the node it is an operand of, or DGXT_PARSE_NONE for the root */
    union
    {
        int32_t  i;    /* DGXT_EXPR_INT */
        float    f;    /* DGXT_EXPR_FLOAT */
        uint32_t word; /* DGXT_EXPR_WORD */
    };
    uint8_t  kind;  /* dgxt_expr_kind_t */
    uint8_t  op;    /* UNARY, BINARY: dgxt_expr_op_t; CALL: dgxt_fn_t; INT: DGXT_EXPR_U32, DGXT_EXPR_I64 or 0 */
    uint16_t nargs; /* CALL; more than 65535 arguments are too many for any function */
} dgxt_expr_t;

typedef struct
{
    /* the source: every offset counts from src */
    const char *src;
    uint32_t    len;

    /* room the caller gives: arrays and their capacities; nodes only for expressions */
    dgxt_word_t *words;
    dgxt_part_t *parts;
    dgxt_expr_t *nodes;
    uint32_t     words_cap;
    uint32_t     parts_cap;
    uint32_t     nodes_cap;

    /* the entries in use: a parse adds after them; the caller may lower them to give room back */
    uint32_t nwords;
    uint32_t nparts;
    uint32_t nnodes;

    uint32_t depth_max; /* the deepest nesting allowed */

    /* the error of the last parse that failed; dgxt_parse_error() gives its text */
    dgxt_perr_t err;
    uint32_t    err_pos; /* where: an opening brace, bracket, quote or parenthesis left open, or what is wrong */

    /* the rest is the parser's own */
    uint32_t    err_len, ctx_pos, ctx_len, expr_from, expr_to, quiet;
    uint8_t     err_fn;
    bool        ctx, ctx_mark;
    dgxt_perr_t pend;
    uint32_t    pend_pos, pend_len, pend_node;
    uint8_t     pend_fn;
} dgxt_parse_t;

/* Sets up a parser of src with no room: the caller then sets words, parts, nodes and their capacities. */
void dgxt_parse_init(dgxt_parse_t *p, const char *src, uint32_t len);

/*
 * Parses the first command in src[pos, end), which lies at nesting depth
 * depth: skips white space, empty commands and comments, then reads words
 * up to the ; or newline that ends the command. Its words, and their parts,
 * are added to words and parts. cmd->nwords is 0 when no command begins
 * before end; then cmd->next is end. The next command is parsed from
 * cmd->next. A word in braces or quotes must be followed by white space,
 * the end of the command or the end of the range.
 */
dgxt_parse_status_t dgxt_parse_command(dgxt_parse_t *p, uint32_t pos, uint32_t end, uint32_t depth, dgxt_cmd_t *cmd);

/*
 * Whether src[0, len) is whole, as info complete of Tcl says: false when a
 * brace, a bracket, a quote, the parenthesis of an index or the brace of
 * ${name} is still open at its end, or it ends in a backslash-newline. A
 * text with another error is whole: the error is told when it is compiled,
 * one nested deeper than depth_max brackets too.
 */
bool dgxt_parse_complete(const char *src, uint32_t len, uint32_t depth_max);

/*
 * Parses src[pos, end) as an expression lying at nesting depth depth; the
 * range is usually the inside of a braced word, read as written, so a
 * backslash-newline in it is white space as it is once Tcl has substituted
 * the word. Nodes are added to nodes, and the words of operands to words
 * and parts; *root is the root node, the last one added.
 * Besides errors of the text, an integer literal outside int32_t is
 * DGXT_PERR_OVERFLOW, except 2147483648 right after a unary minus, which is
 * read with it as -2147483648, and a literal up to 2^32 - 1 that is an
 * operand of <<< or >>>; a function not in dgxt_fns, or given too
 * few or too many arguments, is an error too. These are reported only when
 * the text has no other error, as Tcl reports them only when it runs.
 */
dgxt_parse_status_t dgxt_parse_expr(dgxt_parse_t *p, uint32_t pos, uint32_t end, uint32_t depth, uint32_t *root);

/* the number of a constant of the name, which an expression folded reads: false when there is none with a number */
typedef bool (*dgxt_fold_name_t)(void *arg, const char *name, size_t len, dgxt_num_t *num);

/*
 * Folds the expression parsed into p, its nodes from first to its root,
 * into *out: numbers, the constants names gives, the operators on numbers
 * and ?:, each as the executor computes it (fold.c). false with the error
 * in text, cap bytes, when it does not fold or an operation fails; with
 * text empty when there is no memory.
 */
bool dgxt_fold(dgxt_mem_t *m, const dgxt_parse_t *p, uint32_t first, uint32_t root, dgxt_fold_name_t names, void *arg, dgxt_num_t *out,
               char *text, size_t cap);

/*
 * The value of count parts from parts[part] that substitute nothing, TEXT
 * and BS only: writes up to cap bytes of it to out and returns its whole
 * length, or DGXT_PARSE_SUBST when one of them is VAR, ELEM or CMD.
 */
size_t dgxt_parse_text(const dgxt_parse_t *p, uint32_t part, uint32_t count, char *out, size_t cap);

/* The line of an offset, counted from 1 by newlines; and the newlines in src[from, to), to count lines from a known place. */
uint32_t dgxt_parse_line(const dgxt_parse_t *p, uint32_t offset);
uint32_t dgxt_parse_newlines(const dgxt_parse_t *p, uint32_t from, uint32_t to);

/*
 * The text of the last error, as Tcl gives it: its first line, and for an
 * error of the text of an expression a second one quoting the expression
 * around the place, with _@_ where something is missing. Writes it to out,
 * cut to size - 1 bytes and ended with a NUL when size > 0, and returns its
 * whole length.
 */
size_t dgxt_parse_error(const dgxt_parse_t *p, char *out, size_t size);

/* For expr.c: parse.c's pieces that the parsing of an expression uses. */
bool dgxt_parse_fail(dgxt_parse_t *p, dgxt_perr_t err, uint32_t pos, uint32_t len);
bool dgxt_parse_var_begins(const dgxt_parse_t *p, uint32_t pos, uint32_t end);
bool dgxt_parse_operand(dgxt_parse_t *p, uint32_t *pos, uint32_t end, uint32_t depth, uint32_t *word);
bool dgxt_parse_literal(dgxt_parse_t *p, uint32_t start, uint32_t len, uint32_t *word);

/* ---- Compiling and modules: compile.c, compile_*.c, unit*.c ------------ */

#include "code.h"

/*
 * A function scripts seldom run, or one whose time is lost in what it does
 * besides: GCC builds it for size at -O2 too and lays it apart from the
 * others.
 */
#define DGXT_RARE __attribute__((cold))

/*
 * DGXT_HOT marks the code every step of a script runs: the loop of the
 * executor, the calls of commands and procedures, the pause and the going
 * on of a light context, values let go, small pieces of memory. With the
 * hot code of drawing (DGX_HOT, src/dgx_hot_priv.h) the linker fragment of
 * the component lays it in one piece of flash, so that its lines spread
 * evenly over the sets of the instruction cache instead of meeting where
 * the linker happens to put them: left there, the code of a step lies in
 * 20 to 34 functions over 20 KB and more. Timed on an ESP32-P4, the steps
 * of actors are 4% faster with it. Not on the ESP32: the piece of drawing
 * keeps one line in each set of its cache of two ways, and the code of the
 * interpreter would push it out.
 *
 * DGXT_STEP marks the rest of what steps run: variables, calls of
 * procedures, the reading of values, lists and dictionaries, the fields and
 * the methods of an owner. It stays where the linker puts it, but with
 * DGX_TCL_IN_IRAM, which lays both in IRAM, past the instruction cache: a
 * script that wakes between frames finds none of its code in the cache, for
 * the drawing has pushed it out. The commands a script calls, format or
 * lsort, stay in flash.
 *
 * DGXT_LOOP marks the loop of the executor, DGXT_NEAR the small functions
 * it leans on most, each beside DGXT_HOT or DGXT_STEP. On the ESP32 one
 * cache of two ways holds the lines of the code and of the constants, and
 * those 16 KB apart share a set: where three lines a script runs by turns
 * meet in a set, each pushes another out, and a build that puts them so
 * runs the script up to two times slower. So there the linker fragment lays
 * these functions in one piece of flash, those of DGXT_NEAR before the loop.
 * The loop begins with the instructions scripts run most and ends with some
 * 4 KB of those they seldom run, which lie 16 KB from the functions before
 * the loop: of the code run often the piece has one line a set, whatever the
 * linker does with the rest, and the other way is left to the table of
 * handlers, to the module and to the commands. So the functions of DGXT_NEAR
 * are to take 5 KB at most, and an instruction run often goes to the front
 * of the loop. The piece as a whole may be longer than 16 KB.
 *
 * The table of handlers, 1 KB, is read at every instruction. Left where the
 * linker puts it, it lies across the common instructions or the functions
 * before them in some builds, and a third line there costs a script up to
 * its double time. So there are DGXT_TABLES of it one after another, 16 KB,
 * and DGXT_TABLE_OF() is the number of the one the loop reads: the last
 * that begins no later in the way of the cache than the piece does. It lies
 * across the first KB of the piece, the instructions scripts seldom run
 * 16 KB on, and the end of what the linker put before the piece.
 * DGXT_NEAR_FEW, 1 KB of functions fewer scripts run, goes first for that.
 * The linker cannot be asked for addresses that fit: see CMakeLists.txt. A
 * firmware built with -Os has one table. The tables stay among the
 * constants: read from flash mapped for code, one costs some 6 cycles more
 * at every instruction of a script.
 *
 * DGXT_PATHS marks the functions of paths into structures and lists. They
 * go after the loop, one after another, so no two of them share a set; with
 * those of DGXT_NEAR and the table of handlers they share none either.
 *
 * DGXT_NEAR_STEP is DGXT_NEAR for a function that is not DGXT_HOT. On the
 * ESP32-S3 it lays the function, as DGXT_NEAR_FEW does, in the piece of
 * DGXT_HOT: its cache of instructions, 16 KB in eight ways, is just filled by
 * what a script with many procedures and upvar runs.
 */
#if defined(DGX_HOT_SECTION)
#include "sdkconfig.h"
#endif
#if defined(DGX_HOT_SECTION) && defined(CONFIG_DGX_TCL_IN_IRAM)
#define DGXT_STEP_STR_(x) #x
#define DGXT_STEP_STR(x)  DGXT_STEP_STR_(x)
#define DGXT_STEP         __attribute__((section(".dgxt_step." DGXT_STEP_STR(__COUNTER__))))
#define DGXT_HOT          DGXT_STEP
#else
#define DGXT_STEP
#if defined(CONFIG_IDF_TARGET_ESP32)
#define DGXT_HOT
#else
#include "../dgx_hot_priv.h"
#define DGXT_HOT DGX_HOT
#endif
#endif
#if defined(DGX_HOT_SECTION) && defined(CONFIG_IDF_TARGET_ESP32) && !defined(CONFIG_DGX_TCL_IN_IRAM)
/* the linker fragment sorts the sections by their names */
#define DGXT_PIECE_STR_(place, x) "." #place "." #x
#define DGXT_PIECE_STR(place, x)  DGXT_PIECE_STR_(place, x)
#define DGXT_PIECE(place)         __attribute__((section(".dgxt_loop" DGXT_PIECE_STR(place, __COUNTER__))))
#define DGXT_NEAR_FEW             DGXT_PIECE(0)
#define DGXT_NEAR                 DGXT_PIECE(1)
#define DGXT_NEAR_STEP            DGXT_NEAR
#define DGXT_LOOP                 DGXT_PIECE(2)
#define DGXT_PATHS                DGXT_PIECE(3)
#if !defined(CONFIG_COMPILER_OPTIMIZATION_SIZE)
/* where the piece begins, by the linker fragment */
extern const char _dgxt_loop_start[];
#define DGXT_TABLES       16u
#define DGXT_TABLE_OF(go) ((((uintptr_t)_dgxt_loop_start - (uintptr_t)(go)) >> 10) % DGXT_TABLES)
#endif
#else
#if defined(DGX_HOT_SECTION) && defined(CONFIG_IDF_TARGET_ESP32S3) && !defined(CONFIG_DGX_TCL_IN_IRAM)
#define DGXT_NEAR_FEW  DGXT_HOT
#define DGXT_NEAR_STEP DGXT_HOT
#else
#define DGXT_NEAR_FEW
#define DGXT_NEAR_STEP
#endif
#define DGXT_NEAR
#define DGXT_LOOP
#define DGXT_PATHS
#endif
#ifndef DGXT_TABLES
#define DGXT_TABLES       1u
#define DGXT_TABLE_OF(go) 0u
#endif

/*
 * The core commands, by dgxt_core_t (code.h): name, and the words after the
 * name as Tcl's message wrong # args: should be "set varName ?newValue?"
 * gives them. min and max count the words after the name.
 */
#define DGXT_CORE_ANY      255 /* max of a command that takes any number of words */
#define DGXT_CORE_COMPILED 1u  /* it takes scripts or expressions, so it runs only compiled */
#define DGXT_CORE_INNER    2u  /* what a command the compiler writes runs, by its number: no name a script writes finds it */
#define DGXT_CORE_DYN      4u  /* it runs a script in frames it puts up itself: only INVOKE_DYN calls it, its name under its words */

typedef struct
{
    const char *name;
    const char *usage;
    uint8_t     min, max;
    uint8_t     flags;
} dgxt_core_info_t;

extern const dgxt_core_info_t dgxt_core[DGXT_CORE_COUNT];

/* The numbers of the core commands in the order of their names, which dgxt_core_find() halves. */
extern const uint8_t dgxt_core_by_name[DGXT_CORE_COUNT];

/* The core command of a name, a leading :: removed; -1 when there is none, as for one of DGXT_CORE_INNER. */
int dgxt_core_find(const char *name, size_t len);

/* the end of the error of a command named as a reference, or as the path of an instance, after the name in quotes */
#define DGXT_REF_NAME_TEXT  "\" cannot be a command: a name that begins with & is a reference, which is a value"
#define DGXT_PATH_NAME_TEXT "\" cannot be a procedure or a struct: a name that begins with . is the path of an instance"

/* the longest message dgxt_core_usage() writes, with its NUL */
#define DGXT_USAGE_MAX 128

/* Writes wrong # args: should be "..." for a core command, NUL-terminated; returns its length. */
size_t dgxt_core_usage(dgxt_core_t core, char out[DGXT_USAGE_MAX]);

/*
 * A word read as the level of upvar or uplevel, as Tcl reads it: an
 * integer n >= 0 is n levels up, #n is level n, each with *n set; another
 * word that begins with # or a digit is a bad level, and any other is no
 * level.
 */
typedef enum
{
    DGXT_LEVEL_BAD,
    DGXT_LEVEL_NONE,
    DGXT_LEVEL_UP,
    DGXT_LEVEL_ABSOLUTE,
} dgxt_level_t;

dgxt_level_t dgxt_level_read(const char *text, size_t len, int32_t *n);

/*
 * The code of a completion as return -code and the on of try take it: ok,
 * error, return, break, continue, or an integer; false when the text is
 * none of them. The message of Tcl for that is DGXT_BAD_CODE_TEXT, after
 * bad completion code "text".
 */
bool dgxt_completion_code(const char *text, size_t len, int32_t *code);
#define DGXT_BAD_CODE_TEXT "\": must be ok, error, return, break, continue, or an integer"

/*
 * A name among names, a NULL-ended table, as Tcl takes an option or a
 * subcommand: the whole name, or a beginning no other name has. Returns its
 * index, -1 when none begins so, -2 when several do.
 */
int dgxt_lookup_prefix(const char *const *names, const char *text, size_t len);

/* The options of switch, and the end of the message of a bad one. */
typedef enum
{
    DGXT_SWITCH_EXACT,
    DGXT_SWITCH_GLOB,
    DGXT_SWITCH_INDEXVAR,
    DGXT_SWITCH_MATCHVAR,
    DGXT_SWITCH_NOCASE,
    DGXT_SWITCH_REGEXP,
    DGXT_SWITCH_LAST, /* -- */
    DGXT_SWITCH_OPTS
} dgxt_switch_opt_t;
extern const char *const dgxt_switch_options[DGXT_SWITCH_OPTS + 1];
#define DGXT_SWITCH_OPTIONS_TEXT "\": must be -exact, -glob, -indexvar, -matchvar, -nocase, -regexp, or --"

/* The subcommands of info that Tcl 8.6 has, for prefixes and messages; those not listed below are not supported. */
typedef enum
{
    DGXT_INFO_ARGS     = 0,
    DGXT_INFO_COMMANDS = 4,
    DGXT_INFO_DEFAULT  = 7,
    DGXT_INFO_EXISTS   = 9,
    DGXT_INFO_GLOBALS  = 12,
    DGXT_INFO_LEVEL    = 14,
    DGXT_INFO_LOCALS   = 17,
    DGXT_INFO_PROCS    = 21,
    DGXT_INFO_VARS     = 25,
    DGXT_INFO_SUBS     = 26
} dgxt_info_sub_t;
extern const char *const dgxt_info_subs[DGXT_INFO_SUBS + 1];
#define DGXT_INFO_SUBS_TEXT                                                                                                            \
    "\": must be args, body, class, cmdcount, commands, complete, coroutine, default, errorstack, exists, frame, functions, globals, " \
    "hostname, level, library, loaded, locals, nameofexecutable, object, patchlevel, procs, script, sharedlibextension, tclversion, or vars"
/* whether this interpreter has a subcommand of info */
static inline bool dgxt_info_supported(int sub)
{
    return sub == DGXT_INFO_ARGS || sub == DGXT_INFO_COMMANDS || sub == DGXT_INFO_DEFAULT || sub == DGXT_INFO_EXISTS || sub == DGXT_INFO_GLOBALS ||
           sub == DGXT_INFO_LEVEL || sub == DGXT_INFO_LOCALS || sub == DGXT_INFO_PROCS || sub == DGXT_INFO_VARS;
}

/* the subcommands of after, in Tcl's order; next is its own */
typedef enum
{
    DGXT_AFTER_CANCEL,
    DGXT_AFTER_IDLE,
    DGXT_AFTER_INFO,
    DGXT_AFTER_NEXT,
    DGXT_AFTER_SUBS
} dgxt_after_sub_t;
extern const char *const dgxt_after_subs[DGXT_AFTER_SUBS + 1];

/* ---- Instructions ---- */

#define DGXT_INSN_JUMPS 1u /* target is where it may go */
#define DGXT_INSN_ENDS  2u /* it never goes on to the next instruction */

/*
 * An instruction decoded. Operands by the layout of the instruction (code.h):
 *
 *   a       const, int (in imm), n, core, name, proc, slot of GLOBAL and of
 *           the forms .l .le, name of .g .ge, fn; the first slot of
 *           JUMP_CMP_LL, the slot of JUMP_CMP_LK
 *   b       n of INVOKE_CORE, INVOKE, INVOKE_C, INVOKE_C_X, CALL_FN; name
 *           of GLOBAL; n of APPEND and LAPPEND, flags of UNSET; the second
 *           slot of JUMP_CMP_LL
 *   imm     int, i32, the two i8 of ELEM as they lie, the bits of f32, the string const of INVOKE_C_X
 *   cmp     of JUMP_CMP and its forms
 *   target  of jumps and FOREACH_NEXT, whose counts are at counts
 *
 * pop and push are the values it takes from the stack and puts on it when
 * it goes on to the next instruction; a jump of JUMP_TRUE and JUMP_FALSE
 * leaves the stack as pop left it, one of FOREACH_NEXT as it was, one of
 * TRY_MATCH as well. need is the values it needs on the stack, more than
 * pop for FOREACH_NEXT, which reads its lists under the count, PICK, and
 * TRY_MATCH, which reads the code on top. A joined instruction is given
 * as the first of those it stands for, op and len too, and its own opcode
 * in joined, 0 for any other.
 */
typedef struct
{
    uint8_t        op;     /* dgxt_insn_op_t */
    uint8_t        flags;  /* DGXT_INSN_* */
    uint8_t        joined; /* dgxt_insn_op_t from DGXT_I_JOINED on, or 0 */
    uint16_t       len;   /* bytes: FOREACH_NEXT takes up to 259 */
    uint16_t       a, b;
    uint8_t        cmp;
    int32_t        imm;
    uint16_t       target;
    uint32_t       pop, push, need;
    const uint8_t *counts;
} dgxt_insn_t;

/* The mnemonics the listing gives, by opcode. */
extern const char *const dgxt_insn_names[DGXT_I_COUNT];

/* by the opcodes from DGXT_I_JOINED on: those of the instructions a joined one stands for, in their order, 0 after the last; 0 for one not joined */
#define DGXT_JOINED_MAX 5
extern const uint8_t dgxt_joined[DGXT_I_COUNT - DGXT_I_JOINED][DGXT_JOINED_MAX];

/* whether op is a joined instruction */
static inline bool dgxt_insn_joined(uint8_t op)
{
    return op >= DGXT_I_JOINED && op < DGXT_I_COUNT && dgxt_joined[op - DGXT_I_JOINED][0];
}

/* the opcode of the first instruction op stands for: op itself unless it is joined */
static inline uint8_t dgxt_insn_first(uint8_t op)
{
    return dgxt_insn_joined(op) ? dgxt_joined[op - DGXT_I_JOINED][0] : op;
}

/* the bytes of the instructions at pc of code when they are those op, a joined instruction, stands for; else 0 */
uint32_t dgxt_joined_len(const uint8_t *code, uint32_t size, uint32_t pc, uint8_t op);

/* joins the instructions of a block of code that can be run as one: only opcodes change */
void dgxt_join(uint8_t *code, uint32_t size);

/* Decodes the instruction at pc of size bytes of code: false when it is no instruction or runs past the end. */
bool dgxt_insn_decode(const uint8_t *code, uint32_t size, uint32_t pc, dgxt_insn_t *in);

/* ---- Compiling ---- */

/* A file to compile: its name, as errors and the module give it, and its text. */
typedef struct
{
    const char *name;
    const char *text;
    uint32_t    len;
} dgxt_source_t;

struct dgxt_tcmd;
struct dgxt_unit;

typedef struct
{
    uint32_t depth_max; /* nesting of the text allowed, 0 for DGXT_PARSE_DEPTH */
    /* a command defined outside the files being compiled, which a call may name; NULL when there is none */
    bool (*known)(void *arg, const char *name, size_t len);
    void *arg;
    /* the module keeps the text of the files and where each command lies in it, for the chain of calls of an error (code.h) */
    bool source;
    /* the commands in C by their descriptions (tcmd.c), whose calls are laid out and checked; NULL when there are none */
    const struct dgxt_tcmd *cmds;
    /*
     * Modules opened, libraries of procedures, in the order they are loaded: a call may name a procedure or a struct one
     * defines, a later one's hiding an earlier one's. The module keeps the name and the signature of each such procedure
     * it calls (DGXT_NAME_PROC), which the loading checks. A procedure or a struct of the files compiled hides theirs.
     */
    const struct dgxt_unit *const *units;
    uint32_t                       nunits;
    /*
     * Told, with arg, of each command the executor looks for by its name
     * when the module runs, which the code of the module does not name: a
     * core command a callback names (sub NULL); a command in C a callback
     * names, with its subcommand when it has them; a command in C whose
     * subcommand is known only then (sub NULL: any of them); and, with name
     * NULL, a command whose name is known only then: a name made at run
     * time, a callback or a script for later made so, after with a script
     * made so. file and line tell where. NULL when nobody asks: a build that
     * keeps only the commands its scripts call (dgx_tcl_build.h) does.
     */
    void (*by_name)(void *arg, const char *name, size_t len, const char *sub, size_t slen, uint32_t file, uint32_t line);
    /*
     * Told, with arg, of each subcommand of a class the executor looks for
     * by its name when the module runs: of a callback that names the path
     * of an instance, and, sub NULL, any of the class whose path a call
     * names with a subcommand known only then. NULL when nobody asks.
     */
    void (*by_instance)(void *arg, const char *cls, size_t len, const char *sub, size_t slen, uint32_t file, uint32_t line);
    /* the commands in C of sets an interpreter has added, by their tables, besides those of cmds; NULL when there are none */
    const dgx_tcl_commands_t *csets;
    uint32_t                  ncsets;
    /*
     * What the text of the file is compiled as: DGXT_BLOCK_SCRIPT, 0, the
     * scripts of the files, by default; DGXT_BLOCK_BODY, a body of the one
     * file given, which is block 0 of a module of no script, for the
     * executor to run in the variables of a frame (eval.c).
     */
    uint8_t root;
    /*
     * A body runs in the frame of a procedure that the compiler does not
     * know: its variables are found by their names when it runs, as the
     * form .s finds them, and global names none of them.
     */
    bool named;
    /*
     * The text comes while the scripts run, to a firmware that has the
     * compiler (eval.c): a script or an expression of a command that comes
     * from a substitution is compiled when it runs, as Tcl does it, where
     * the compiler of a module made on the computer gives the error that
     * it must be in braces (code.h, INVOKE_DYN); and a path of an instance
     * the text does not make is called by its name when the call runs,
     * where it is an error of a module made on the computer.
     */
    bool dynamic;
    /*
     * The text is one command that takes scripts, written as the list of
     * its words when it ran, which Tcl runs uncompiled: what an error that
     * leaves its scripts says is as for a command at the top level of a
     * file (dgxt_comp_direct()).
     */
    bool uncompiled;
    /*
     * The text is made while the scripts run and compiled alone, not as a
     * file is (eval.c): the text of eval or uplevel, a script or a body
     * from a substitution, a script of after or a word of the kind script
     * made at run time; line, a line of a console or of dgx_tclsh. Such a
     * text goes once nothing holds it, and a class it made would live in
     * it alone, so oo::class create and oo::define anywhere in it are
     * errors. A class is defined in a file compiled whole: a module, or
     * the text of dgx_tcl_compile().
     */
    bool made;
    bool line;
    /*
     * The module keeps no tables of lines (DGXT_UNIT_NOLINES, code.h): its
     * code is the same as with them. lines, when given, is told of them
     * instead, with lines_arg, once the module is made, block by block in
     * their order: the line its text begins on and the n entries of its
     * table, which are valid only during the call.
     */
    bool nolines;
    void (*lines)(void *lines_arg, uint32_t block, uint32_t line, const dgxt_line_t *entries, uint32_t n);
    void *lines_arg;
    /*
     * In a module without lines a procedure keeps its name only when the
     * module may reach it by its name when it runs (DGXT_NAME_OWN, code.h):
     * keep, nkeep, the names KEEP gives, of procedures the program finds by
     * their names among them; ALL or CORE among them, or all_names, keeps
     * every name, as a library of other modules and a text compiled while the
     * scripts run need, and so does a module that keeps its text (source).
     * proc_name, when given, is told with proc_name_arg
     * of the name of each procedure once the module is made, of those left
     * out too, in the order of their numbers.
     */
    const char *const *keep;
    uint32_t           nkeep;
    bool               all_names;
    void (*proc_name)(void *proc_name_arg, uint32_t proc, const char *name, size_t len);
    void *proc_name_arg;
    /*
     * The members of the enums the files give at their top level, which no
     * module keeps: when it is not NULL, called with enums_arg for each
     * once the module is made, file by file, in the order written.
     */
    void (*enums)(void *enums_arg, uint32_t file, const char *kind, const char *name, int32_t number);
    void *enums_arg;
    /*
     * The classes of the module and the declarations of the files, which
     * dgx_tclc -p writes: when it is not NULL, called with classes_arg for
     * each line once the module is made, a list of Tcl without its newline,
     * class by class in the order of their numbers, then the declarations
     * in the order written.
     */
    void (*classes)(void *classes_arg, const char *line, size_t len);
    void *classes_arg;
    /*
     * The phrases of the module, the words of the kind phrase its calls
     * have as their numbers alone: when it is not NULL, called with
     * phrases_arg for each once the module is made, in the order of their
     * numbers from 0: the class whose method or constructor has it, the
     * empty text for none, its text of len bytes, and the file and the line
     * of the first call that has it.
     */
    void (*phrases)(void *phrases_arg, const char *cls, const char *text, size_t len, uint32_t file, uint32_t line);
    void *phrases_arg;
    /*
     * The calls that have phrases, those with the empty text alone left
     * out: when it is not NULL, called with phrases_arg after the phrases,
     * for each call in the order compiled, with its class as above, its
     * command, its place, and two lists of Tcl of names and values: of its
     * words of the kind phrase with their numbers, and of its other words
     * that are written as they are, but for those of code.
     */
    void (*phrase_calls)(void *phrases_arg, const char *cls, const dgx_tcl_command_t *d, uint32_t file, uint32_t line, const char *phrases,
                         const char *words);
    /*
     * The body of each procedure and method, for dgx_tclc to look for
     * variables nothing gives a value: when it is not NULL, called with
     * bodies_arg as each is compiled, with its block, which a later pass
     * over the files may tell of again, its file, where the body lies in
     * the text of the file, and whether it names variables by values known
     * only when it runs, set $name or eval $script. A body that is no text
     * of a file is not told of.
     */
    void (*bodies)(void *bodies_arg, uint32_t block, uint32_t file, uint32_t from, uint32_t to, bool finds);
    void *bodies_arg;
} dgxt_compile_opts_t;

/*
 * The longest error text of compiling, with its NUL: on a chip it lies on
 * the stack of the compiler, which keeps it short; dgx_tclc and dgx_tclsh
 * give the whole text of a long list of subcommands or a long usage. A
 * text cut to fit ends with "...".
 */
#if defined(__XTENSA__) || defined(__riscv)
#define DGXT_COMPILE_ERROR_MAX 256
#else
#define DGXT_COMPILE_ERROR_MAX 1024
#endif

/* a place of an error of compiling that is not known */
#define DGXT_COMPILE_NOWHERE UINT32_MAX

/*
 * An error of compiling: file:line: text. Where it lies in the text of the
 * file, for the chain of calls of a text compiled while the scripts run
 * (vm.c), each DGXT_COMPILE_NOWHERE when not known, as in a word that is no
 * source: the innermost command, from cmd to cmd_end, and the one at the
 * top level of the file that holds it; with an error of parsing, the byte
 * it is at and its kind, and the expression it is in; the body of a loop
 * that Tcl runs uncompiled that holds it, which body tells, a dgxt_info_t.
 */
typedef struct
{
    uint32_t file; /* the number of the file in the order given */
    uint32_t line;
    uint32_t cmd, cmd_end, top, top_end, at, expr, expr_end, body;
    uint8_t  perr; /* dgxt_perr_t */
    uint8_t  info; /* dgxt_info_t of body */
    char     text[DGXT_COMPILE_ERROR_MAX];
} dgxt_compile_error_t;

/*
 * Compiles files into one module. The commands a call names are known when
 * compiling: core commands, procedures the files define anywhere, the
 * commands in C of opts->cmds, the procedures and the structs of
 * opts->units, and those opts->known knows. On success *module is the
 * module, of *size bytes, in memory of m, which the caller frees with
 * dgxt_free(m, *module, *size). On an error err tells the first one, and
 * no memory is left taken. opts may be NULL. The compiler takes no memory
 * but from m, and its recursion in C is bounded by the nesting of the
 * text, as the parser's is.
 */
bool dgxt_compile(dgxt_mem_t *m, const dgxt_source_t *files, size_t nfiles, const dgxt_compile_opts_t *opts, uint8_t **module, size_t *size,
                  dgxt_compile_error_t *err);

/*
 * The times dgxt_compile() has compiled the files, each of its turns over
 * them counted: kept only by a build of the tests, which defines
 * DGXT_COUNT_COMPILES to 1, to see how often a module is compiled.
 */
#ifndef DGXT_COUNT_COMPILES
#define DGXT_COUNT_COMPILES 0
#endif
#if DGXT_COUNT_COMPILES
extern uint32_t dgxt_compiles;
#endif

/*
 * What the compiling of a core command sees: the files compile_*.c each
 * compile a group of commands through these calls, and compile.c holds a
 * table of them by dgxt_core_t. A command is its words in the parser's
 * array, word 0 its name. Compiling a command emits instructions that leave
 * exactly one value, its result, on the stack; when discard is set the
 * result is not used, and they may leave nothing instead. On an error a
 * function records it and returns false.
 */
typedef struct dgxt_comp dgxt_comp_t;

typedef struct
{
    uint32_t word;   /* the first word in the parser's words */
    uint32_t nwords; /* the name included */
    uint32_t depth;  /* the nesting of the command's text */
    uint8_t  core;   /* dgxt_core_t */
    bool     discard; /* the result is not used: nothing need be left for it */
} dgxt_ccmd_t;

typedef bool (*dgxt_compile_fn_t)(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);

/*
 * A variable named by a word, once its name or field is on the stack as the
 * form needs. Forms only the compiler has: in a method a variable of its
 * class, one the owner holds, PARAM, or a field the owner gives, FIELD
 * (code.h); and a constant.
 */
typedef struct
{
    uint8_t  form;    /* dgxt_form_t, or DGXT_CFORM_PARAM, DGXT_CFORM_FIELD, DGXT_CFORM_CONST */
    uint16_t operand; /* slot or name; the number of the variable in the owner or of the field */
    uint16_t name;    /* a variable in the owner: the constant of its name; a field: its name in the module */
    uint32_t index;   /* a constant field of a constant name, to push before the values; UINT32_MAX when none */
    uint32_t pos;     /* a variable of the class or a field: where the word lies, for an error of an operation it does not take */
    uint8_t  shape;   /* DGXT_CFORM_ELEM: the shape of ELEM (code.h), what its operand is, as in form */
    uint8_t  base;
    int8_t   add[2]; /* the constants of ELEM */
    bool     path;   /* DGXT_CFORM_ELEM: a PATH, shape and add[0] its own */
} dgxt_cvar_t;

#define DGXT_CFORM_PARAM DGXT_FORMS
#define DGXT_CFORM_FIELD (DGXT_FORMS + 1)
#define DGXT_CFORM_CONST (DGXT_FORMS + 2)
#define DGXT_CFORM_ELEM  (DGXT_FORMS + 3) /* an element by an index in parts, which dgxt_comp_var_elem() pushed */

/* a word, read: */
dgxt_word_t dgxt_comp_word(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i);
/* whether word i is constant, and if so its value, NUL-terminated, which stays valid until the compiling ends */
bool dgxt_comp_const(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char **text, size_t *len);
/* word i for a message: its value when constant, else as written; NUL-terminated, valid as above */
bool dgxt_comp_quote(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char **text);
/* whether word i is the constant text kw */
bool dgxt_comp_is(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *kw);
/* the place of word i, for errors */
uint32_t dgxt_comp_pos(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i);
/* whether word i is written as its value: in braces, or plain text with no substitution or backslash sequence, as Tcl's simple word */
bool dgxt_comp_simple(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i);
/* whether the words from .. to - 1 all are */
bool dgxt_comp_all_simple(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from, uint32_t to);

/* pushes the value of word i; as a constant list when it is constant and list is set */
bool dgxt_comp_push(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, bool list);
/* pushes a constant text: the empty string needs no constant, and a number written as its text is pushed as the number */
bool dgxt_comp_push_text(dgxt_comp_t *c, const char *text, size_t len);
/* the integer whose text is exactly this, as the executor writes it; one of 8 bits */
bool dgxt_comp_exact_int(const char *text, size_t len, int32_t *v);
bool dgxt_comp_small_int(const char *text, size_t len, int8_t *v);
/*
 * Compiles word i as a script run in place, pushing its result, or with
 * discard leaving nothing: a word in braces, or one without substitutions,
 * compiled from its value when backslash sequences make that differ from
 * the text written. Any other word is the error "<what> of "cmd" must be in
 * braces".
 */
bool dgxt_comp_script(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, bool discard);
/*
 * The same of a script Tcl compiles when its command runs, without the
 * procedure around it, as it compiles the script of eval: a script of a
 * command Tcl runs uncompiled, or a word that is no plain text, which Tcl
 * compiles in place nowhere (DGXT_INFO_LATE, code.h).
 */
bool dgxt_comp_script_late(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, bool discard);
/*
 * Word i as a script of a command Tcl compiles: in place when the word is
 * plain text; else as one Tcl evaluates when the command runs, an error
 * that leaves it then being at the command, at an instruction of its own
 * emitted after the script (dgxt_comp_own()). At the top level of a file
 * Tcl evaluates the command itself, and nothing is added.
 */
bool dgxt_comp_script_word(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, bool discard);
/*
 * An instruction of the command being compiled that does nothing, at a new
 * label: the place an error that leaves a script or an expression the
 * command evaluates when it runs is then said to be at (DGXT_RANGE_INFO).
 */
bool dgxt_comp_own(dgxt_comp_t *c, uint32_t *label);
/* how many commands have been compiled so far: one more after an expression tells that it calls a command */
uint32_t dgxt_comp_commands(const dgxt_comp_t *c);
/*
 * Compiles element k of list, the list dgxt_comp_split() made of word i, as
 * a script run in place, as dgxt_comp_script() compiles a word: from the
 * source when the element is written there as it is, else from its value.
 * *pos: where it begins in the source, for the lines of an error in it.
 */
bool dgxt_comp_element_script(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint32_t list, uint32_t k, bool discard, uint32_t *pos);
/*
 * Compiles words from .. to - 1 as an expression, as expr does: one word in
 * braces, or words without substitutions, which expr would join with
 * spaces; pushes its value. A substitution would be done twice, so it is an
 * error. dgxt_comp_cond() compiles word i so and goes on at label when the
 * value is true for JUMP_TRUE, false for JUMP_FALSE, pushing nothing: &&
 * || ! and the comparisons jump by themselves.
 */
bool dgxt_comp_expr(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from, uint32_t to, const char *what);
bool dgxt_comp_cond(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, uint8_t jump, uint32_t label);

/* the variable word i names: pushes its name or field when the form needs one; dgxt_comp_var_form() pushes nothing */
bool dgxt_comp_var(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v);
bool dgxt_comp_var_form(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v);
/* as dgxt_comp_var() for the operations load, store and incr: a word a($x,$y) has the values of its index pushed, DGXT_CFORM_ELEM */
bool dgxt_comp_var_elem(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v);
/* emits the operation, a dgxt_elem_what_t, on a variable of the form DGXT_CFORM_ELEM */
bool dgxt_comp_elem(dgxt_comp_t *c, const dgxt_cvar_t *v, uint8_t what);
/* as dgxt_comp_var() for info exists, which gives 0 for a field a structure of the program does not have, as for one of the script */
bool dgxt_comp_var_exists(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v);
/* whether the form of a variable takes its name or field from the stack */
static inline bool dgxt_cvar_named(const dgxt_cvar_t *v)
{
    return v->form == DGXT_FORM_S || v->form == DGXT_FORM_LE || v->form == DGXT_FORM_GE;
}
/* the variable a constant name names, at place pos; nothing pushed: dgxt_comp_var_push() pushes its field */
bool dgxt_comp_var_name(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, dgxt_cvar_t *v);
bool dgxt_comp_var_push(dgxt_comp_t *c, const dgxt_cvar_t *v);
/* emits an operation on the variable; extra is n of APPEND and LAPPEND, flags of UNSET */
bool dgxt_comp_var_op(dgxt_comp_t *c, const dgxt_cvar_t *v, dgxt_var_op_t op, uint8_t extra);
/* stores the value on top into v, its name or field under the value as STORE takes them, and leaves nothing */
bool dgxt_comp_store_void(dgxt_comp_t *c, const dgxt_cvar_t *v);
/* adds k to a variable of the class in the owner, leaving nothing */
bool dgxt_comp_param_incr(dgxt_comp_t *c, const dgxt_cvar_t *v, int8_t k);
/* true unless the name is that of a constant or, in a method, of a variable of its class: the error then says so, then why */
bool dgxt_comp_not_member(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, const char *why);
/*
 * A word of the kind method written as it is, at pos, in a method of a
 * class: the name of a method of its class, the number of the name that
 * calls it in *index (code.h, DGXT_NAME_OWN and DGXT_NAME_SLOT).
 */
bool dgxt_comp_method_word(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, uint16_t *index);
/*
 * A word of the kind phrase written as it is, at pos: the number of its
 * phrase, one for each text of a class, in *number, -1 for the empty text.
 */
bool dgxt_comp_phrase(dgxt_comp_t *c, const char *text, size_t len, uint32_t pos, int32_t *number);
/*
 * Whether the words of a call of d, from first on, have their places known
 * when it is compiled, as a command that takes a phrase needs: an error
 * for a word of {*} or -options of a call of such a one.
 */
bool dgxt_comp_phrase_fixed(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first);
/* whether the calls with phrases are wanted (dgxt_compile_opts_t::phrase_calls), and one of them, at pos: its two lists, texts of the compiler */
bool dgxt_comp_phrase_calls(const dgxt_comp_t *c);
bool dgxt_comp_phrase_call(dgxt_comp_t *c, const dgx_tcl_command_t *d, const char *phrases, const char *words, uint32_t pos);
/* what is wrong with a word of the kind phrase that no call has written, after its name in quotes */
#define DGXT_PHRASE_TEXT "\" is a phrase, a text written in the call as it is and numbered when the call is compiled into a module"
/* my name ?arg ...?, its words from first on; with tail, tailcall my that ends the procedure (compile.c) */
bool dgxt_comp_my(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t first, bool tail);
/* the slot of a local of the procedure being compiled, made when new; false when there is no frame of locals */
bool dgxt_comp_local(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, uint8_t *slot);
/*
 * A word of the kind proc written as it is, at pos: the name of a procedure
 * the files, or a module given, must define, which is checked when all the
 * files are compiled; the empty string names none.
 */
bool dgxt_comp_proc_word(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos);
/* the name of the module such a word is, as written: a command name, linked when it runs as a call of the procedure is */
bool dgxt_comp_proc_name(dgxt_comp_t *c, const char *name, size_t len, uint16_t *index);
/* whether the code being compiled runs in the frame of a procedure, which has locals */
bool dgxt_comp_has_locals(const dgxt_comp_t *c);
/*
 * count locals without names from *slot on, which the code keeps for itself
 * (code.h), for a construct being compiled: ones another construct gave
 * back, or new ones. A construct gives them back when it is compiled, for
 * one after it to take: two that follow each other share theirs.
 */
bool dgxt_comp_hidden(dgxt_comp_t *c, uint32_t count, uint32_t pos, uint8_t *slot);
void dgxt_comp_hidden_end(dgxt_comp_t *c, uint8_t slot);
/* the local of a slot is an alias of the global variable of its name, which global made it */
void dgxt_comp_mark_global(dgxt_comp_t *c, uint8_t slot);
/*
 * Checks a name of a variable written as it is, given to a command that
 * takes a variable: a field of a structure of the program the descriptions
 * have must be one of its fields, when the name is that of the global
 * variable where the command is called, or, with global, at the global
 * level.
 */
bool dgxt_comp_check_var(dgxt_comp_t *c, const char *name, size_t len, bool global, uint32_t pos);
/* tells that the procedure being compiled names a variable by a value known only when it runs (opts.bodies) */
void dgxt_comp_finds_vars(dgxt_comp_t *c);
/* a name of the module, made when new */
bool dgxt_comp_name(dgxt_comp_t *c, const char *name, size_t len, dgxt_name_kind_t kind, uint16_t *index);
/* whether the code being compiled is at the global level, where variables are global: any block but that of a procedure */
bool dgxt_comp_global_level(const dgxt_comp_t *c);
/*
 * whether it runs in a frame the compiler does not know, whose variables are found by their names: that of a text
 * compiled for the frame of a procedure (opts.named), or the body of uplevel
 */
bool dgxt_comp_named_frame(const dgxt_comp_t *c);
/* whether word i can be compiled as a script or an expression: in braces, or with no substitution */
bool dgxt_comp_compilable(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i);
/* whether a script or an expression from a substitution is compiled when it runs (opts.dynamic) */
bool dgxt_comp_dynamic(const dgxt_comp_t *c);
/*
 * Runs the command as a call by the name of its core command, its words
 * pushed: one that takes scripts compiled when it runs (opts.dynamic).
 */
bool dgxt_comp_invoke_dyn(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
/*
 * eval of the text of the value pos places under the top, which stays: the
 * result pushed, or with discard nothing. The text is compiled when it runs.
 */
bool dgxt_comp_eval_value(dgxt_comp_t *c, uint32_t pos, bool discard);
/*
 * Word i of the command is the body of a loop Tcl runs uncompiled, which an
 * error says as info: what an error of compiling tells of it, until
 * dgxt_comp_body_leave() with the value this returns.
 */
uint64_t dgxt_comp_body_enter(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint8_t info);
void     dgxt_comp_body_leave(dgxt_comp_t *c, uint64_t saved);

/* emits an instruction of no operand, of a u8, of a u16, or of the two in their order */
bool dgxt_comp_emit(dgxt_comp_t *c, uint8_t op);
bool dgxt_comp_emit8(dgxt_comp_t *c, uint8_t op, uint8_t a);
bool dgxt_comp_emit16(dgxt_comp_t *c, uint8_t op, uint16_t a);
bool dgxt_comp_emit8_8(dgxt_comp_t *c, uint8_t op, uint8_t a, uint8_t b);
bool dgxt_comp_emit8_16(dgxt_comp_t *c, uint8_t op, uint8_t a, uint16_t b);
bool dgxt_comp_emit16_8(dgxt_comp_t *c, uint8_t op, uint16_t a, uint8_t b);
/* emits an instruction of an i32, or of a u8 and an i32 */
bool dgxt_comp_emit32(dgxt_comp_t *c, uint8_t op, int32_t a);
bool dgxt_comp_emit8_32(dgxt_comp_t *c, uint8_t op, uint8_t a, int32_t b);
/* a pop: when the instruction before it was a push nothing can jump past, the push is removed instead */
bool dgxt_comp_pop(dgxt_comp_t *c);
/* pops n values, 255 at a time */
bool dgxt_comp_popn(dgxt_comp_t *c, uint32_t n);
/* FOREACH_NEXT n label counts */
bool dgxt_comp_emit_foreach(dgxt_comp_t *c, uint8_t n, uint32_t label, const uint8_t *counts);
/* FOREACH_NEXT_L n slot label, then the n counts */
bool dgxt_comp_emit_foreach_l(dgxt_comp_t *c, uint8_t slot, uint8_t n, uint32_t label, const uint8_t *counts);
/* TRY_MATCH k label */
bool dgxt_comp_try_match(dgxt_comp_t *c, uint16_t k, uint32_t label);
/* CASE of a string constant of the text, and label */
bool dgxt_comp_case(dgxt_comp_t *c, const char *text, size_t len, uint32_t label);

/* labels: a new one, a jump to one, binding one here; n new ones numbered *first .. *first + n - 1 */
bool dgxt_comp_label(dgxt_comp_t *c, uint32_t *label);
bool dgxt_comp_labels(dgxt_comp_t *c, uint32_t n, uint32_t *first);
bool dgxt_comp_jump(dgxt_comp_t *c, uint8_t op, uint32_t label);
bool dgxt_comp_bind(dgxt_comp_t *c, uint32_t label);
/* binds here a label that the code before it does not go on to, an exception range or a jump reaching it with depth values on the stack */
bool dgxt_comp_bind_entry(dgxt_comp_t *c, uint32_t label, uint32_t depth);
/* the address of the next instruction, which the caller may keep: a range or a label is set there; and the depth there */
uint32_t dgxt_comp_here(dgxt_comp_t *c);
uint32_t dgxt_comp_depth(const dgxt_comp_t *c);

/*
 * Loops and catches being compiled, innermost last: break and continue
 * jump out of a loop when it is the innermost, and raise otherwise; return
 * raises when a catch holds it. A loop without a continue label is the
 * next script of for, where continue is not taken.
 */
bool dgxt_comp_loop_begin(dgxt_comp_t *c, uint32_t brk, uint32_t cont);
bool dgxt_comp_catch_begin(dgxt_comp_t *c);
void dgxt_comp_construct_end(dgxt_comp_t *c);
#define DGXT_COMP_NO_LABEL UINT32_MAX
/* an exception range over [start, end) */
bool dgxt_comp_range(dgxt_comp_t *c, dgxt_range_kind_t kind, uint32_t start, uint32_t end, uint32_t target, uint32_t target2, uint32_t depth);
/*
 * The range of catch over [start, end), its script beginning at place pos
 * of the source, and where the line of an error in it counts from:
 *
 *   DGXT_LINES_CATCH   from that script, but in a procedure from its body,
 *                      as Tcl counts the lines of the catch command, unless
 *                      the catch is in a script Tcl compiles without the
 *                      procedure around it (dgxt_comp_no_proc())
 *   DGXT_LINES_OWN     from the script even in a procedure, as for a
 *                      script of a command Tcl runs uncompiled
 *   DGXT_LINES_AROUND  as the lines around it count, for a script Tcl
 *                      compiles in place
 */
typedef enum
{
    DGXT_LINES_CATCH,
    DGXT_LINES_OWN,
    DGXT_LINES_AROUND,
} dgxt_lines_t;

bool dgxt_comp_catch_range(dgxt_comp_t *c, uint32_t start, uint32_t end, uint32_t target, uint32_t depth, uint32_t pos, dgxt_lines_t lines);
/*
 * A range DGXT_RANGE_INFO over [start, end), the code of a script that
 * begins at place pos, for the line Tcl adds when an error leaves the
 * script `what` of a command it runs uncompiled; label `at`, an instruction
 * of that command outside the script, or DGXT_COMP_NO_LABEL.
 */
bool dgxt_comp_info_range(dgxt_comp_t *c, uint32_t start, uint32_t end, uint32_t at, uint32_t depth, uint32_t pos, dgxt_info_t what);
/*
 * Whether the command being compiled is one Tcl evaluates directly as it
 * reads a file, not compiled: at the top level of a file, or in a [script]
 * of a word of such a command (DGXT_CMD_DIRECT).
 */
bool dgxt_comp_direct(const dgxt_comp_t *c);
/*
 * Whether Tcl compiles the command being compiled with no procedure: at the
 * global level, or in a script it compiles when a command runs, apart from
 * the procedure the command runs in: the script of eval, a script of a
 * command it runs uncompiled, a word that is no plain text. It runs
 * foreach, lmap, dict for, try with a handler and catch with a variable
 * uncompiled there.
 */
bool dgxt_comp_no_proc(const dgxt_comp_t *c);
bool dgxt_comp_break(dgxt_comp_t *c, bool cont);
bool dgxt_comp_return(dgxt_comp_t *c);

/* defines a procedure: name, parameters as a constant list, the word of the body */
bool dgxt_comp_proc(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *name, size_t len, const char *params, size_t plen, uint32_t body);

/*
 * Parses a constant text as a list at place pos; an error of the list is
 * one of compiling. *list then names the list, whose elements stay valid
 * until the compiling ends.
 */
bool dgxt_comp_split(dgxt_comp_t *c, const char *text, size_t len, uint32_t pos, uint32_t *list);
/* the list constant of a text, *k being UINT32_MAX when the text is no list; false only without memory */
bool dgxt_comp_list_const(dgxt_comp_t *c, const char *text, size_t len, uint32_t *k);
/* the same of a text that is a dictionary with no key twice, which is the list of its keys and values; UINT32_MAX for any other */
bool dgxt_comp_dict_const(dgxt_comp_t *c, const char *text, size_t len, uint32_t *k);
/* the list constant of an integer, then the words of a text that is a list */
bool        dgxt_comp_code_list(dgxt_comp_t *c, int32_t code, const char *words, size_t len, uint16_t *k);
uint32_t    dgxt_comp_split_count(const dgxt_comp_t *c, uint32_t list);
const char *dgxt_comp_split_item(const dgxt_comp_t *c, uint32_t list, uint32_t i, size_t *len);

/* foreach, or lmap with collect: the same compiling, the second leaving the list of the results of its body */
bool dgxt_comp_foreach(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, bool collect);

/* runs the command as written: its words pushed, then INVOKE_CORE, or with {*} as a list */
bool dgxt_comp_invoke_core(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);

/* whether an error has been recorded: a function that finds no constant may have run out of memory instead */
bool dgxt_comp_failed(const dgxt_comp_t *c);
/* an error at place pos, its text the pieces joined, up to a NULL */
bool dgxt_comp_fail(dgxt_comp_t *c, uint32_t pos, ...);
/* wrong # args: should be "..." of the command */
bool dgxt_comp_wrong_args(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);

/* the compiling of the core commands, in compile_var.c, compile_flow.c, compile_list.c */
bool dgxt_compile_set(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_unset(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_incr(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_append(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_global(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_info(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_expr(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_if(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_while(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_for(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_foreach(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_break(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_continue(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_proc(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_return(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_catch(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_list(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_lappend(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_lindex(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_lset(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_llength(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
/* try, in compile_errors.c */
bool dgxt_compile_try(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
/* eval, in compile.c */
bool dgxt_compile_eval(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
/* tailcall: the procedure ends and the command is called in its place, or a call of the core command (compile.c) */
bool dgxt_compile_tailcall(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
/* uplevel: a call by its name, its script written as it is compiled as a body that finds its variables by their names (compile.c) */
bool dgxt_compile_uplevel(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
/* rename: a call of the core command, its names written as they are checked (compile.c) */
bool dgxt_compile_rename(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_const(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_enum(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
/*
 * A literal word *text of a call for word w of a description of a kind of
 * an enum of numbers: an integer stays, the name of a member becomes the
 * text of its number; any other word of a description stays.
 */
bool dgxt_comp_enum_word(dgxt_comp_t *c, const dgx_tcl_word_t *w, const char **text, size_t *len, uint32_t pos);

/* ---- Descriptions of commands in C: tcmd.c, cdesc.c, compile_c.c ------- */

/*
 * A file of descriptions is Tcl text whose commands are lines of a kind
 * each, the first word telling which:
 *
 *   prefix tcl_gpio_                      the beginning of the names in C
 *   command gpio set {pin int} {level bool}
 *
 * A line functions names the functions of the whole file by a template,
 * functions %p%c_%s_%ss: %p is the prefix, %c the command, %s its
 * subcommand and %ss the one below it. What a command has not goes with
 * the _ before it, and %{s} is %s before a letter.
 *
 * A line prefix may come again: it begins the functions of the commands
 * below it, and the first, above all commands, the other names as well.
 *
 * The words of a command, in braces, are lists: {name}, {name kind},
 * {name kind value} for one that may be left out, {-name kind value} for
 * an option, {-name} for a flag; the kind enum takes its words after it,
 * {mode enum a b c}, or as a list when a value follows, {mode {enum a b c}
 * b}; {args} or {name args} takes the words left over. A structure of
 * the program is described by the name of its variable, its type in C and
 * its fields, {name kind} or {name string n}, with the header that declares
 * the type:
 *
 *   include app.h
 *   struct settings settings_t {volume int8} {name string 16}
 *
 * A kind of references names the pointer of C of its objects, and the
 * function that lets one go; a word of the kind, {dev sensor}, comes after
 * it in the same file. A command may be bound to a function of a library
 * itself, whose words that are no words of the command are a value it
 * writes through a pointer, {t out float}, or its result, {n return int};
 * a line errors tells how the functions bound after it tell a failure:
 *
 *   errors esp_err
 *   type sensor sensor_handle_t sensor_delete
 *   bind sensor temperature sensor_read_temperature {dev sensor} {t out float}
 *
 * A class of instances names a kind of references of the file; a command
 * makes an instance at the path of its word {path new label}, and the
 * subcommands of the path are described by lines instance, whose
 * descriptions begin with the object, a word of the kind self. A line
 * options is a group of options, which @name puts in place among the
 * words of a command, and a word {option @name} is one of their names; a
 * word {given given} tells a function which options a call gave:
 *
 *   class label widget
 *   options label {-text any} {-align {enum left center right} left}
 *   command label {path new label} @label
 *   instance label configure @label {given given}
 *
 * The parser is the one place that reads the files, for the compiler and
 * for dgx_tclc -H; a new kind of line is a new entry of its table.
 */

/* a kind of references described: its name, the dgx_tcl_type_t of the words of the kind, which the compiler alone reads, first */
typedef struct
{
    dgx_tcl_type_t desc;    /* release NULL: the C file makes the function */
    const char    *ctype;   /* the pointer of C its objects are */
    const char    *release; /* the function of C that lets one go, or NULL */
    const char    *elements; /* the dgxt_elements_t of the type, or NULL */
    uint32_t       file, line;
} dgxt_tcmd_type_t;

/* how bound functions tell a failure: a code of a type of C, which is ok or names an error */
typedef struct
{
    const char *name;   /* esp_err */
    const char *ctype;  /* esp_err_t */
    const char *ok;     /* ESP_OK */
    const char *text;   /* the function that gives the name of a code: esp_err_to_name */
    const char *header; /* the header that declares them, for one ready-made; NULL */
} dgxt_tcmd_errors_t;

/* the kinds of what a bound function gives, and the types of C of each */
typedef enum
{
    DGXT_OUT_INT, /* int */
    DGXT_OUT_INT8,
    DGXT_OUT_INT16,
    DGXT_OUT_INT32,
    DGXT_OUT_UINT8,
    DGXT_OUT_UINT16,
    DGXT_OUT_UINT32,
    DGXT_OUT_FLOAT,
    DGXT_OUT_BOOL,
    DGXT_OUT_INT64,
    DGXT_OUT_REF, /* a new reference without a name, to an object the interpreter holds */
    DGXT_OUT_KINDS
} dgxt_out_kind_t;

#define DGXT_OUT_RETURN 255u /* dgxt_tcmd_out_t::at of the result of the function */

/* what a bound function gives: a value it writes through a pointer, or its result */
typedef struct
{
    const char             *name;
    const dgxt_tcmd_type_t *type; /* of a reference */
    uint8_t                 kind; /* dgxt_out_kind_t */
    uint8_t                 at;   /* its place among the arguments of the function, or DGXT_OUT_RETURN */
} dgxt_tcmd_out_t;

/* the names of the kinds of what a bound function gives, by dgxt_out_kind_t, but DGXT_OUT_REF */
extern const char *const dgxt_out_kinds[DGXT_OUT_KINDS];

/* a class of instances described, and where */
typedef struct
{
    dgx_tcl_class_t         desc; /* subs: its subcommands in the order of their names, once its file is read; their fn NULL */
    const dgxt_tcmd_type_t *type;
    uint32_t                file, line;
    uint32_t                call_line; /* its first line callback, 0 for none */
} dgxt_tcmd_class_t;

/* a group of options described, which @name stands for: the words as written */
typedef struct
{
    const char        *name;
    const char *const *specs;
    uint32_t           count, file;
} dgxt_tcmd_group_t;

/*
 * A command described, and where. The name of its function in C is the
 * prefix that holds where it is described, then the subcommand, or the name without one; of a subcommand
 * of a class, the prefix, the class, _ and the subcommand; or what the
 * template of a line functions makes of them.
 */
typedef struct
{
    dgx_tcl_command_t         cmd; /* fn is NULL */
    uint32_t                  file, line;
    const char               *fname;  /* the name of its function in C */
    const char               *bind;   /* the function of a library it calls, NULL for a command of a function of its own */
    const dgxt_tcmd_errors_t *errors; /* how that function tells a failure; NULL when it does not */
    const dgxt_tcmd_out_t    *outs;   /* what it gives, in order */
    uint8_t                   nouts;
} dgxt_tcmd_cmd_t;

/* a structure of the program described, and where: its fields have no offsets, which the C file made of it gives */
typedef struct
{
    dgx_tcl_struct_t desc;
    const char      *ctype; /* its type in C */
    uint32_t         file, line;
} dgxt_tcmd_struct_t;

/* a constant of the descriptions, by a line const or as a member of an enum: its name and its value as texts, and where */
typedef struct
{
    const char *name, *text;
    dgxt_num_t  num;   /* DGXT_NUM_NONE for a text that is no number */
    bool        named;  /* a member of an enum a set gives itself: a name for the words of the enum only, no constant */
    bool        member; /* a member of an enum, which may have the name of a constant or of a member of another enum */
    uint32_t    file, line;
} dgxt_tcmd_const_t;

/* whether two numbers of constants are one value: an integer and an integer, or a float and a float, equal */
bool dgxt_tcmd_same_value(const dgxt_num_t *a, const dgxt_num_t *b);

/*
 * An enum of numbers described, a kind of words of commands that C reads
 * as int32_t: its members, constants of the descriptions consts[first]
 * on, count of them, or with by_file the members each file of scripts
 * gives by its line enum.
 */
typedef struct
{
    const char *name;
    bool        by_file, given; /* given: a line gave its members */
    uint32_t    first, count;
    uint32_t    file, line;     /* of its declaration, or of its members when they declare it */
    bool        around;         /* declared by another file, a word names it: of the set around */
} dgxt_tcmd_enum_t;

/* a word of a command whose kind is an enum of numbers */
typedef struct
{
    const dgx_tcl_word_t *word;
    uint32_t              e; /* in enums */
} dgxt_tcmd_eword_t;

/* the kinds of the words of a declaration (dgxt_tcmd_decl_t) */
typedef enum
{
    DGXT_DECL_ANY,     /* any, as written */
    DGXT_DECL_INT,     /* an integer of 32 bits */
    DGXT_DECL_ENUM,    /* one of the words values, its number among them */
    DGXT_DECL_NUMBERS, /* a member of the enum of numbers e */
    DGXT_DECL_METHOD,  /* a method the class exports, by its procedure; with set, or a name of set the file gives */
    DGXT_DECL_NEW,     /* a new name of set, which the file gives once */
    DGXT_DECL_NAME,    /* a name of set the file gives before */
} dgxt_decl_kind_t;

/* a word of a declaration described: with rest, the last, it takes the words left, each of its kind */
typedef struct
{
    const char        *name;
    uint8_t            kind; /* dgxt_decl_kind_t */
    bool               rest;
    const char        *set;    /* METHOD, NEW, NAME: the set of names, NULL for none */
    const char *const *values; /* ENUM: its words */
    uint32_t           nvalues;
    uint32_t           e; /* NUMBERS: in enums */
} dgxt_tcmd_dword_t;

/*
 * A declaration described, a line declare: a command a file of scripts
 * writes at its top level after a class, which the compiler checks and
 * tells dgx_tclc -p of, and which runs nowhere: no function of C has it.
 */
typedef struct
{
    const char              *name;
    const dgxt_tcmd_dword_t *words;
    uint32_t                 nwords;
    uint32_t                 file, line;
} dgxt_tcmd_decl_t;

typedef struct dgxt_tcmd
{
    dgxt_mem_t            *m;
    dgxt_tcmd_cmd_t       *cmds; /* in the order described */
    uint32_t               count, cap;
    dgxt_tcmd_struct_t    *structs; /* in the order described */
    uint32_t               nstructs, structs_cap;
    const char           **includes; /* the headers of the lines include, in the order read */
    uint32_t               nincludes, includes_cap;
    const char           **files; /* the names of the files, by their numbers */
    uint32_t               nfiles, files_cap;
    dgxt_tcmd_type_t     **types; /* in the order described, each where it stays */
    uint32_t               ntypes, types_cap;
    dgxt_tcmd_errors_t   **errors; /* those the lines errors describe, each where it stays */
    uint32_t               nerrors, errors_cap;
    dgxt_tcmd_class_t    **classes; /* in the order described, each where it stays */
    uint32_t               nclasses, classes_cap;
    dgxt_tcmd_cmd_t       *isubs; /* the subcommands of the classes, in the order described: cmd.name the class */
    uint32_t               nisubs, isubs_cap;
    dgxt_tcmd_group_t     *groups; /* in the order described */
    uint32_t               ngroups, groups_cap;
    const dgx_tcl_word_t **onames; /* the words of the commands whose kind is a group, {option @label}: enums of names of options */
    uint32_t               nonames, onames_cap;
    const char            *prefix;  /* the first of the last file read: of its table, types and constants */
    /*
     * The owner of the light contexts and the calls from C (dgx_tcl_owner_t),
     * from the line owner: the type, the member of its parameters, NULL for
     * none, and their count, whether a function writes them; and the fields
     * the scripts read, from the lines field. owner_type NULL for no owner.
     */
    const char         *owner_type, *owner_params;
    uint32_t            owner_nparams, owner_file, owner_line, fields_file;
    bool                owner_set;
    const char        **fields;
    uint32_t            nfields, fields_cap;
    /* the constants, in the order read, which every file of a module compiled with the descriptions sees */
    dgxt_tcmd_const_t *consts;
    uint32_t           nconsts, consts_cap;
    /* the enums of numbers, in the order read, and the words of the commands of their kinds */
    dgxt_tcmd_enum_t  *enums;
    uint32_t           nenums, enums_cap;
    dgxt_tcmd_eword_t *ewords;
    uint32_t           newords, ewords_cap;
    /* the declarations, in the order read */
    dgxt_tcmd_decl_t      *decls;
    uint32_t               ndecls, decls_cap;
    /*
     * The descriptions of the whole build, when the set is one file of them
     * read alone: the enums of numbers and the constants of the other files,
     * which its lines may name. NULL for none; the caller's, set after
     * dgxt_tcmd_init() and kept as long as the set is read.
     */
    const struct dgxt_tcmd *around;
    void                  *chunks;  /* the memory of the texts and the words */
    char                  *free_at; /* the room left in the last chunk */
    size_t                 free_left;
} dgxt_tcmd_t;

void dgxt_tcmd_init(dgxt_tcmd_t *set, dgxt_mem_t *m);
void dgxt_tcmd_free(dgxt_tcmd_t *set);

/*
 * Reads a file of descriptions, adding its commands to the set. An error
 * is file:line: text in err, its file being the number of this file among
 * those read, in the order read; a command described in two files names
 * both. The set keeps what it read whether it fails or not.
 */
bool dgxt_tcmd_read(dgxt_tcmd_t *set, const char *name, const char *text, size_t len, dgxt_compile_error_t *err);

/* the command of a name and subcommand, sub NULL for one without; NULL when the set has none */
const dgxt_tcmd_cmd_t *dgxt_tcmd_find(const dgxt_tcmd_t *set, const char *name, size_t len, const char *sub, size_t slen);
/* whether the set describes a command of a name, and whether it has subcommands */
bool dgxt_tcmd_named(const dgxt_tcmd_t *set, const char *name, size_t len, bool *subs);
/* the structure described under the name of its variable; NULL when the set has none */
const dgxt_tcmd_struct_t *dgxt_tcmd_struct(const dgxt_tcmd_t *set, const char *name, size_t len);
/* whether a word of a command of the set is of the kind of a group of options, whose words are the names of the options */
bool dgxt_tcmd_option_names(const dgxt_tcmd_t *set, const dgx_tcl_word_t *w);
/* the enum of numbers whose kind word w of a description is, NULL when it is none */
const dgxt_tcmd_enum_t *dgxt_tcmd_word_enum(const dgxt_tcmd_t *set, const dgx_tcl_word_t *w);
/* the enum of numbers of the name, NULL when there is none */
const dgxt_tcmd_enum_t *dgxt_tcmd_enum(const dgxt_tcmd_t *set, const char *name, size_t len);
/* the declaration of a name, NULL when the set has none */
const dgxt_tcmd_decl_t *dgxt_tcmd_decl(const dgxt_tcmd_t *set, const char *name, size_t len);
/* the class of a name, and a subcommand of a class; NULL when the set has none */
const dgxt_tcmd_class_t *dgxt_tcmd_class(const dgxt_tcmd_t *set, const char *name, size_t len);
const dgxt_tcmd_cmd_t   *dgxt_tcmd_isub(const dgxt_tcmd_t *set, const char *cls, size_t clen, const char *sub, size_t slen);

/*
 * The texts made from a description, for the compiler and the executor
 * alike. Each writes into out, cut to cap - 1 bytes and ended by a NUL when
 * cap > 0, and returns the whole length, so a call with cap 0 counts.
 *
 *   dgxt_cdesc_usage       wrong # args: should be "gpio wait pin edge
 *                          ?-timeout value?"
 *   dgxt_cdesc_enum_error  bad mode "x": must be input, output, pullup, or
 *                          opendrain; ambiguous mode "o" for a prefix of
 *                          several
 *   dgxt_cdesc_option_error bad option "-x": must be -pad or -color
 *   dgxt_cdesc_sub_error   unknown or ambiguous subcommand "x": must be get,
 *                          set, or wait, the words of the names given in
 *                          their order, past the skip bytes of a group
 */
size_t dgxt_cdesc_usage(const dgx_tcl_command_t *c, char *out, size_t cap);
/*
 * the usage of the constructor of a class of objects: class new ?word ...?, or with create class create name ?word ...?;
 * with cls, of clen bytes, that class in place of the class of the constructor, one below it that has no constructor of
 * its own
 */
size_t dgxt_cdesc_usage_ctor(const dgx_tcl_command_t *c, const char *cls, size_t clen, bool create, char *out, size_t cap);
/*
 * the usage of a method in C, or of the constructor of its class, that a method of a class of the scripts below the
 * class calls for its object: my publish ?word ...?, or with next, next ?word ...?, as TclOO tells the words of my and
 * next
 */
size_t dgxt_cdesc_usage_self(const dgx_tcl_command_t *c, bool next, char *out, size_t cap);
/* the same with another name for the command, nlen bytes: the path an instance is called by; NULL for its own */
size_t dgxt_cdesc_usage_as(const dgx_tcl_command_t *c, const char *name, size_t nlen, char *out, size_t cap);
size_t dgxt_cdesc_enum_error(const dgx_tcl_word_t *w, const char *text, size_t len, bool ambiguous, char *out, size_t cap);
size_t dgxt_cdesc_option_error(const dgx_tcl_command_t *c, const char *text, size_t len, char *out, size_t cap);
size_t dgxt_cdesc_sub_error(const char *const *subs, uint32_t count, size_t skip, const char *text, size_t len, char *out, size_t cap);

/*
 * A subcommand of two words, "morph new", is one of a group, whose word is
 * the first: it is looked for word by word, first among the first words of
 * the subcommands, then, past the skip bytes of the word of the group and
 * its space, among the second words of that group. A word names a word of
 * them whole or by any unambiguous prefix.
 */
typedef struct
{
    const char              *text;    /* the word written, of len bytes */
    size_t                   len;
    const char              *group;   /* a subcommand of the group looked in, its first skip bytes; skip 0 for the first word */
    size_t                   skip;
    const dgx_tcl_command_t *found;   /* a subcommand whose word is the one named */
    uint32_t                 matches; /* how many words begin with the text; 1 when one is named whole */
    bool                     whole;
} dgxt_sub_match_t;

/* the word of a subcommand a search looks at, and its length; NULL when the subcommand is not of the group */
const char *dgxt_cdesc_sub_word(const dgxt_sub_match_t *m, const char *sub, size_t *len);
/* looks at one more subcommand; true when it is the one found so far. The word names it when matches is 1 in the end */
bool dgxt_cdesc_sub_try(dgxt_sub_match_t *m, const dgx_tcl_command_t *d);
/* the bytes of the word of the group of a subcommand after the skip bytes, with its space; 0 when the subcommand ends there */
size_t dgxt_cdesc_sub_group(const char *sub, size_t skip);

/* the word of an enum a text names: its number, the whole word or any unambiguous prefix; -1 for none, -2 for several */
int dgxt_cdesc_enum_find(const dgx_tcl_word_t *w, const char *text, size_t len);
/* the word of an option or a flag a text names, -name as written: its number in the description, or -1 */
int dgxt_cdesc_option_find(const dgx_tcl_command_t *c, const char *text, size_t len);
/* the n-th word of an enum, and its length */
const char *dgxt_cdesc_enum_word(const dgx_tcl_word_t *w, uint32_t n, size_t *len);

/* whether a word of a description is one no call writes, which the executor gives: the object of an instance, the options given */
static inline bool dgxt_word_hidden(const dgx_tcl_word_t *w)
{
    return w->kind == DGX_TCL_SELF || w->kind == DGX_TCL_GIVEN;
}

/*
 * Whether a description begins with a path a call may leave out, {path
 * {new label} {}}. It takes no place of the words: the first word in a
 * place is the path when it comes from a substitution, or when it is
 * written as a path is, dgxt_path_like(); else there is none, and the word
 * takes its place.
 */
static inline bool dgxt_path_optional(const dgx_tcl_command_t *d)
{
    return d->nwords && d->words[0].kind == DGX_TCL_NEW && (d->words[0].flags & DGX_TCL_WORD_OPTIONAL);
}

/* whether a text is written as a path is: it begins with a dot and has no white space, as a body or a text there may begin with a dot */
bool dgxt_path_like(const char *text, size_t len);

/*
 * The subcommand of a class a text names, the whole name or any
 * unambiguous prefix; NULL when none does, *ambiguous telling whether
 * several do. And the message unknown or ambiguous subcommand "x": must
 * be cget, configure, or destroy, written as the texts above are.
 */
const dgx_tcl_command_t *dgxt_cdesc_class_sub(const dgx_tcl_class_t *cls, const char *text, size_t len, bool *ambiguous);
size_t                   dgxt_cdesc_class_sub_error(const dgx_tcl_class_t *cls, const char *text, size_t len, char *out, size_t cap);

/*
 * The method of an object of a class with a constructor a text names, the
 * whole name alone, as TclOO takes it; NULL for none. The message unknown
 * method "x": must be destroy, publish or subscribe, of the names given in
 * their order, and of the methods of a class, destroy among them.
 */
const dgx_tcl_command_t *dgxt_cdesc_class_method(const dgx_tcl_class_t *cls, const char *text, size_t len);
size_t                   dgxt_cdesc_method_error(const char *const *names, uint32_t count, const char *text, size_t len, char *out, size_t cap);
size_t                   dgxt_cdesc_class_method_error(const dgx_tcl_class_t *cls, const char *text, size_t len, char *out, size_t cap);

/*
 * The forms of the texts of references, cdesc.c. A name is & and parts of
 * letters, digits and _ joined by dots, none of them empty and none
 * beginning with 0x. A reference without a name is &, its type, .0x and
 * the address of its record in hex, as a pointer prints: lower case, no 0
 * before the first digit.
 */
typedef enum
{
    DGXT_REF_NONE, /* no text of a reference */
    DGXT_REF_NAME, /* a name */
    DGXT_REF_AUTO, /* the text of one without a name: its type, the *klen bytes after &, and the address *addr */
} dgxt_ref_form_t;

/* the form of a text, and in *hex_part whether a part begins with 0x */
dgxt_ref_form_t dgxt_ref_form(const char *text, size_t len, size_t *klen, uintptr_t *addr, bool *hex_part);

/* why a text is no name a script or the program may give a reference, NULL when it is one: the end of a message */
const char *dgxt_ref_bad_name(const char *text, size_t len);

/*
 * The forms of the paths of instances, cdesc.c: a dot, then parts of
 * letters, digits and _ joined by dots, none of them empty; a dot alone is
 * the root, which no script makes.
 */
typedef enum
{
    DGXT_PATH_NONE, /* no path */
    DGXT_PATH_ROOT, /* . */
    DGXT_PATH,      /* .status, .f.ok */
} dgxt_path_form_t;

dgxt_path_form_t dgxt_path_form(const char *text, size_t len);

/*
 * The forms of the names of objects of the classes with constructors and
 * of the classes of modules: letters, digits and _, as class create name
 * gives one, or a name new gives, the class, # and digits, *made set. The
 * texts of references and paths are never such names. And why a text is
 * no name create takes, NULL when it is one.
 */
bool        dgxt_object_form(const char *text, size_t len, bool *made);
const char *dgxt_object_bad_name(const char *text, size_t len);
/* why a text is no path a script may make an instance at, NULL when it is one: the end of a message */
const char *dgxt_path_bad(const char *text, size_t len);

/* whether a name of a type of references is letters, digits and _, as the text of a reference without a name takes it */
bool dgxt_type_name_ok(const char *name);

/* the kinds of fields of structures in C as a description names them, by dgx_tcl_field_kind_t */
extern const char *const dgxt_field_kinds[DGX_TCL_FIELD_KINDS];
/* bad field "volum" of settings: must be volume, brightness, or name, settings the variable; written as the texts above are */
size_t dgxt_cstruct_field_error(const dgx_tcl_struct_t *d, const char *name, size_t nlen, const char *text, size_t len, char *out, size_t cap);

/*
 * The compiling of a call of a command in C, compile_c.c: words from first
 * on, after the name and the subcommand; of a subcommand of a class, after
 * the path, which is word 0 of the command.
 */
bool dgxt_compile_ccall(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first);
/* vector for and vector reduce, their words from first on: the expression becomes the code their function runs (DGXT_FOR_CODE of code.h) */
bool dgxt_comp_vector_for(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, bool reduce);
/* class new ?word ...? or, with create, class create name ?word ...?: the constructor d of a class of objects in C */
bool dgxt_compile_cnew(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, bool create);
/*
 * A method in C, or the constructor of its class, d, called for the object of the method being compiled, of a class of
 * the scripts below the class in C: its word 0 the object, local 0 of the method, and its words those of the command
 * from word first on, laid out by d. With next, the call is next, else my, as the errors of its words tell.
 */
bool dgxt_compile_cself(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, bool next);
/*
 * The path of an instance of a class a call makes, written as it is at
 * place pos, which a call of the path anywhere in the module calls; a path
 * the module makes of another class too is the error that names both
 * places.
 */
bool dgxt_comp_declare(dgxt_comp_t *c, const char *path, size_t len, const dgx_tcl_class_t *cls, uint32_t pos);
/* whether a name is that of an object the files make, or a module given, of a class in C or of the files */
bool dgxt_comp_object(const dgxt_comp_t *c, const char *name, size_t len);
/*
 * A name that is no object the files have made yet, where an object is
 * expected: true when a first compiling takes it so, as the files may make
 * the object later, and compiles the files again, where it is the error.
 */
bool dgxt_comp_later(dgxt_comp_t *c);
/* the command in C of a name and subcommand, sub NULL for one without, among those the compiler knows; NULL when there is none */
const dgx_tcl_command_t *dgxt_comp_c_find(const dgxt_comp_t *c, const char *name, size_t len, const char *sub, size_t slen);
/* whether the compiler knows a command in C of a name, and whether it has subcommands */
bool dgxt_comp_c_named(const dgxt_comp_t *c, const char *name, size_t len, bool *subs);
/*
 * Checks a callback written as it is, at place pos: a list whose first
 * element names a command that takes one more word; procedures, which may
 * be defined later in the files, are checked when all are compiled. The
 * names of members of enums of numbers among the words of a command in C
 * become their numbers: *text and *len are then a text of the compiler.
 */
bool dgxt_comp_callback(dgxt_comp_t *c, const char **text, size_t *len, uint32_t pos);
/* the text of a list of n elements, kept by the compiler, in *text and *len */
bool dgxt_comp_list_join(dgxt_comp_t *c, const char *const *items, const size_t *lens, uint32_t n, const char **text, size_t *len);
/* tells opts.by_name, when there is one, of a command looked for by its name when the module runs, at place pos */
void dgxt_comp_by_name(dgxt_comp_t *c, const char *name, size_t len, const char *sub, size_t slen, uint32_t pos);

/* the module may look for a procedure by a name that is no word written in it: every procedure keeps its name */
void dgxt_comp_all_names(dgxt_comp_t *c);
/*
 * Compiles word i as a block of kind DGXT_BLOCK_BODY or DGXT_BLOCK_EXPR,
 * which runs in the frame of the code being compiled, and pushes its
 * constant; DGXT_BLOCK_SCRIPT, a script for later at the global level.
 */
bool dgxt_comp_code_block(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_block_kind_t kind, const char *what);
/* the memory of the compiler, and the place of the command being compiled, for an error of its own */
dgxt_mem_t *dgxt_comp_mem(const dgxt_comp_t *c);
uint32_t    dgxt_comp_here_pos(const dgxt_comp_t *c);
/*
 * The subcommand a text names, the whole word or any unambiguous prefix;
 * NULL with the error of Tcl at place pos. With group, a subcommand found
 * before whose first skip bytes are the word of a group, one of that group.
 */
const dgx_tcl_command_t *dgxt_comp_sub(dgxt_comp_t *c, const char *name, size_t len, const char *group, size_t skip, const char *sub, size_t slen,
                                       uint32_t pos);
/*
 * Checks the words of a callback, elements first .. of list, which the
 * command d is to take with one more; when names of members of enums of
 * numbers among them become numbers, *text and *len are the list with them.
 */
bool dgxt_comp_callback_words(dgxt_comp_t *c, const dgx_tcl_command_t *d, uint32_t list, uint32_t first, uint32_t pos, const char **text,
                              size_t *len);
/* pushes a text as a string constant, as it is, a number too */
bool dgxt_comp_push_string(dgxt_comp_t *c, const char *text, size_t len);
/* emits INVOKE_C or INVOKE_C_X of the command d */
bool dgxt_comp_invoke_c(dgxt_comp_t *c, const dgx_tcl_command_t *d, uint8_t n, const char *shape);
/* emits INVOKE_C_K of the command d: n words pushed, then count cells */
bool dgxt_comp_invoke_c_k(dgxt_comp_t *c, const dgx_tcl_command_t *d, uint8_t n, const dgxt_ucell_t *cells, uint32_t count);

/* ---- Modules ---- */

/*
 * A module opened: where its tables lie. links is the interpreter's, one
 * per name (dgxt_unit_links()), NULL until it makes them.
 */
typedef struct dgxt_unit
{
    const uint8_t       *base;
    uint32_t             size;
    const dgxt_header_t *head;
    const uint32_t      *consts;
    const dgxt_name_t   *names;
    const dgxt_block_t  *blocks;
    const dgxt_bdebug_t *debug; /* NULL in a module without */
    const uint16_t      *procs; /* the block of each procedure */
    const dgxt_decl_t   *decls;
    const dgxt_class_t  *classes;
    void               **links;
} dgxt_unit_t;

/*
 * What follows the code of a block, at the next offset divisible by 4:
 * the default value of each parameter of a procedure, a constant,
 * DGXT_NONE16 for none, which a call reads; then the constant of the name
 * of each local, DGXT_NONE16 for one without, of a BODY or an EXPR none,
 * the locals being the parent's; then its ranges.
 */
static inline const uint16_t *dgxt_block_defaults(const dgxt_unit_t *u, const dgxt_block_t *b)
{
    return (const uint16_t *)(const void *)(u->base + ((b->code + b->size + 3u) & ~3u));
}

static inline const uint16_t *dgxt_block_locals(const dgxt_unit_t *u, const dgxt_block_t *b)
{
    return dgxt_block_defaults(u, b) + b->nparams;
}

static inline const dgxt_range_t *dgxt_block_ranges(const dgxt_unit_t *u, const dgxt_block_t *b)
{
    return (const dgxt_range_t *)(const void *)(dgxt_block_locals(u, b) + b->nlocals);
}

/*
 * The link of a name of a procedure of the module called by its number
 * (DGXT_NAME_OWN): its number shifted by two, made odd, which a pointer to
 * a command never is, DGXT_OWN_LATER until its proc has run, DGXT_OWN_LINK
 * then: a script calls it only once it is defined, as one with a name; a
 * method, which no proc defines, has DGXT_OWN_LINK from the loading on.
 * DGXT_OWN_PROC() gives the number back, DGXT_OWN_READY() whether the
 * link may be called. A name of a place of the tables of the classes
 * (DGXT_NAME_SLOT) has none, NULL, so that the quick ways of a call leave
 * it to the long one, which looks at the kind of the name first.
 */
#define DGXT_OWN_LINK(proc)  ((void *)(uintptr_t)(((uintptr_t)(proc) << 2) | 1u))
#define DGXT_OWN_LATER(proc) ((void *)(uintptr_t)(((uintptr_t)(proc) << 2) | 3u))
#define DGXT_IS_OWN(link)    (((uintptr_t)(link)) & 1u)
#define DGXT_OWN_READY(link) ((((uintptr_t)(link)) & 3u) == 1u)
#define DGXT_OWN_PROC(link)  ((uint32_t)((uintptr_t)(link) >> 2))

/* the block of procedure proc */
static inline __attribute__((always_inline)) const dgxt_block_t *dgxt_unit_proc(const dgxt_unit_t *u, uint32_t proc)
{
    return &u->blocks[u->procs[proc]];
}

/*
 * Whether the classes of a module opened are whole, what dgxt_unit_open()
 * leaves to those that use them, the loading of a firmware that keeps
 * classes (dgx_tcl_build.h): each after its base, with as many places as
 * its base and as many variables at least, its name a string, its values
 * and its places inside the module, each place none, what the place of
 * the base holds, or a method of the class itself (of any class, for a
 * class of owners). The tables of each class lie after those of the class
 * before it, as the compiler lays them out, so the time is linear in the
 * size of the module.
 */
bool dgxt_unit_classes_ok(const struct dgxt_unit *u);

/* whether procedure proc is a method, whose block names its class */
static inline __attribute__((always_inline)) bool dgxt_unit_method(const dgxt_unit_t *u, uint32_t proc)
{
    return dgxt_unit_proc(u, proc)->parent != DGXT_NONE16;
}

/* the places of the table of class k; whether the method of a place is exported in it, by the bits after them */
static inline const uint16_t *dgxt_class_slots(const dgxt_unit_t *u, const dgxt_class_t *k)
{
    return (const uint16_t *)(const void *)(u->base + k->slots);
}

static inline bool dgxt_class_exports(const dgxt_unit_t *u, const dgxt_class_t *k, uint32_t slot)
{
    return (u->base + k->slots + 2u * k->nslots)[slot / 8u] >> (slot % 8u) & 1u;
}

/* the base of class k among the classes of the module, DGXT_NONE16 for none: that of a class below a class in C is none of them */
static inline uint32_t dgxt_class_base(const dgxt_unit_t *u, uint32_t k)
{
    return u->classes[k].flags & DGXT_CLASS_BASE_C ? DGXT_NONE16 : u->classes[k].base;
}

/* the names of the places of a class of objects, the constant of each */
static inline const uint16_t *dgxt_class_names(const dgxt_unit_t *u, const dgxt_class_t *k)
{
    return (const uint16_t *)(const void *)(u->base + k->names);
}

/* the lines and the text of block i, or the empty record of a module that keeps neither */
const dgxt_bdebug_t *dgxt_block_debug(const dgxt_unit_t *u, uint32_t i);

/* the text that names procedure proc in a message: its name, or its number written in num when it has none */
const char *dgxt_unit_proc_label(const dgxt_unit_t *u, uint32_t proc, char num[DGXT_NUM_TEXT_MAX], size_t *len);

/*
 * Whether the variables of the classes of a module opened are whole, what
 * dgxt_unit_open() leaves to those that use them: each instruction of a
 * variable lies in the code of a method, below the count of the variables
 * of its class; each FIELD names a field of its own number.
 */
bool dgxt_unit_params_ok(const struct dgxt_unit *u);

/*
 * Whether a module makes objects, of its classes of objects or of a class
 * in C, by its constructor. And whether the objects it makes are whole,
 * what dgxt_unit_open() and dgxt_unit_classes_ok() leave to those that run
 * them: each OBJVAR lies in the code of a method of a class of objects,
 * past its object and below the count of the variables of its class; no
 * code of such a method, nor of a body or an expression in its frame,
 * writes its local 0, the object, or makes it stand for another variable;
 * each OBJ_NEW and OBJ_CREATE names a class of objects.
 */
bool dgxt_unit_makes_objects(const struct dgxt_unit *u);
bool dgxt_unit_objects_ok(const struct dgxt_unit *u);

/* What is wrong with a module that does not open: a fixed text, and the block and address when it is in code. */
typedef struct
{
    const char *what;
    uint32_t    block; /* UINT32_MAX when not in a block */
    uint32_t    addr;
    uint16_t    format; /* of a module refused for its format, "too old" or "too new"; 0 for any other reason */
} dgxt_unit_error_t;

/*
 * Opens a module of size bytes at an address divisible by 4, checking it
 * whole: the header, the bounds of every part and table, every constant,
 * name, block and procedure, and the code of every block along every
 * path: each instruction and its operands within the tables, each jump to
 * the start of an instruction of its block, the depth of the stack the
 * same along every path to a place and never above the block's stack, no
 * path running off the end, exception ranges nested, the deeper inside,
 * the stack never below the depth of a range in it, and the place a range
 * of a script names held by just the ranges that hold that range. The time
 * is linear in the size of the module: a record that several entries share
 * is checked once, and records that overlap where the compiler never lays
 * them so are refused (code.h). The check takes memory from m for a while:
 * four bytes for each byte of the largest block, four for each of its
 * ranges, and two bits for every four bytes of the module; nothing is kept.
 */
bool dgxt_unit_open(dgxt_mem_t *m, dgxt_unit_t *u, const void *bytes, size_t size, dgxt_unit_error_t *err);

/*
 * Checks the calls of commands in C of a module opened, once its names
 * with signatures are linked to the commands they call (dgxt_native_t):
 * the count of words of each INVOKE_C and INVOKE_C_K is that of the
 * description, and each cell of INVOKE_C_K is what its word converts to,
 * which the executor then takes as it is.
 */
bool dgxt_unit_check_calls(const dgxt_unit_t *u, dgxt_unit_error_t *err);

/*
 * Whether a light context paused in procedure proc of a module opened may
 * go on at pc, into *place: right after an instruction that calls a
 * command, one a path from the start of the procedure reaches, where the
 * stack holds nothing under the words of the call, as only a pause there
 * leaves it; with void_call one whose result is not used, without it one
 * that leaves its result. The depths come from the walk of the check of the module,
 * with four bytes of m for each byte of the procedure for a while; out of
 * memory is DGXT_ERR_NOMEM.
 */
dgxt_status_t dgxt_unit_pause_place(dgxt_mem_t *m, const dgxt_unit_t *u, uint32_t proc, uint32_t pc, bool void_call, bool *place);

/*
 * The procedures a module defines, by name: the last of a name, with or
 * without a leading ::, or -1 when it defines none; the signature of one,
 * DGXT_PROC_SIG() (code.h); and a signature in words, "2 parameters, 1
 * optional, and args", for the error of a module that calls a procedure of
 * another module and was compiled against another signature.
 */
#define DGXT_SIG_TEXT_MAX 48
int32_t  dgxt_unit_proc_find(const dgxt_unit_t *u, const char *name, size_t len);
uint32_t dgxt_unit_proc_sig(const dgxt_unit_t *u, uint32_t proc);
size_t   dgxt_proc_sig_text(uint32_t sig, char out[DGXT_SIG_TEXT_MAX]);

/* Makes the links of a module, one per name, all empty; and frees them. */
dgxt_status_t dgxt_unit_links(dgxt_mem_t *m, dgxt_unit_t *u);
void          dgxt_unit_links_free(dgxt_mem_t *m, dgxt_unit_t *u);
/* Empties the links of command names, as a new command may change what a name finds. */
void dgxt_unit_links_reset(dgxt_unit_t *u);

static inline dgxt_const_kind_t dgxt_unit_const_kind(const dgxt_unit_t *u, uint32_t k)
{
    return (dgxt_const_kind_t)DGXT_CONST_KIND(u->consts[k]);
}

/* a constant string; a list; the block of a block constant */
static inline const dgxt_ustr_t *dgxt_unit_str(const dgxt_unit_t *u, uint32_t k)
{
    return (const dgxt_ustr_t *)(const void *)(u->base + DGXT_CONST_OFFSET(u->consts[k]));
}

/* the empty string, the name a procedure without a name gives (unit.c) */
extern const struct dgxt_empty_ustr
{
    dgxt_ustr_t ustr;
    char        text[1];
} dgxt_no_proc_name;

/* the name of procedure proc, the empty string for one without a name */
static inline const dgxt_ustr_t *dgxt_unit_proc_name(const dgxt_unit_t *u, uint32_t proc)
{
    uint16_t k = dgxt_unit_proc(u, proc)->name;
    return k == DGXT_NONE16 ? &dgxt_no_proc_name.ustr : dgxt_unit_str(u, k);
}

static inline const dgxt_ulist_t *dgxt_unit_list(const dgxt_unit_t *u, uint32_t k)
{
    return (const dgxt_ulist_t *)(const void *)(u->base + DGXT_CONST_OFFSET(u->consts[k]));
}

static inline uint32_t dgxt_unit_code_block(const dgxt_unit_t *u, uint32_t k)
{
    return *(const uint32_t *)(const void *)(u->base + DGXT_CONST_OFFSET(u->consts[k]));
}

/* the count of the cells of a cells constant, which follow it */
static inline const uint32_t *dgxt_unit_cells(const dgxt_unit_t *u, uint32_t k)
{
    return (const uint32_t *)(const void *)(u->base + DGXT_CONST_OFFSET(u->consts[k]));
}

_Static_assert(DGXT_CELL_INT == DGXT_INT && DGXT_CELL_FLOAT == DGXT_FLOAT, "a cell of a module has the kind of its value");

/*
 * Whether a cell of a module lies as a value does, so that the executor
 * passes the cells where they lie: on a chip of 32 bits, little-endian. On
 * a computer a value is of 16 bytes, and the cells are copied.
 */
#define DGXT_CELLS_IN_PLACE (sizeof(dgxt_value_t) == sizeof(dgxt_ucell_t) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)

/* the value PUSH_CONST pushes for a string or a list constant */
static inline __attribute__((always_inline)) dgxt_value_t dgxt_unit_value(const dgxt_unit_t *u, uint32_t k)
{
    return dgxt_unit_const_kind(u, k) == DGXT_CONST_LIST ? dgxt_value_ulist(dgxt_unit_list(u, k)) : dgxt_value_ustr(dgxt_unit_str(u, k));
}

static inline const uint8_t *dgxt_unit_code(const dgxt_unit_t *u, uint32_t block)
{
    return u->base + u->blocks[block].code;
}

/* the line of the file an address of a block's code comes from; 0 in a module without lines */
uint32_t dgxt_unit_line(const dgxt_unit_t *u, uint32_t block, uint32_t addr);

/* The locals a block's code may name: its own, or those of the frame it runs in. */
uint32_t dgxt_unit_frame_locals(const dgxt_unit_t *u, uint32_t block);

/*
 * Writes a listing of a module through put: procedures, then each block
 * with its kind, file, line, locals and stack, its instructions with their
 * addresses, lines, operands and constants as text, and its exception
 * ranges.
 */
typedef void (*dgxt_put_t)(void *arg, const char *text, size_t len);
void dgxt_unit_listing(const dgxt_unit_t *u, dgxt_put_t put, void *arg);

/*
 * ---- Tables of lines beside a module: unit_lines.c ----
 *
 * A module compiled without its tables of lines (DGXT_UNIT_NOLINES) gives
 * places in the module where an error would give lines (code.h). The
 * compiler writes the tables in a file of their own, a text, which turns
 * such a chain of calls back into the one with lines. Only the tools and
 * the tests take it, on a computer.
 *
 *   dgxt-lines 1 <bytes of the module>
 *   file <name> <path>                           the files of the module, numbered from 0
 *   block <code> <size> <kind> <line> <file> <parent> <name>
 *   line <addr> <delta>                          the table of lines of the block before
 *   base <start> <end> <delta>                   a range of it whose lines count from its own
 *
 * A string is its length, a colon and its bytes, "8:main.tcl", or - for
 * none; numbers are decimal but the offset of the code of a block, in hex
 * as places are. kind is script, proc, body or expr; parent the number of
 * a block, or -. The ranges of a block are its catch ranges and ranges of
 * scripts whose lines count from a line of their own (code.h), in their
 * order.
 */

/* the tables of lines dgxt_compile() tells of (dgxt_compile_opts_t::lines), gathered for dgxt_lines_write() */
typedef struct
{
    dgxt_mem_t  *m;
    uint32_t    *blocks; /* three for each block: its line, its first entry in entries, their count */
    uint32_t     nblocks, blocks_cap;
    dgxt_line_t *entries;
    uint32_t     nentries, entries_cap;
    char        *names; /* the names of the procedures, each after the other, which a module without lines may leave out */
    uint32_t     names_len, names_cap;
    uint32_t    *procs; /* two for each procedure: where its name begins in names, its length */
    uint32_t     nprocs, procs_cap;
    bool         failed; /* memory ran out */
} dgxt_lines_made_t;

/* the function to give the compiler as lines, with the gathering as lines_arg */
void dgxt_lines_made(void *made, uint32_t block, uint32_t line, const dgxt_line_t *entries, uint32_t n);
void dgxt_lines_made_free(dgxt_lines_made_t *made);

/* the name of each procedure dgxt_compile() tells of (dgxt_compile_opts_t::proc_name), gathered with the tables */
void dgxt_lines_proc_name(void *made, uint32_t proc, const char *name, size_t len);

/*
 * Writes the file of the tables of lines of a module compiled without them,
 * whose lines made gathered, through put: the files compiled, with the
 * path each was read from, NULL for none.
 */
void dgxt_lines_write(const dgxt_unit_t *u, const dgxt_lines_made_t *made, const dgxt_source_t *files, const char *const *paths, uint32_t nfiles,
                      dgxt_put_t put, void *arg);

/* A file of tables of lines, read; NULL with the reason in why when it is no such file or memory ran out. */
typedef struct dgxt_line_table dgxt_line_table_t;
dgxt_line_table_t             *dgxt_lines_read(dgxt_mem_t *m, const char *text, size_t len, char *why, size_t cap);
void                           dgxt_lines_free(dgxt_line_table_t *t);

/* A place turned into a line: the file of the module, the path it was read from ("" when not known), and its line. */
typedef void (*dgxt_place_t)(void *arg, const char *file, size_t flen, const char *path, size_t plen, uint32_t line);

/*
 * Copies text through put with each place of a module in it turned into
 * the line the module with lines would have given there: the chain of
 * calls the error would have had. A place is one in parentheses at the
 * start of a line: (procedure "mean" at 0x1c4) becomes (procedure "mean"
 * line 4), the line counted in its script as Tcl counts it, (file
 * "main.tcl" at 0x1c4) the line in the file, and ("after" script at 0x1c4)
 * ("after" script). The table of each place is the one of tables that has
 * code there, and with several, the one whose procedure or file the place
 * names. place, when given, is told of each place turned, in order, with
 * its line in its file. A place no table has is left as it is.
 */
void dgxt_lines_resolve(dgxt_line_table_t *const *tables, uint32_t n, const char *text, size_t len, dgxt_put_t put, void *arg, dgxt_place_t place,
                        void *place_arg);

/* ---- The executor: vm.c, cmd_core.c ------------------------------------ */

/*
 * Names of an interpreter. Its global variables and its commands are kept
 * in two tables by name. An entry never moves and is freed only with the
 * interpreter, so the link of a name of a module may point at it: a global
 * variable exists from its first use on, with no value while it is unset,
 * and a procedure defined again keeps its entry.
 */
typedef struct dgxt_entry
{
    struct dgxt_entry *next; /* in the chain of its bucket */
    const char        *name; /* NUL-terminated, kept after the record */
    uint32_t           len;
    uint32_t           hash;
} dgxt_entry_t;

/*
 * A global variable. Every write of a global variable goes through the
 * executor's one place for it, which looks at flags: a variable a program
 * watches from C, one a script traces, or one that lives in the memory of
 * the program, is told apart there.
 */
#define DGXT_VAR_WATCHED 1u  /* a program watches the variable: each write is reported */
#define DGXT_VAR_LINK    2u  /* upvar at the global level made it stand for another variable: its value is a link */
#define DGXT_VAR_CVAR    4u  /* it lives in the memory of the program: its value is DGXT_CVAR */
#define DGXT_VAR_TRACED  8u  /* trace add variable put traces on it: its writes and its unset are told to dgx_tcl_t::trace_ops */
#define DGXT_VAR_TRACING 16u /* its traces run now: its writes meanwhile run none */

typedef struct dgxt_var
{
    dgxt_entry_t entry;
    dgxt_value_t value; /* DGXT_NONE while unset */
    uint8_t      flags; /* any flag sends its writes the general way, which looks at each */
} dgxt_var_t;

/*
 * A command a module defines, by name: a procedure, or the command that
 * makes a struct it declares. An entry no definition has reached yet has
 * no module. The commands in C are not among them: they are found by name
 * in the tables of their sets, which lie in flash (dgxt_set_t).
 */
typedef enum
{
    DGXT_COMMAND_PROC,
    DGXT_COMMAND_STRUCT,
} dgxt_command_kind_t;

typedef struct dgxt_command
{
    dgxt_entry_t        entry;
    struct dgxt_module *mod;  /* the module that defines it */
    uint16_t            proc; /* PROC: the procedure; STRUCT: the list constant of its type */
    uint8_t             kind;
    uint8_t             dotted; /* STRUCT: dgxt_struct_t::dotted of its structures */
} dgxt_command_t;

/* whether a command entry has been defined, by a module */
static inline bool dgxt_command_defined(const dgxt_command_t *c)
{
    return c->mod != NULL;
}

/*
 * A command in C a module calls by a name with a signature: its
 * description and the ctx of its set. A module keeps one for each such
 * name, the link of the name pointing to it.
 */
typedef struct dgxt_native
{
    const dgx_tcl_command_t *desc;
    void                    *ctx;
} dgxt_native_t;

/*
 * What a module compiled while the scripts run was compiled as (eval.c):
 * none for one the program gave.
 */
typedef enum
{
    DGXT_MADE_NONE,    /* loaded by dgx_tcl_load() */
    DGXT_MADE_PROGRAM, /* compiled by dgx_tcl_compile(): the scripts of the program, kept until the interpreter ends */
    DGXT_MADE_LINE,    /* a command of a console, freed once it has run, unless it defines something */
    DGXT_MADE_GLOBAL,  /* a body run at the global level: eval, or a command that takes scripts named when it runs */
    DGXT_MADE_NAMED,   /* the same in the frame of a procedure, its variables found by their names */
    DGXT_MADE_LATER,   /* a script for later, at the global level: after with a text made when it runs */
} dgxt_made_t;

/*
 * With GLOBAL or NAMED, to the compiler on the chip: the text is a command
 * that takes scripts, named when it ran, written as the list of its words,
 * which Tcl runs uncompiled (dgxt_compile_opts_t::uncompiled).
 */
#define DGXT_MADE_COMMAND 0x80u

/*
 * With GLOBAL or NAMED, to the compiler on the chip: the text is the script
 * of uplevel, whose module names its file "uplevel" where that of eval
 * names it "eval", for an error that is told with the place it began at.
 */
#define DGXT_MADE_UPLEVEL 0x40u

/* A module loaded into an interpreter, with the links of its names and the commands in C it calls. */
typedef struct dgxt_module
{
    struct dgxt_module *next;
    dgxt_unit_t         unit;
    dgxt_native_t      *natives;
    uint32_t            nnatives;
    /* PUSH_HEAP: a string of the interpreter for each string and list constant; NULL when its code has no such instruction */
    dgxt_value_t *heap;
    /*
     * A module compiled while the scripts run: its bytes, in the memory of
     * the interpreter, NULL for one the program gave; the hash of its text,
     * by which it is found again; the last of the uses of such modules it
     * had; the frames of bodies that run its code now; and what holds it:
     * the procedures it defined that are defined so still, the timers of
     * after whose script is its code, the contexts whose scripts are its
     * code, and one that ended with an error placed in it (dgxt_hold()).
     * A transient one makes every value it pushes in the memory of the
     * interpreter (PUSH_HEAP, DGXT_PROC_HEAP): it goes when nothing holds
     * it, its code runs in no frame and is on no stack, and others have
     * been used since (eval.c). One that defines a struct, whose
     * structures keep their type in it, or whose code a command in C got,
     * which may keep it, is not transient: it stays until the interpreter
     * ends.
     */
    uint8_t *bytes;
    uint32_t hash, turn, runs, holds;
    uint8_t  made; /* dgxt_made_t */
    bool     transient;
    bool     command; /* DGXT_MADE_COMMAND: the text of a command that takes scripts, which its block 0 is */
    uint16_t number;  /* in the order of loading, which a dgx_tcl_proc_t names; DGXT_NONE16 for a transient one */
} dgxt_module_t;

/* the id of the dgx_tcl_proc_t of procedure proc of md: 0 for a module without a number, a transient one */
uint32_t dgxt_proc_id(const dgxt_module_t *md, uint32_t proc);

/*
 * The procedure a word of the kind proc names, given to a command in C of
 * the context x, the id of its dgx_tcl_proc_t in *id: the number of a name
 * of the module of the code that called the command, from INVOKE_C, linked
 * by the name, -1 for none; or a text, the empty one for none. Either is
 * the procedure a call of the name finds now; the error of one that is no
 * procedure, or of one with no number.
 */
int32_t dgxt_proc_word(struct dgxt_ctx *x, dgxt_value_t v, uint32_t *id, dgxt_value_t *out);

/* the module of a number, NULL when none has it: for the number of id 0 too, which wraps past them all */
static inline dgxt_module_t *dgxt_module_numbered(dgx_tcl_t *tcl, uint32_t number)
{
    return number < tcl->numbered ? tcl->by_number[number] : NULL;
}

/* a module compiled while the scripts run is held: a procedure it defined, a timer, a context (dgxt_module_t) */
static inline void dgxt_hold(dgxt_module_t *md)
{
    if (md->made) md->holds++;
}

/* and let go: one transient that nothing holds and whose code runs in no frame may go, the compiler on the chip says when */
void dgxt_release(dgx_tcl_t *tcl, dgxt_module_t *md);

/* the code of a module is given to a command in C, which may keep it: the module stays until the interpreter ends */
static inline void dgxt_pin(dgxt_module_t *md)
{
    md->transient = false;
}

/* whether a module is in use where nothing counts it: a frame that runs its code, or a value on a stack that points into it */
bool dgxt_module_in_use(dgx_tcl_t *tcl, const dgxt_module_t *md);

/*
 * A context is a script that runs: a stack of cells of a fixed size, given
 * when it starts, holding its frames. A frame is the locals of a procedure,
 * a header, then the values of its code:
 *
 *     result: [the name of the command, INVOKE_DYN only]
 *     locals: the words of the call become the parameters where they lie,
 *             then the other locals of the block
 *     copies: [DGXT_PROC_KEEP: a copy of each parameter as the call set it]
 *     header: DGXT_FRAME_CELLS cells of kind DGXT_FRAME
 *             the stack of the block: its values, at most block->stack
 *
 * The frame of a script at the global level has no locals. Frames are
 * linked through prev; the executor runs the top one and keeps no state of
 * a script on the stack of C, so a context can stop after any instruction
 * and go on later. The header is made of cells, as the rest of the stack,
 * so every cell is read as a value, and dropping cells drops nothing of a
 * header:
 *
 *     h[0]  aux8 how many parameters its procedure has, aux16 the block,
 *           mod the module
 *     h[1]  aux16 where it goes on while another frame runs, after the
 *           call it made; i the cell of the header of the frame below
 *           (DGXT_NO_FRAME at the bottom) in bits 0-15, the cell of its
 *           first local in bits 16-31; aux8 the kind of frame in bit 7,
 *           and in bits 0-6 the instruction that called the procedure,
 *           for the chain of calls of an error to name it as the call did
 *     h[2]  aux16 the cell its result goes to when it ends; late the
 *           records kept with it (dgxt_late_t); aux8 how many of its
 *           parameters before args the call gave, for info level
 *
 * A command in C that asks for something, a wait or a body to run, has a
 * frame until it ends: its words where the call left them, laid out by its
 * description, then a header of DGXT_NATIVE_CELLS cells, with no code of
 * its own:
 *
 *     h[0]  obj the description of the command (dgx_tcl_command_t)
 *     h[1]  as above: the frame below, the cell of its first word, the kind
 *     h[2]  as above: the cell its result goes to
 *     h[3]  aux16 the number of its next entry, word its word of state
 *     h[4]  obj the ctx of its set
 *
 * A body or an expression that a command in C asked to run has a frame
 * above that of the command, with the header of a procedure and the code
 * of its block, but no locals of its own: the cell of its first local is
 * that of the frame whose variables it shares, the owner, a procedure or
 * the script at the bottom (var_frame() in vm.c finds it). When it ends,
 * the command is called again with its code and result.
 *
 * The script of uplevel is such a body, of a command of the interpreter,
 * and its owner the frame of the level uplevel names, which may lie any
 * number of frames below. Its code finds its variables by their names and
 * names no local by its slot (DGXT_BLOCK_NAMED), so its header keeps the
 * cell of the header of the owner where another body has the cell of its
 * first local, and says so in the bits of h[1] that tell how a procedure
 * was called.
 */
typedef enum
{
    DGXT_FRAME_SCRIPT, /* a script at the global level, at the bottom of the context */
    DGXT_FRAME_PROC,   /* a procedure */
    DGXT_FRAME_NATIVE, /* a command in C */
    DGXT_FRAME_BODY,   /* a body or an expression a command in C runs, in the variables of its caller; the script of uplevel */
} dgxt_frame_kind_t;

#define DGXT_FRAME_CELLS  3u
#define DGXT_NATIVE_CELLS 5u
#define DGXT_NO_FRAME     0xffffu

/*
 * A record kept with a frame until it ends, in a list from its header: a
 * local a procedure made at run time for a name its block does not have,
 * set $name 1; the record of a link to a field (DGXT_FIELD), whose name is
 * the field; the words a procedure was called with, kept before
 * anything changes one of its parameters (DGXT_LATE_WORDS, value a list
 * of the parameters as the call set them); or the command tailcall left for
 * the procedure to call in its place when it ends normally (DGXT_LATE_TAIL,
 * value the list of its words, the name first), which with the frame of a
 * command in C that tailcall called and that asked for something are the
 * words of that call, for the chain of an error of the command; its value
 * is instead an integer, the id of a dgx_tcl_proc_t, for a procedure a
 * command in C asked to jump to (dgx_tcl_jump()), called with no words. A
 * global variable that stands for a field owns its record, which is in no
 * list.
 */
#define DGXT_LATE_LOCAL 0u
#define DGXT_LATE_FIELD 1u
#define DGXT_LATE_WORDS 2u
#define DGXT_LATE_TAIL  3u
/*
 * The object the frame of its constructor makes, a reference in value: the
 * result of the frame when it ends normally, and destroyed when it ends
 * with an exception (OBJ_NEW, code.h). And the object the frame of its
 * destructor destroys, however it ends.
 */
#define DGXT_LATE_MAKE 4u
#define DGXT_LATE_KILL 5u

typedef struct dgxt_late
{
    struct dgxt_late *next;
    dgxt_value_t      value;
    uint32_t          len;
    uint8_t           kind; /* DGXT_LATE_* */
    char              name[];
} dgxt_late_t;

/*
 * The -errorcode of an error the interpreter raises itself, as Tcl 8.6
 * gives it, kept with the error in the context until a catch takes it: a
 * kind, and for some kinds a detail.
 */
typedef enum
{
    DGXT_EC_NONE,          /* NONE */
    DGXT_EC_CUSTOM,        /* the detail as it is: the errorCode of error */
    DGXT_EC_DIVZERO,       /* ARITH DIVZERO {divide by zero} */
    DGXT_EC_DOMAIN,        /* ARITH DOMAIN detail */
    DGXT_EC_IOVERFLOW,     /* ARITH IOVERFLOW {integer overflow}, an error Tcl does not have */
    DGXT_EC_VARNAME,       /* TCL LOOKUP VARNAME detail */
    DGXT_EC_COMMAND,       /* TCL LOOKUP COMMAND detail */
    DGXT_EC_CHANNEL,       /* TCL LOOKUP CHANNEL detail */
    DGXT_EC_SUBCOMMAND,    /* TCL LOOKUP SUBCOMMAND detail */
    DGXT_EC_WRONGARGS,     /* TCL WRONGARGS */
    DGXT_EC_NUMBER,        /* TCL VALUE NUMBER */
    DGXT_EC_INTEGER,       /* TCL VALUE INTEGER */
    DGXT_EC_INDEX,         /* TCL VALUE INDEX */
    DGXT_EC_NAN,           /* TCL VALUE DOUBLE NAN */
    DGXT_EC_LIST_BRACE,    /* TCL VALUE LIST BRACE */
    DGXT_EC_LIST_QUOTE,    /* TCL VALUE LIST QUOTE */
    DGXT_EC_LIST_JUNK,     /* TCL VALUE LIST JUNK */
    DGXT_EC_UPVAR_EXISTS,  /* TCL UPVAR EXISTS */
    DGXT_EC_STACK,         /* TCL LIMIT STACK */
    DGXT_EC_UNEXPECTED,    /* TCL RESULT UNEXPECTED */
    DGXT_EC_ILLEGAL_CODE,  /* TCL RESULT ILLEGAL_CODE */
    DGXT_EC_ILLEGAL_LEVEL, /* TCL RESULT ILLEGAL_LEVEL */
    DGXT_EC_ILLEGAL_OPTS,  /* TCL RESULT ILLEGAL_OPTIONS */
    DGXT_EC_ILLEGAL_ECODE, /* TCL RESULT ILLEGAL_ERRORCODE */
    DGXT_EC_NONLIST_STACK, /* TCL RESULT NONLIST_ERRORSTACK */
    DGXT_EC_ODD_STACK,     /* TCL RESULT ODDSIZEDLIST_ERRORSTACK */
    DGXT_EC_LEVEL,         /* TCL LOOKUP LEVEL detail */
    DGXT_EC_STACK_LEVEL,   /* TCL LOOKUP STACK_LEVEL detail */
    DGXT_EC_UPVAR_SELF,    /* TCL UPVAR SELF */
    DGXT_EC_UPVAR_ELEMENT, /* TCL UPVAR LOCAL_ELEMENT */
    DGXT_EC_UPVAR_INVERTED, /* TCL UPVAR INVERTED */
    DGXT_EC_PROCEDURE,     /* TCL LOOKUP PROCEDURE detail */
    DGXT_EC_ARGUMENT,      /* TCL LOOKUP ARGUMENT detail */
    DGXT_EC_OPTION,        /* TCL LOOKUP INDEX option detail */
    DGXT_EC_SWITCH_DOUBLE, /* TCL OPERATION SWITCH DOUBLEOPT */
    DGXT_EC_SWITCH_BADARM, /* TCL OPERATION SWITCH BADARM */
    DGXT_EC_SWITCH_NOVAR,  /* TCL OPERATION SWITCH NOVAR */
    DGXT_EC_SWITCH_MODE,   /* TCL OPERATION SWITCH MODERESTRICTION */
    DGXT_EC_BAD_ARGUMENT,  /* TCL LOOKUP INDEX argument detail */
    DGXT_EC_ARG_MISSING,   /* TCL ARGUMENT MISSING */
    DGXT_EC_LOOKUP_INDEX,  /* TCL LOOKUP INDEX, then the words of the detail, a list: the name of the word of an enum and the text */
    DGXT_EC_DICT,          /* TCL VALUE DICTIONARY: a value that reads as no dictionary */
    DGXT_EC_DICT_BRACE,    /* TCL VALUE DICTIONARY BRACE */
    DGXT_EC_DICT_QUOTE,    /* TCL VALUE DICTIONARY QUOTE */
    DGXT_EC_DICT_JUNK,     /* TCL VALUE DICTIONARY JUNK */
    DGXT_EC_DICT_KEY,      /* TCL LOOKUP DICT key: a key a dictionary does not have */
    DGXT_EC_UPVAR_TRACED,  /* TCL UPVAR TRACED: upvar to a variable a program watches */
    DGXT_EC_REFERENCE,     /* TCL LOOKUP REFERENCE detail: a reference that leads to no object of its kind */
    DGXT_EC_REF_VALUE,     /* TCL VALUE REFERENCE: a text that is no reference, or one to an object of another kind */
    DGXT_EC_REF_EXISTS,    /* TCL OPERATION REFERENCE EXISTS: a name another reference has */
    DGXT_EC_REF_LENT,      /* TCL OPERATION REFERENCE LENT: an object the program lent, which a script cannot destroy */
    DGXT_EC_TAILCALL,      /* TCL TAILCALL ILLEGAL: tailcall where no procedure runs */
    DGXT_EC_RENAME_EXISTS, /* TCL OPERATION RENAME TARGET_EXISTS: rename to the name of a command there is */
    DGXT_EC_METHOD,        /* TCL LOOKUP METHOD detail: a method an object has not */
    DGXT_EC_STILLBORN,     /* TCL OO STILLBORN: an object destroyed in its constructor */
    DGXT_EC_CLASS,         /* TCL LOOKUP INDEX class detail: a class string is does not have */
    DGXT_EC_HANDLER,       /* TCL LOOKUP INDEX {handler type} detail: a handler of try that is no on, trap or finally */
} dgxt_ecode_t;

typedef enum
{
    DGXT_CTX_READY,  /* it runs when its turn comes */
    DGXT_CTX_DONE,   /* it has ended: code and result say how */
    DGXT_CTX_WAIT,   /* it waits: for a time, an event, or either (wait) */
    DGXT_CTX_PAUSED, /* a working context of a light one: a command paused it, its record written (light.c) */
    DGXT_CTX_TRACE,  /* an instruction or a core command wrote a variable with traces, which run when it has ended (trace_ops) */
} dgxt_ctx_state_t;

/* A time of the interpreter: milliseconds, compared by their difference, and the microseconds past them, below 1000. */
typedef struct
{
    uint32_t ms;
    uint16_t us;
} dgxt_time_t;

/* What a context waits for, DGXT_CTX_WAIT: bits of dgxt_ctx_t::wait. */
#define DGXT_WAIT_TIME  1u /* the time due */
#define DGXT_WAIT_EVENT 2u /* the event `event` */

/* Who started a context, which the chain of calls of an error that ends it tells. */
/*
 * What the line of an error is, in the chain of calls and its -errorline:
 * a line of its script; in a module without lines (DGXT_UNIT_NOLINES) the
 * place of the instruction in the module, the offset of the code of its
 * block plus its address, which the chain gives as "at 0x1c4"; or, in one
 * the compiler on the chip made without lines, nothing, the chain giving
 * no place, and -errorline 0.
 */
typedef enum
{
    DGXT_ELINE_LINE,
    DGXT_ELINE_PLACE,
    DGXT_ELINE_NONE,
} dgxt_eline_t;

typedef enum
{
    DGXT_ORIGIN_MODULE,  /* dgx_tcl_start(): the scripts of the files of a module */
    DGXT_ORIGIN_AFTER,   /* the script of after, when its time came */
    DGXT_ORIGIN_HANDLER, /* the handler of an event */
    DGXT_ORIGIN_LIGHT,   /* a working context, which runs light contexts (light.c) */
    DGXT_ORIGIN_TRACE,   /* the traces of writes the program made outside a script (trace_ops) */
    DGXT_ORIGIN_METHOD,  /* a method C called on an object, dgx_tcl_method_start() or a message of the ring: the list of its call */
} dgxt_origin_t;

typedef struct dgxt_ctx
{
    struct dgxt_ctx *next;
    dgx_tcl_t       *tcl;
    dgxt_module_t   *mod;    /* whose scripts it runs, one after another */
    uint16_t         script; /* the one running */
    uint16_t         end;    /* the block after the last one it runs */
    uint8_t          state;  /* dgxt_ctx_state_t */
    uint8_t          origin; /* dgxt_origin_t */
    uint8_t          wait;   /* DGXT_WAIT_*, while it waits */
    bool             kept;   /* its owner frees it when it ends: dgx_tcl_step() only takes it out of the list */
    bool             timed;  /* it has had a deadline, last_due */
    bool             expired; /* the wait it woke from ended by its time rather than by its event */
    bool             paused_void; /* a light context paused in a call of a command in C whose result is not used */
    uint8_t          fvoid;       /* DGXT_CTX_TRACE: 0 its result lies on the stack, else how it does not (vm.c) */

    /* the wait: until due, for event; when it ends, the value of the event, 0 when the time ran out */
    uint32_t due, last_due, event;
    int32_t  value;
    uint16_t due_us, last_us; /* the microseconds of due and of last_due */

    /* DGXT_ORIGIN_HANDLER: the event it serves, which starts no other context while this one runs */
    uint32_t serves;

    /* DONE: DGX_TCL_OK and the result, or DGX_TCL_ERROR and the message */
    int32_t      code;
    dgxt_value_t result;

    /* a body or an expression a command in C asked for has ended so: what its next entry is told; none in bresult else */
    int32_t      bcode;
    dgxt_value_t bresult;

    /*
     * The place an error being raised began, the instruction that raised
     * it: its file and line. An error try raises again is at the place it
     * began, given as the name of its file and its line (err_file); eplace:
     * the place of the error about to be raised is given so.
     */
    dgxt_module_t     *err_mod;
    uint16_t           err_block, err_addr;
    const dgxt_ustr_t *err_file;
    uint32_t           err_fline;
    bool               eplace;
    bool               ereplace; /* an error leaves code compiled while the scripts run: it is placed at the command that ran it */
    bool               taken;    /* a variable read by dgxt_var_take() has given its value up */

    /* a return being raised: the code its procedure ends with, and the procedures it ends */
    int32_t  ret_code;
    uint32_t ret_level;

    /* the -errorcode of the error being raised: set where it is raised, none when not set there */
    uint8_t      ecode; /* dgxt_ecode_t */
    bool         ecode_set;
    dgxt_value_t edetail;

    /*
     * The exception being raised, as Tcl's interpreter keeps it. ropts: the
     * options return, error or throw gave it, without -code and -level, a
     * dictionary, or none. einfo: the chain of calls of an error, Tcl's
     * errorInfo, none until something is added to it, the message standing
     * for it until then. eline: Tcl's errorLine, the line of the place the
     * error was last at, counted in its script; a place already given
     * (elogged) keeps it. emode says what eline is: a line, or in a module
     * without lines the place in the module, or nothing known. eraised:
     * return, error or throw set ropts, einfo, elogged and the code for the
     * exception they raise, which a raise of anything else clears.
     */
    dgxt_value_t ropts;
    dgxt_value_t einfo;
    int32_t      eline;
    uint8_t      emode; /* dgxt_eline_t */
    bool         elogged, eraised;
    bool         ekeep; /* the command that raises the error began its chain, which the place it is raised at goes on with */
    bool         ecut;  /* memory ran out while the chain grew: it stays as it is */
    bool         eheld; /* it ended with an error placed in a module compiled while the scripts run, which it holds (dgxt_hold()) */
    bool         lingers; /* the values of an exception, of a catch or of the options of a return may lie in it, below */
    bool         etry;    /* try at the top level of a script raised the error again with its chain, and no command was quoted since */

    /*
     * The last exception a catch took, for OPTIONS: its code as a catch
     * gives it, -code, -level, -errorline; the options given to it; its
     * -errorcode and -errorinfo when it has them, the latter its chain or its
     * message.
     */
    int32_t            opt_completion, opt_code;
    uint32_t           opt_level;
    int32_t            opt_line;
    const dgxt_ustr_t *opt_file; /* an error: the file of the place it began, NULL when not known */
    uint32_t           opt_fline;
    dgxt_value_t       opt_ropts;
    dgxt_value_t       opt_info;
    uint8_t            opt_ecode;
    bool               opt_has_ecode, opt_has_info;
    dgxt_value_t       opt_edetail;

    /* the registers while it does not run */
    uint32_t sp;    /* the first free cell */
    uint16_t frame; /* the header of the frame on top */
    uint16_t at;    /* the instruction of the frame on top that raised */

    /*
     * A working context: the light context it runs, NULL in any other;
     * the owner its commands are told of; the module and the number of
     * the procedure at its bottom, which a tailcall or a jump changes.
     */
    dgx_tcl_light_t *light;
    void            *owner;
    dgxt_module_t   *lmod;
    uint16_t         lproc;
    /*
     * The class of the object whose methods the working context runs, the
     * owner, as the program gave it: its module, NULL for none, and its
     * number there. The class of a frame of a method is this one: a method
     * runs only for the owner (DGXT_NAME_SLOT, class_slot() of vm.c).
     */
    uint16_t       cls;
    dgxt_module_t *cmod;

    uint32_t     ncells;
    dgxt_value_t cells[];
} dgxt_ctx_t;

/* A context that runs the scripts of a module one after another, with a stack of ncells cells; NULL without memory. */
dgxt_ctx_t *dgxt_ctx_new(dgx_tcl_t *tcl, dgxt_module_t *mod, uint32_t ncells);

/*
 * A context that runs a script at the global level: a block of code of a
 * module (DGXT_CODE, a DGXT_BLOCK_SCRIPT), or a list, run as one command
 * whose name is its first element, as Tcl runs a list. NULL without memory.
 */
dgxt_ctx_t *dgxt_ctx_new_script(dgx_tcl_t *tcl, dgxt_value_t script, uint32_t ncells);

/*
 * Runs a context until it ends, pauses, or *steps steps have run; *steps is
 * lowered by those that ran. A step is a jump back, a call of a command or
 * a procedure, or an exception raised: between two steps the code only
 * goes forward.
 */
void dgxt_ctx_run(dgxt_ctx_t *x, uint32_t *steps);

/*
 * Frees a context and every value it holds. A command in C that waits in it
 * is called a last time, with the entry DGXT_ENTRY_CANCEL, to let go of
 * what it holds.
 */
void dgxt_ctx_free(dgxt_ctx_t *x);

/* Puts a context last in the list of those that run. */
void dgxt_ctx_add(dgx_tcl_t *tcl, dgxt_ctx_t *x);

/*
 * ---- Light contexts: light.c, their frames in vm.c ----
 *
 * A light context runs on a working context of the interpreter, one for
 * each level of light contexts run one inside another (dgx_tcl_t::works),
 * which is ended (DGXT_CTX_DONE) and holds nothing while none runs on it.
 * At its bottom lies the frame of a script, DGXT_LIGHT_BOTTOM, and above it
 * the frame of the procedure the light context runs. A procedure called
 * from C (dgx_tcl_proc_call()) runs on such a level too, as a light context
 * whose record is the one of DGXT_LIGHT_SYNC, which only working contexts
 * read: the frame under it lies at DGXT_SYNC_BOTTOM, a cell above, so the
 * checks of the bottom of a light context never take it for one, and a
 * pause there is an error before anything is written.
 */
#define DGXT_LIGHT_BOTTOM 0u
#define DGXT_SYNC_BOTTOM  1u

/* what a light context does, dgx_tcl_light_t::state */
#define DGXT_LIGHT_ENDED       0u /* it runs again only from dgx_tcl_light_enter() */
#define DGXT_LIGHT_START       1u /* at the start of its procedure */
#define DGXT_LIGHT_PAUSED      2u /* a command paused it: it goes on at pc, the result of that command the empty string */
#define DGXT_LIGHT_SYNC        3u /* the record of every procedure called from C: it runs to its end */
#define DGXT_LIGHT_PAUSED_VOID 4u /* as PAUSED in a call whose result is not used (INVOKE_C_V and the others .V): none put */

/* what a cell of a light context holds, the byte of its kind */
typedef enum
{
    DGXT_LCELL_NONE,  /* no value */
    DGXT_LCELL_EMPTY, /* the empty string */
    DGXT_LCELL_INT,   /* an integer */
    DGXT_LCELL_FLOAT, /* the bits of a float */
    DGXT_LCELL_USTR,  /* a string of the module of the procedure: its offset there */
    DGXT_LCELL_ULIST, /* a list of the module of the procedure: its offset there */
} dgxt_lcell_t;

/* the cells of a light context, which follow its record, and the bytes of their kinds after them */
static inline uint32_t *dgxt_light_cells(dgx_tcl_light_t *l)
{
    return (uint32_t *)(void *)(l + 1);
}

static inline uint8_t *dgxt_light_kinds(dgx_tcl_light_t *l)
{
    return (uint8_t *)(dgxt_light_cells(l) + l->cells);
}

/* the cells of the working stack procedure proc of u takes at the bottom of a light context: the frame under it, its name, locals, frame and stack */
static inline uint32_t dgxt_light_room(const dgxt_unit_t *u, uint32_t proc)
{
    const dgxt_block_t *b = dgxt_unit_proc(u, proc);
    return 2u * DGXT_FRAME_CELLS + 1u + b->nlocals + b->stack;
}

/*
 * The frames of the light context x->light on its working context x, ended
 * before: the procedure of the record, of module md, and its locals from
 * the cells, where it goes on; paused (state DGXT_LIGHT_PAUSED), the empty
 * result of the command that paused it, which a call whose result is not
 * used has none of (DGXT_LIGHT_PAUSED_VOID). false when the checks a
 * record passes cheaply find it spoiled: a cell of a string or a list that names none of the module, a
 * place to go on at after no call of a command, or at the start a place
 * other than 0, more locals than cells, a stack too small for the
 * procedure. A record the interpreter did not write may pass them: the
 * program checks one it reads back with dgx_tcl_light_check().
 */
bool dgxt_light_begin(dgxt_ctx_t *x, dgxt_module_t *md, uint8_t state);

/* Whether a cell of a light context of a procedure of u holds what a pause writes: a kind of dgxt_lcell_t, and for a string or a list one of u. */
bool dgxt_light_cell_good(const dgxt_unit_t *u, uint8_t kind, uint32_t cell);

/*
 * The working context x after its light context paused: ended, as its
 * frames hold no value that owns memory then, and the values of the last
 * exception a catch took let go, as the level holds nothing between runs.
 */
void dgxt_light_rest(dgxt_ctx_t *x);

/*
 * The steps ran out in the working context x: it ends with the error that
 * says so, the chain of calls of where it was, the place the procedure at
 * the bottom when no frame above gives one; true. When only the DONE of the
 * runner was left, the procedure having ended, it ends with its result
 * instead, as nothing ran out: false.
 */
bool dgxt_light_spent(dgxt_ctx_t *x, uint32_t steps);

/* The values of the last exception, and of the options of a return, that x still holds once it pauses or ends well: let go. */
void dgxt_ctx_lingering_go(dgxt_ctx_t *x);

/* the error of a wait in a working context, which its owner runs: in a light context, or in a procedure called from C */
static inline const char *dgxt_no_wait_text(const dgxt_ctx_t *x)
{
    return x->light->state == DGXT_LIGHT_SYNC ? "a procedure called from C cannot wait: it runs to its end"
                                              : "a light context cannot wait: its owner runs it";
}

/*
 * Procedure proc of md called with the n numbers of words on the working
 * context x, ended before, whose light is the record of DGXT_LIGHT_SYNC:
 * the frame under it, its name and its words, and its frame on top, to run
 * from its start; or, when the call cannot be made, the context ended with
 * the error, as an error at the call of the procedure is.
 */
void dgxt_sync_begin(dgxt_ctx_t *x, dgxt_module_t *md, uint32_t proc, const dgx_tcl_number_t *words, uint32_t n);

/* A context lets go of all it holds and ends, its memory kept: a working context, for the next light context. */
void dgxt_ctx_clear(dgxt_ctx_t *x);

/* The record of the first entries of commands in C at rest, as no command runs. */
void dgxt_first_rest(dgx_tcl_t *tcl);

/*
 * What the executor does for light contexts and for jumps, which only the
 * calls of light.c lead to: one of them sets dgx_tcl_t::light_ops, and a
 * firmware that calls none of them leaves all of it out.
 */
typedef struct dgxt_light_ops
{
    /*
     * What the first entry of a command with the n words from cell words,
     * its result to go to cell result, called from code that goes on at at,
     * asked: a pause, DGXT_PAUSED; a jump at once, DGXT_FRAMED; or 0, and in
     * *code and call->out how the command ends. The request is taken out of
     * the record of the first entry either way.
     */
    int32_t (*ask)(dgxt_ctx_t *x, dgx_tcl_call_t *call, uint32_t words, uint32_t n, uint32_t result, uint32_t at, int32_t *code);
    /* the same of a later entry of the command of frame h: the code it ends with, call->out its value */
    int32_t (*later)(dgxt_ctx_t *x, dgx_tcl_call_t *call, const dgxt_value_t *h);
    /* the jump to the procedure of id that waited for the procedure of the frame on top to end */
    int32_t (*tail_jump)(dgxt_ctx_t *x, uint32_t id, dgxt_value_t *out);
    /* procedure proc of mod is to run at the bottom of the light context: DGX_TCL_OK, the record to name it, or the error */
    int32_t (*bottom)(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t proc, dgxt_value_t *out);
    /* the same of a tailcall from the procedure at the bottom: true when it does not fit, its error raised at the tailcall */
    bool (*tail_fails)(dgxt_ctx_t *x, dgxt_module_t *mod, uint32_t proc);
    /* the place of an error under the procedure at the bottom, where nothing called it: that procedure, the line its text begins on */
    void (*place)(dgxt_ctx_t *x);
    /*
     * The jump to the procedure of id of a command whose words end at cell
     * top, called from code that goes on at at, done in place when it can
     * be, as a fast tailcall: true then, the frame of the procedure on top;
     * false for the long way of ask.
     */
    bool (*jump)(dgxt_ctx_t *x, uint32_t id, uint32_t top, uint32_t at);
} dgxt_light_ops_t;

extern const dgxt_light_ops_t dgxt_light_ops;

/*
 * Traces of variables, trace add, remove and info variable (vm.c): only
 * trace add sets dgx_tcl_t::trace_ops, and a firmware whose scripts do not
 * call trace leaves all of it out. A trace is on a global variable, which
 * carries DGXT_VAR_TRACED, so its writes go the general way, which tells
 * written() of them; dgx_tcl_t::trace_fire keeps the writes until their
 * traces run, after the instruction or the command that wrote. One that
 * wrote in a script makes its context DGXT_CTX_TRACE, which the executor
 * looks at where it already looks at the state of the context, and go()
 * runs them in frames of their own; a command in C that wrote is followed
 * by go() when it ends.
 */
#define DGXT_TRACE_ARRAY 1u
#define DGXT_TRACE_READ  2u
#define DGXT_TRACE_WRITE 4u
#define DGXT_TRACE_UNSET 8u

/* the name of a variable as a command named it (vm.c) */
struct dgxt_vname;

typedef struct dgxt_trace_ops
{
    /*
     * A variable with traces, g, was written in context x, or unset: how
     * is DGXT_TRACE_WRITE or DGXT_TRACE_UNSET, with DGXT_VAR_ASIDE when the
     * value is not the result of the command. The command named it nm, and
     * wrote the field field of flen bytes, NULL for the whole variable.
     */
    void (*written)(dgxt_ctx_t *x, dgxt_var_t *g, const struct dgxt_vname *nm, const char *field, size_t flen, uint8_t how);
    /*
     * The instruction or the command of the frame on top has ended with
     * code, its result on top of the stack as x->fvoid says: the traces of
     * its writes run, in frames put on top, DGX_TCL_OK; else the error of
     * the command, in *out. An exception it ended with, code above 0, runs
     * none, and is returned.
     */
    int32_t (*go)(dgxt_ctx_t *x, int32_t code, dgxt_value_t *out);
    /* an exception is raised in the frame on top: the writes its command made run no traces */
    void (*cut)(dgxt_ctx_t *x);
    /* the context ends: the writes whose traces never ran */
    void (*drop)(dgxt_ctx_t *x);
    /* the interpreter ends: its traces */
    void (*free)(dgx_tcl_t *tcl);
} dgxt_trace_ops_t;

/* The file and the line where the error a context ended with began: false when not known. */
bool dgxt_ctx_place(const dgxt_ctx_t *x, dgxt_text_t *file, uint32_t *line);

/* A module loaded into the interpreter: the record dgx_tcl_load() makes. */
static inline dgxt_module_t *dgxt_module_of(const dgx_tcl_unit_t *unit)
{
    return unit->module;
}

/* The module of a unit loaded by this interpreter in its present life; NULL for one never loaded, of a life that ended, or of another. */
static inline dgxt_module_t *dgxt_unit_module(const dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit)
{
    return unit->life == tcl->life ? unit->module : NULL;
}

/* The procedure or command of a name, a leading :: removed; NULL when there is none. */
dgxt_command_t *dgxt_command_find(dgx_tcl_t *tcl, const char *name, size_t len);

/*
 * The entry of a command of a name, made when new, for a definition to fill
 * in: a new name drops the links of command names of every module, as a
 * call may now find it. NULL without memory.
 */
dgxt_command_t *dgxt_command_make(dgx_tcl_t *tcl, const char *name, size_t len);

/*
 * The core commands at run time, dgxt_core_fns[] by dgxt_core_t, and the
 * sets of commands in C dgx_tcl_init() adds: what the build keeps of them.
 */
#include "dgx_tcl_build.h"

/* What cmd_core.c takes from vm.c. */

/* An operation on a variable named at run time, as the form .s does it: vals are its values, flags those of UNSET. */
int32_t dgxt_var_named(dgxt_ctx_t *x, dgxt_var_op_t op, dgxt_value_t name, dgxt_value_t *vals, uint32_t n, uint8_t flags, dgxt_value_t *out);

/*
 * A flag of dgxt_var_named() for a write the watches of the variable are
 * not told of: a command that takes the value out of a variable for a
 * while, to change it in place, and gives it back.
 */
#define DGXT_VAR_QUIET 0x80u

/*
 * A flag of dgxt_var_named() for a write whose value is not the result of
 * the command that writes, as lassign and scan give another: the result
 * stays as it is when the traces of the variable have run.
 */
#define DGXT_VAR_ASIDE 0x20u

/*
 * LOAD or LOAD_LIST of a variable named at run time that takes the value
 * out of the variable with its reference, so that a value only the
 * variable held has one reference while a command changes it in place:
 * *taken true, and the variable has none until it is written again. The
 * command writes the new value, or gives the old one back with
 * DGXT_VAR_QUIET on an error, before any script runs. A field is taken out
 * of a structure that the variable alone holds, which is copied first when
 * others hold it too. A variable in the memory of the program keeps its
 * value, the one read being made for the command: *taken false, and nothing
 * is to be given back.
 */
int32_t dgxt_var_take(dgxt_ctx_t *x, dgxt_var_op_t op, dgxt_value_t name, bool *taken, dgxt_value_t *out);

/*
 * The cell of a variable named at run time that a command may change
 * itself, before any script runs: one that has a value, is no field, lies
 * in no memory of the program, and that nobody watches or traces. NULL for
 * any other, and for an error: dgxt_var_named() does what is to be done
 * with it, and tells what is wrong.
 */
dgxt_value_t *dgxt_var_cell(dgxt_ctx_t *x, dgxt_value_t name);

/*
 * lset of an element that is there, named by n integers, one for each list
 * on the way down: when the variable alone holds the list, and each list
 * holds the next one alone, the element is replaced where it lies, *set is
 * true and *out the list. Otherwise *set is false and nothing has changed:
 * the command goes the long way, which copies, appends and tells errors.
 */
int32_t dgxt_var_set_item(dgxt_ctx_t *x, dgxt_value_t name, const dgxt_value_t *ix, uint32_t n, dgxt_value_t value, bool *set, dgxt_value_t *out);

/* global with a name known at run time: in a procedure the local of that name becomes an alias of the global variable. */
int32_t dgxt_global_named(dgxt_ctx_t *x, dgxt_value_t name, dgxt_value_t *out);

/* upvar with its words after its name. */
int32_t dgxt_upvar(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

/* info level with its words after level, none or one. */
int32_t dgxt_info_level(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

/* info vars, locals, globals, commands or procs, with a pattern or NULL. */
typedef enum
{
    DGXT_NAMES_VARS,
    DGXT_NAMES_LOCALS,
    DGXT_NAMES_GLOBALS,
    DGXT_NAMES_COMMANDS,
    DGXT_NAMES_PROCS,
} dgxt_names_t;
int32_t dgxt_info_names(dgxt_ctx_t *x, dgxt_names_t which, const dgxt_value_t *pattern, dgxt_value_t *out);

/* An error with the message before, then len bytes of text, then after; returns DGX_TCL_ERROR. */
int32_t dgxt_fail(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, const char *text, size_t len, const char *after);

/* The error out of memory, which takes no memory. */
int32_t dgxt_fail_nomem(dgxt_value_t *out);

/* An error with a message made by the format of dgx_tcl_errorf(); returns DGX_TCL_ERROR. */
#ifdef __GNUC__
__attribute__((format(printf, 3, 4)))
#endif
int32_t dgxt_failf(dgxt_ctx_t *x, dgxt_value_t *out, const char *format, ...);

/*
 * The -errorcode of the error whose message is in *out: a detail of len
 * bytes, copied unless constant, which is then a text that lives as long
 * as the interpreter. When the message is out of memory the code is none;
 * when the detail finds no memory, the error becomes out of memory.
 */
void dgxt_error_code(dgxt_ctx_t *x, dgxt_value_t *out, dgxt_ecode_t ec, const char *detail, size_t len, bool constant);
/* the same with a value as the detail, which is kept */
void dgxt_error_code_value(dgxt_ctx_t *x, const dgxt_value_t *out, dgxt_ecode_t ec, dgxt_value_t detail);
/* the -errorcode of fixed words, a literal, kept as the text of the list: TCL OPERATION LSET BADINDEX */
#define DGXT_ERROR_CODE_TEXT(x, out, words) dgxt_error_code_value((x), (out), DGXT_EC_CUSTOM, dgxt_value_ctext("" words, sizeof(words) - 1))
/* the error integer overflow, with its -errorcode ARITH IOVERFLOW {integer overflow}, which a script may trap */
int32_t dgxt_fail_overflow(dgxt_ctx_t *x, dgxt_value_t *out);

/*
 * The bytes of a value, as dgxt_bytes_of() reads them, *made the bytes made
 * of it or DGXT_NONE: a character above U+00FF is the error Tcl 9 gives,
 * expected byte sequence but character 3 was 'Ā' (U+000100), with the
 * -errorcode TCL VALUE BYTES.
 */
int32_t dgxt_get_bytes(dgxt_ctx_t *x, dgxt_value_t v, dgxt_bin_t *t, dgxt_value_t *made, dgxt_value_t *out);

/* The error of a status of a list or of memory, with the message of Tcl. */
int32_t dgxt_fail_status(dgxt_ctx_t *x, dgxt_value_t *out, const dgxt_error_t *err);

/*
 * The chain of calls of the error a command is about to raise, begun by the
 * command: the message msg, then text unless NULL, as some commands of Tcl
 * begin it; the place the error is raised at then goes on with it, invoked
 * from within its command.
 */
void dgxt_chain_begin(dgxt_ctx_t *x, dgxt_value_t msg, const char *text);

/*
 * What return does once its options are read, as Tcl's TclProcessReturn:
 * the code and the level of the completion, and the other options given,
 * a dictionary or the empty string, which it takes over. For an error it
 * sets the -errorcode, the chain of calls of a non-empty -errorinfo, which
 * the place it is raised at then adds nothing to, and -errorline. Returns
 * the code of the completion: DGX_TCL_RETURN for a level above 0, with
 * *out the result, which it takes over too.
 */
int32_t dgxt_process_return(dgxt_ctx_t *x, int32_t code, uint32_t level, dgxt_value_t ropts, dgxt_value_t result, dgxt_value_t *out);

/*
 * The options of return, as Tcl's TclMergeReturnOptions reads them: the
 * n words are pairs of an option and its value; -options takes a
 * dictionary of more pairs, nested -options as well. whole: the words are
 * those of return -options o result, which Tcl reads as one dictionary
 * first, with an error of its own. Gives the code, the level and the other
 * options as a dictionary; the error of a bad one.
 */
int32_t dgxt_return_options(dgxt_ctx_t *x, const dgxt_value_t *w, uint32_t n, bool whole, int32_t *code, uint32_t *level, dgxt_value_t *ropts,
                            dgxt_value_t *out);

/* The most bytes of a text an error quotes where Tcl limits it: whole characters within 50 bytes. */
size_t dgxt_quote_limit(const char *text, size_t len);

/* Writes text to the output of the interpreter. */
void dgxt_output(dgxt_ctx_t *x, const char *text, size_t len, bool newline);

/* ---- List commands: cmd_lists.c ---------------------------------------- */

/* an index into a list, before the list is known: end + off, or off */
typedef struct
{
    bool    end;
    int64_t off;
} dgxt_index_t;

/*
 * Reads integer?[+-]integer? or end?[+-]integer?, white space around it
 * allowed, as lindex reads an index; false when the text is no index.
 */
bool dgxt_index_parse(const char *text, size_t len, dgxt_index_t *ix);

/* the core commands on lists, as dgxt_core_fn_t; lmap runs only compiled */
int32_t dgxt_cmd_lrange(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_linsert(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_lreplace(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_lset(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_lsearch(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_lsort(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_lreverse(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_lrepeat(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_lassign(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_join(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_split(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_concat(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_lmap(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

/* the compiling of lmap, in compile_lists.c */
bool dgxt_compile_lmap(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_lassign(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);

/* ---- String commands: unicode.c, cmd_strings.c, cmd_format.c ------------- */

/*
 * What is known of a character: unicode.c covers Latin, Greek, Cyrillic and
 * Armenian letters, Latin Extended Additional and full-width Latin, which
 * have case, and letters of a few large scripts that have none. Any other
 * character, and any above U+FFFF, has no case and is no letter. Decimal
 * digits and white space are known for the whole Basic Multilingual Plane.
 */
typedef enum
{
    DGXT_UC_ALPHA, /* a letter */
    DGXT_UC_UPPER, /* an upper case letter */
    DGXT_UC_LOWER, /* a lower case letter */
    DGXT_UC_DIGIT, /* a decimal digit, of any script */
    DGXT_UC_SPACE, /* white space, as string trim and string is space take it */
} dgxt_uc_class_t;

/* The simple case mappings of a character; the character itself when it has none. */
uint32_t dgxt_uc_lower(uint32_t cp);
uint32_t dgxt_uc_upper(uint32_t cp);
uint32_t dgxt_uc_title(uint32_t cp);
bool     dgxt_uc_is(dgxt_uc_class_t cls, uint32_t cp);
bool     dgxt_uc_space(uint32_t cp);
bool     dgxt_uc_digit(uint32_t cp);

/*
 * Compares the first maxchars characters of two texts, all of them when
 * maxchars is below 0, as characters of Unicode, folded to lower case when
 * nocase is set: -1, 0 or 1. string compare orders strings so, and so do
 * the operators lt, gt, le and ge.
 */
int dgxt_compare_chars(const char *a, size_t alen, const char *b, size_t blen, bool nocase, int64_t maxchars);

/* the core commands string, format and scan, as dgxt_core_fn_t */
int32_t dgxt_cmd_string(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
/* its subcommands called by numbers of their own: w[0] is the word after the name of the subcommand */
int32_t dgxt_cmd_string_index(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_string_length(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_string_range(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_format(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_scan(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

/* the core command binary, cmd_binary.c: format, scan, encode and decode of bytes, as in Tcl 8.6 */
int32_t dgxt_cmd_binary(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

/* ---- Dictionaries: dict.c, cmd_dict.c ---------------------------------- */

/*
 * A dictionary in the interpreter's memory: pairs of a key and a value in
 * the order they were added, which is the order of its text, and which a
 * key set again keeps. Keys are the same when their texts are. It is
 * modified in place only while it has a single reference.
 *
 * It takes 24 bytes and 16 for each pair on a chip (the pairs there is room
 * for, 8 bytes each of key and value), and from DGXT_DICT_INDEX_MIN pairs,
 * 4 bytes more for each pair of room for a hash table made when a key is
 * first looked for, 8 from 65535 pairs of room. The value an empty dictionary has is DGXT_EMPTY: a
 * DGXT_DICT always has a pair.
 */
typedef struct dgxt_dict
{
    uint32_t refs;
    uint32_t count; /* pairs */
    uint32_t cap;   /* pairs there is room for */
    /* a value whose text is the text of the dictionary, as in a list: what it was read from, or the text generated for it;
     * DGXT_NONE when there is none yet, and again after the dictionary changes */
    dgxt_value_t text;
    void        *index; /* the hash table, or NULL; each slot is the number of a pair plus 1, or 0: of 16 bits, of 32 from 65535 pairs of room */
    dgxt_value_t kv[];  /* key 0, value 0, key 1, value 1, ... */
} dgxt_dict_t;

/* pairs from which a key is looked for through a hash table */
#define DGXT_DICT_INDEX_MIN 16
/* a position that is no pair */
#define DGXT_DICT_NONE SIZE_MAX

/* The kinds that are dictionaries already: DGXT_EMPTY, DGXT_DICT, and DGXT_STRUCT, which is read as one where it lies. */
static inline bool dgxt_is_dict(dgxt_value_t v)
{
    return v.kind == DGXT_EMPTY || v.kind == DGXT_DICT || v.kind == DGXT_STRUCT;
}

/*
 * Reads the value in *v as a dictionary, as every command that reads one
 * does, and the one place that has to learn what else is read as one: the
 * text of a list of an even number of elements, keys and values, by the rules
 * of Tcl; a key that is there twice keeps its first place and its last value.
 * The value read is kept as the text of the dictionary, so the text stays
 * exactly as it was. An empty list is DGXT_EMPTY. A structure is read as the
 * dictionary of the names and values of its fields where it lies: the
 * functions below read it so, and the first change makes a DGXT_DICT of it. Errors are those of a list
 * and DGXT_ERR_DICT_ODD; err, unless NULL, describes them. On an error *v
 * holds the same value it did, which may be read as a list now.
 */
dgxt_status_t dgxt_dict_get(dgxt_mem_t *m, dgxt_value_t *v, dgxt_error_t *err);

/* The pairs of a value dgxt_dict_get() made a dictionary of, borrowed: no reference is added. i < count. */
size_t       dgxt_dict_count(dgxt_value_t v);
dgxt_value_t dgxt_dict_key(dgxt_value_t v, size_t i);
dgxt_value_t dgxt_dict_value(dgxt_value_t v, size_t i);

/* Finds a key in a dictionary: its pair number in *pos, or DGXT_DICT_NONE. Only the text of a key that has none can take memory. */
dgxt_status_t dgxt_dict_find(dgxt_mem_t *m, dgxt_value_t dict, dgxt_value_t key, size_t *pos);

/* A dictionary of pairs keys and values, kv laid out as they are in a dictionary; no pairs give DGXT_EMPTY. */
dgxt_status_t dgxt_dict_new(dgxt_mem_t *m, const dgxt_value_t *kv, size_t pairs, dgxt_value_t *out);

/*
 * Makes *v a DGXT_DICT with a single reference and room for room more
 * pairs, for the caller to modify in place; room 0 leaves an empty
 * dictionary empty. A shared dictionary is copied, and so is a structure. The text it kept is
 * released, since the dictionary is about to change.
 */
dgxt_status_t dgxt_dict_unique(dgxt_mem_t *m, dgxt_value_t *v, size_t room, dgxt_error_t *err);

/* Sets a key in the dictionary in *v: the value of a key it has is replaced, a new key goes last. */
dgxt_status_t dgxt_dict_put(dgxt_mem_t *m, dgxt_value_t *v, dgxt_value_t key, dgxt_value_t val, dgxt_error_t *err);

/* Removes a key, if the dictionary has it; a dictionary left with no pair is DGXT_EMPTY. */
dgxt_status_t dgxt_dict_remove(dgxt_mem_t *m, dgxt_value_t *v, dgxt_value_t key, dgxt_error_t *err);

/*
 * dict set and dict unset on nested dictionaries: the keys are the path,
 * the last one the key to set to val or to remove. Nothing changes unless
 * all of it succeeds. Unsetting, a key of the path that is not there is no
 * error of the function: it leaves *v alone and gives its number in keys in
 * *missing, which is DGXT_DICT_NONE when all went as asked.
 */
dgxt_status_t dgxt_dict_set_path(dgxt_mem_t *m, dgxt_value_t *v, const dgxt_value_t *keys, size_t nkeys, dgxt_value_t val, dgxt_error_t *err);
dgxt_status_t dgxt_dict_unset_path(dgxt_mem_t *m, dgxt_value_t *v, const dgxt_value_t *keys, size_t nkeys, dgxt_error_t *err, size_t *missing);

/* Frees the pieces of a dictionary whose pairs are let go: its hash table and its block. */
void dgxt_dict_release(dgxt_mem_t *m, dgxt_dict_t *d);

/*
 * The command dict, at run time, every subcommand but for, which is
 * compiled (compile_dict.c) to dict_pairs, the list of keys and values a
 * foreach goes over, and a name known only when it runs cannot reach.
 */
int32_t dgxt_cmd_dict(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_dict_pairs(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
/* the subcommands called by numbers of their own: w[0] is the word after the name of the subcommand */
int32_t dgxt_cmd_dict_exists(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_dict_get(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_dict_incr(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_dict_set(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
bool    dgxt_compile_dict(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);

/* What cmd_format.c takes from cmd_strings.c: the text of a result being built, and the errors the commands share. */
typedef struct
{
    dgxt_mem_t  *m;
    dgxt_value_t v;
    bool         fail; /* out of memory: dgxt_sink_done() gives that error */
} dgxt_sink_t;

dgxt_sink_t dgxt_sink_new(dgxt_ctx_t *x);
void        dgxt_sink_put(dgxt_sink_t *s, const char *text, size_t len);
void        dgxt_sink_char(dgxt_sink_t *s, uint32_t cp);
/* Ends the text: the result in *out, or out of memory. */
int32_t dgxt_sink_done(dgxt_sink_t *s, dgxt_value_t *out);

/* wrong # args: should be "usage" */
int32_t dgxt_wrong_args(dgxt_ctx_t *x, dgxt_value_t *out, const char *usage);
/* An error quoting the text of a word between before and after, with its code and, when detail is set, the text as its detail. */
int32_t dgxt_fail_quoted(dgxt_ctx_t *x, dgxt_value_t *out, const char *before, dgxt_value_t v, const char *after, dgxt_ecode_t ec, bool detail);
/* An integer word, or the error expected integer but got "text". */
int32_t dgxt_get_int(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_value_t *out);

/*
 * Glob matching as string match does it: * ? [set] and a backslash that
 * quotes the next character, by characters of UTF-8; nocase folds both
 * sides to lower case.
 */
bool dgxt_glob_match(const char *pattern, size_t pattern_len, const char *text, size_t text_len, bool nocase);

/* ---- Procedures and names: cmd_info.c, compile_switch.c ----------------- */

/* upvar, info, and the check switch makes of a string that may be read as an option (DGXT_CORE_SWITCH_OPTION) */
int32_t dgxt_cmd_upvar(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_info(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_switch_option(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

bool dgxt_compile_upvar(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_compile_switch(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);

/* ---- Structures: struct.c, compile_struct.c, cmd_struct.c --------------- */

/*
 * A structure: a value of named fields, whose type, the names of the fields
 * and their default values, the command struct declares. Its text is that
 * of the dictionary of the names and values of its fields, in the order
 * declared, and every command that reads a dictionary reads it as one. A
 * field is read and written as an element of an array, $p(x) and set p(x)
 * 1, by the variable instructions (code.h); a field is never removed and
 * none is added.
 *
 * The type of a structure a script declares is a list constant of its
 * module (DGXT_STYPE_MODULE): the name of the struct, then the name and the
 * default value of each field. The module lives as long as the interpreter,
 * so a structure refers to the list with no reference counted, as a module
 * string does, and declaring a struct takes no memory but its command. A
 * structure read from the memory of the program has the table of its fields
 * in C as its type (DGXT_STYPE_C), which lives as long as the interpreter
 * too: the functions below are the only ones that read a type, and they
 * tell its kinds apart.
 *
 * It takes 20 bytes and 8 for each field on a chip, and is modified in
 * place only while it has a single reference.
 */
typedef enum
{
    DGXT_STYPE_MODULE, /* type is a dgxt_ulist_t: the name, then the name and the default value of each field */
    DGXT_STYPE_C,      /* type is a dgx_tcl_struct_t: a copy of a structure of the program, read from its memory */
} dgxt_stype_kind_t;

typedef struct dgxt_struct
{
    uint32_t    refs;
    uint16_t    count; /* fields */
    uint8_t     tkind; /* dgxt_stype_kind_t */
    uint8_t     dotted; /* a field has a name dgxt_path_whole() is false for */
    const void *type;
    /* a value whose text is the text of the structure, made for it; DGXT_NONE when there is none yet, and again after a
     * field changes */
    dgxt_value_t text;
    dgxt_value_t fields[];
} dgxt_struct_t;

/* The fields of a type that is a list constant of a module, which is checked to have an odd count of at least 3. */
static inline uint32_t dgxt_stype_fields(const dgxt_ulist_t *type)
{
    return (type->count - 1) / 2;
}

/*
 * The field of a structure whose type lies in a module, whose name is the
 * module string of these bytes; DGXT_DICT_NONE when it is none of them,
 * though another string may hold the same text.
 */
static inline size_t dgxt_struct_place(const dgxt_struct_t *s, const char *bytes)
{
    const dgxt_ulist_t *type = (const dgxt_ulist_t *)s->type;
    const int32_t      *at   = (const int32_t *)(type + 1) + 1;
    const intptr_t      want = (intptr_t)((uintptr_t)bytes - sizeof(dgxt_ustr_t) - (uintptr_t)type);
    for (size_t i = 0, n = s->count; i < n; i++, at += 2)
        if (*at == want) return i;
    return DGXT_DICT_NONE;
}

/* The name of the struct of a structure, and the name of field i, as module strings: they take no memory. */
dgxt_value_t dgxt_struct_name(const dgxt_struct_t *s);
dgxt_value_t dgxt_struct_key(const dgxt_struct_t *s, size_t i);

/*
 * The path in the parentheses of a name, cards(1.flap.end.rush): each step
 * goes into what the one before found, a field of a structure by its name,
 * an element of a list or of a vector by its index. What is left of a path
 * is one name when it begins with a dot, as a path of Tk does, the dot a
 * part of it; and one name without its two dots when it begins with two:
 * s(..a.b) is the field a.b.
 */

/* Takes the next step off a path of *len bytes at *at, which is NULL after the last one. */
static inline void dgxt_path_step(const char **at, size_t *len, const char **step, size_t *slen)
{
    const char *s = *at, *dot;
    size_t      n = *len;
    *at = NULL;
    *len = 0;
    if (n >= 2 && s[0] == '.' && s[1] == '.') s += 2, n -= 2;
    else if (n && s[0] != '.' && (dot = (const char *)memchr(s, '.', n))) {
        *at  = dot + 1;
        *len = n - (size_t)(dot + 1 - s);
        n    = (size_t)(dot - s);
    }
    *step = s;
    *slen = n;
}

/* Whether a path is one step that is the text itself: no dot in it, or one dot before it all. */
static inline bool dgxt_path_whole(const char *s, size_t len)
{
    return len < 2 || (s[0] == '.' ? s[1] != '.' : !memchr(s, '.', len));
}

/* The field of a name: its number, or DGXT_DICT_NONE when the structure has no such field. */
size_t dgxt_struct_find(const dgxt_struct_t *s, const char *name, size_t len);
/* The field of a structure in C a text names: its number, -1 when it has none. */
int dgxt_cstruct_find(const dgx_tcl_struct_t *d, const char *name, size_t len);

/*
 * A structure of a type of a module, its first n fields the values given, n
 * at most the fields of the type, the others their default values.
 */
dgxt_status_t dgxt_struct_new(dgxt_mem_t *m, const dgxt_ulist_t *type, const dgxt_value_t *vals, size_t n, dgxt_value_t *out);

/*
 * Makes the structure in *v, a DGXT_STRUCT, one with a single reference, for
 * the caller to change a field in place: a structure others hold is copied.
 * The text it kept is released, since a field is about to change.
 */
dgxt_status_t dgxt_struct_unique(dgxt_mem_t *m, dgxt_value_t *v);

/* Frees the block of a structure whose fields are let go. */
void dgxt_struct_release(dgxt_mem_t *m, dgxt_struct_t *s);

/* A structure with a single reference of a type of a kind, its count fields the empty string; NULL without memory. */
dgxt_struct_t *dgxt_struct_make(dgxt_mem_t *m, uint8_t tkind, const void *type, uint32_t count);

/* the compiling of struct, in compile_struct.c, and what it takes from compile.c: the name and the fields as written */
bool dgxt_compile_struct(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
bool dgxt_comp_struct(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *name, size_t len, const char *fields, size_t flen);

/* STRUCT: defines the struct whose type is list constant `type` of a module, in cmd_struct.c */
int32_t dgxt_struct_define(dgxt_ctx_t *x, dgxt_module_t *mod, uint16_t type, dgxt_value_t *out);

/*
 * The command a struct defines, called with the n words from words: makes
 * the structure in *out, or, for more words than fields, the error too
 * many values for struct "point": it has 2 fields, x and y.
 */
int32_t dgxt_struct_construct(dgxt_ctx_t *x, const dgxt_command_t *c, const dgxt_value_t *words, uint32_t n, dgxt_value_t *out);

/* ---- Contexts, pauses, time, events: context.c -------------------------- */

/*
 * The scripts that run, and when. dgx_tcl_step() runs the contexts that
 * are ready, a share of its steps each, and wakes those whose time has
 * come; a context that waits holds its stack and nothing runs in it. The
 * script of after waits as a record of its own (dgxt_timer_t), which
 * becomes a context only when its time comes; the handler of an event
 * (dgxt_handler_t) starts a context each time its event comes and no
 * context waits for it. Times are milliseconds of the program, compared
 * by their difference, so they may pass through 0.
 */

/*
 * The script of after ms script, waiting for its time: a block compiled
 * with its module, with its text for after cancel to find it by, or a list
 * run as one command, which is its own text.
 */
typedef struct dgxt_timer
{
    struct dgxt_timer *next; /* the timers by their time, the earliest first */
    uint32_t           id;   /* after#id */
    uint32_t           due;
    uint16_t           due_us; /* the microseconds of due */
    dgxt_value_t       script; /* DGXT_CODE, or a list */
    const dgxt_ustr_t *text;   /* DGXT_CODE: the text of the script, NULL when not known */
} dgxt_timer_t;

/*
 * The handler of an event: a command whose words are callback, a list, the
 * value of the event added as its last word. While a context serves the
 * event, the events that come are kept as one, the last, which starts the
 * handler again when that context ends.
 */
typedef struct dgxt_handler
{
    struct dgxt_handler *next;
    uint32_t             event;
    dgxt_value_t         callback;
    bool                 pending; /* an event is to start it, with value */
    int32_t              value;
} dgxt_handler_t;

/* after and uptime, at run time; after with a script written as it is, compiled (compile_after.c) */
int32_t dgxt_cmd_after(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_uptime(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cmd_int64(dgxt_ctx_t *x, dgxt_value_t *w, uint32_t n, dgxt_value_t *out);

/*
 * ---- Integers of 64 bits, wide.c -----------------------------------------
 *
 * A build has them only when something of it makes one: the command
 * int64_t, or a call of dgx_tcl.h with int64 in its name, which the
 * adapters of commands whose words, results or fields are int64 make. All
 * of these lie in wide.c, and whatever else meets such a number goes
 * through this table, whose symbol is weak: without them no value is an
 * int64_t, nothing reads the table, and the linker leaves wide.c out.
 */
typedef struct
{
    /* an int64_t as a value: in the cell, or in a block of memory */
    dgxt_status_t (*make)(dgxt_mem_t *m, int64_t i, dgxt_value_t *out);
    /* the text of an integer; its length */
    size_t (*text)(dgxt_value_t v, char out[DGXT_NUM_TEXT_MAX]);
    /* any value read as a number: DGXT_NUM_INT with *i, DGXT_NUM_FLOAT with num, DGXT_NUM_OVERFLOW past 64 bits, or DGXT_NUM_NONE */
    dgxt_num_kind_t (*read)(dgxt_value_t v, int64_t *i, dgxt_num_t *num);
    /* the operators on numbers, one operand an int64_t; the comparisons have the two after them */
    int32_t (*unary)(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t *r, dgxt_value_t *out);
    int32_t (*binary)(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t b, dgxt_value_t *r, dgxt_value_t *out);
    /* == and !=: *res as compare() of vm.c gives it, *numbers false when one is no number */
    int32_t (*equal)(dgxt_ctx_t *x, dgxt_value_t a, dgxt_value_t b, int *res, bool *numbers, dgxt_value_t *out);
    /* < > <= >= of op */
    int32_t (*order)(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t b, int *res, dgxt_value_t *out);
    /* abs, int, round, min, max, bits and muldiv, one argument an int64_t */
    int32_t (*fn)(dgxt_ctx_t *x, uint32_t fn, const dgxt_value_t *args, uint32_t n, dgxt_value_t *r, dgxt_value_t *out);
    /* incr of a by b, one of them an int64_t; *second when the error is of b */
    int32_t (*incr)(dgxt_ctx_t *x, dgxt_value_t a, dgxt_value_t b, dgxt_value_t *r, bool *second, dgxt_value_t *out);
    /* a word of the kind int64, neither an int nor an int64_t already, which *r becomes */
    int32_t (*word)(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *r, dgxt_value_t *out);
} dgxt_wide_ops_t;

extern const dgxt_wide_ops_t dgxt_wide_ops;
#pragma weak dgxt_wide_ops

/* what wide.c takes of vm.c: the operands and the arguments read, with their errors, and the results */
int32_t dgxt_wide_operand(dgxt_ctx_t *x, dgxt_value_t v, int op, dgxt_num_t *num, dgxt_value_t *out);
int32_t dgxt_wide_no_float(dgxt_ctx_t *x, int op, dgxt_value_t *out);
int32_t dgxt_wide_arg(dgxt_ctx_t *x, dgxt_value_t v, bool integer, bool floating, dgxt_num_t *num, dgxt_value_t *out);
int32_t dgxt_wide_int_of(dgxt_ctx_t *x, dgxt_value_t v, int32_t *i, dgxt_value_t *out);
int32_t dgxt_wide_float(dgxt_ctx_t *x, float f, dgxt_value_t *r, dgxt_value_t *out);
int32_t dgxt_wide_fail(dgxt_ctx_t *x, dgxt_value_t *out, dgxt_num_status_t st);
int32_t dgxt_wide_binary(dgxt_ctx_t *x, int op, dgxt_value_t a, dgxt_value_t b, dgxt_value_t *r, dgxt_value_t *out);

/*
 * n more elements of the list that is the result of a command, all at once: the caller writes each of them, a number or
 * another value with a reference of its own, before anything else is done. NULL with the error set.
 */
dgxt_value_t *dgxt_append_room(dgx_tcl_call_t *call, size_t n);

/* what it takes of api.c: v read as a word of the kind of w, *as with a reference of its own; and no memory for a result or a variable */
dgx_tcl_status_t dgxt_read_word(dgx_tcl_t *tcl, dgx_tcl_call_t *call, const dgx_tcl_word_t *w, dgx_tcl_value_t v, dgxt_value_t *as);
dgx_tcl_status_t dgxt_call_nomem(dgx_tcl_call_t *call);

/* and of link.c, dgx_tcl_link_int() of any kind of field but a string */
dgx_tcl_status_t dgxt_link_field(dgx_tcl_t *tcl, const char *name, void *memory, uint8_t kind, uint16_t size);
bool    dgxt_compile_after(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);

/*
 * Compiles words from .. to - 1, written as they are, as a script that runs
 * later as a context at the global level: a DGXT_BLOCK_SCRIPT of its own.
 * Pushes its constant (DGXT_CODE), then its text, for after cancel to find
 * it by. Several words are joined as concat joins them, as after does. A
 * text compiled so once in a module gives the same block again.
 */
bool dgxt_comp_script_block(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from, uint32_t to);

/*
 * The module whose one script runs the list on its stack as one command:
 * the bottom of a context of a list. Its second block is the body of a
 * list uplevel runs as one command.
 */
extern const dgxt_module_t dgxt_list_runner;

/*
 * A set of commands in C added: its table, which the program keeps, and
 * the ctx of its commands; nothing for each command. A command is found by
 * its name by halving, in the order of the names and subcommands of the
 * table, which is that of the table as dgx_tclc -H writes it; a table
 * written in another order gets the order of its commands, two bytes each.
 */
typedef struct dgxt_set
{
    struct dgxt_set              *next;
    const dgx_tcl_command_t      *commands;
    uint32_t                      count;
    void                         *ctx;
    uint16_t                     *order; /* a table out of order: its commands in order, NULL for one in order */
    const dgx_tcl_class_t *const *classes;
    uint32_t                      nclasses;
    const dgx_tcl_command_t      *old; /* dgx_tcl_commands_t::old */
} dgxt_set_t;

/* The class of a name among the sets added, and the ctx of its set; NULL when none has it. */
const dgx_tcl_class_t *dgxt_class_find(const dgx_tcl_t *tcl, const char *name, size_t len, void **ctx);

/* Whether a command in C of some set has the name, with or without subcommands. */
bool dgxt_c_named(const dgx_tcl_t *tcl, const char *name, size_t len);

/* what a command in C asks for, set by dgx_tcl_wait_ms() and the others */
typedef enum
{
    DGXT_ASK_NONE,
    DGXT_ASK_TIME,  /* call again in ms */
    DGXT_ASK_EVENT, /* call again when the event comes, or in ms unless it is below 0 */
    DGXT_ASK_AGAIN, /* call again at the next turn of the context, the others running first */
    DGXT_ASK_RUN,   /* call again when the body or the expression asked has run */
    DGXT_ASK_PAUSE, /* pause the light context, giving value to its owner (dgx_tcl_light_pause()); not called again */
    DGXT_ASK_JUMP,  /* end the procedure that called it, and call the procedure asked in its place (dgx_tcl_jump()) */
} dgxt_ask_t;

typedef dgx_tcl_call_t dgxt_call_t;

/*
 * An operation on a variable a command in C was given, in the frame of the
 * caller of the command that runs, or on the global variable of one kept,
 * at any time (vm.c); holding one past its command.
 */
int32_t dgxt_cvar_op(dgx_tcl_t *tcl, const dgx_tcl_var_t *var, dgxt_var_op_t op, dgxt_value_t *vals, uint32_t n, dgxt_value_t *out);
int32_t dgxt_cvar_keep(dgx_tcl_call_t *call, dgx_tcl_var_t *var, dgxt_value_t *out);

/*
 * Converts *v, a word w of a description, to what the adapter of its
 * command reads; the reference of *v is taken, as the value becomes the
 * new one. index: an integer of an enum is the number of its word.
 * DGX_TCL_OK, or the error in out with *v left as it was.
 */
int32_t dgxt_convert(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, bool index, dgxt_value_t *out);

/* what a word left out is, for dgxt_convert(): its own value as text, or the zero of its kind */
dgxt_value_t dgxt_word_default(const dgx_tcl_word_t *w);

/*
 * References, ref.c. A new record of a live object, its one reference the
 * caller's: among the names, which hold one more, when it has a name, else
 * among the records without a name. A name of a length marked
 * DGX_TCL_CONST is kept where it lies. Nothing is kept, and the object is
 * untouched, unless it is DGXT_OBJECT_OK.
 */
typedef enum
{
    DGXT_OBJECT_OK,
    DGXT_OBJECT_NOMEM,
    DGXT_OBJECT_BAD_NAME, /* dgxt_ref_bad_name() tells why */
    DGXT_OBJECT_TAKEN,    /* another reference has the name */
    DGXT_OBJECT_BAD_TYPE, /* no object, or no type named by letters, digits and _ */
} dgxt_object_status_t;
dgxt_object_status_t dgxt_object_new(dgx_tcl_t *tcl, const dgx_tcl_type_t *type, void *ptr, const char *name, size_t len, uint8_t flags,
                                     dgxt_object_t **made);

/*
 * Objects, ref.c. The live object of a name, of a class in C or of a
 * module, among the names; NULL for none. Whether a name is taken for a
 * new object: by an object, a reference, a procedure, a command of the
 * core or in C, or a class. A new object of class cls of mod, named name,
 * len bytes, or with NULL as new names it, class#N: its record, among the
 * names, which hold it, and the caller's reference; DGXT_OBJECT_TAKEN when
 * another reference has the name.
 */
dgxt_object_t *dgxt_object_named(const dgx_tcl_t *tcl, const char *name, size_t len);
bool           dgxt_object_taken(dgx_tcl_t *tcl, const char *name, size_t len);
/* an object of a class of a module destroyed, or at the end of its interpreter: its module and its variables let go */
void dgxt_oo_kill(dgxt_object_t *o);
/*
 * The word of the kind new of a constructor of a class in C, dgxt_object_path() through dgxt_object_ops: the name of the
 * class, as class new gives it, made the name new gives an object, class#N; any other, a name create gives, checked.
 */
int32_t dgxt_object_name(struct dgxt_ctx *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out);
/* the error of a name of a new object: why, as dgxt_object_bad_name() tells it, or for NULL can't create object "x": command already exists */
int32_t              dgxt_object_bad(struct dgxt_ctx *x, const dgxt_text_t *t, const char *why, dgxt_value_t *out);
dgxt_object_status_t dgxt_oo_new(dgx_tcl_t *tcl, struct dgxt_module *mod, uint32_t cls, const char *name, size_t len, const dgx_tcl_class_t *cc,
                                 dgxt_object_t **made);
/*
 * The word of the kind new of a constructor of a class in C given an object of a class of a module below the class, by
 * next or at once: the record of ATTACH in its place, which dgx_tcl_return_instance() finds by the number of the call;
 * DGXT_NO_OBJECT for a value that is no such object, which the word takes as a name then.
 */
int32_t dgxt_object_attach(struct dgxt_ctx *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out);
/* the error of an object of a class below a class in C whose constructor has not made its object in C yet */
int32_t dgxt_object_unmade(struct dgxt_ctx *x, const dgxt_object_t *o, dgxt_value_t *out);
/*
 * dgx_tcl_return_instance() of a constructor in C whose word made record o of DGXT_OBJECT_ATTACH: the object it was
 * called for gets its object in C, and is the result (api.c, through dgxt_cbase_ops)
 */
dgx_tcl_status_t dgxt_instance_attach(dgx_tcl_call_t *call, dgxt_object_t *o, void *object);

/*
 * The class of objects of a module loaded of a name, vm.c: of the module
 * loaded last that has one, its module in *mod and its number in *cls,
 * which may be NULL; false for none.
 */
bool dgxt_ooclass_named(const dgx_tcl_t *tcl, const char *name, size_t len, struct dgxt_module **mod, uint32_t *cls);

/*
 * Destroys a live object, of whichever interpreter: it leads nowhere from
 * then on, and is let go by its type when the interpreter owns it; a name
 * is free again, and the record goes when no value holds it.
 */
void dgxt_object_kill(dgxt_object_t *o);

/*
 * Takes a live object out of the names, which held it: no call by the
 * name finds it, and the name is free again, but the object lives on till
 * dgxt_object_kill(), as one whose destructor runs and that destroy
 * reached again. It keeps DGXT_OBJECT_NAMED, its name its text.
 */
void dgxt_object_unname(dgxt_object_t *o);

/* Whether a live object with a name is among the names: false once dgxt_object_unname() took it out. */
bool dgxt_object_listed(const dgxt_object_t *o);

/*
 * Holds every object of the interpreter when it begins to end, before its
 * contexts and variables let go of their values: an object without a name
 * then stays until dgxt_objects_free(), as one with a name does. The
 * records held, *n of them, in memory of the interpreter; NULL when there
 * are none, or no memory for the list, when the objects without names go
 * with their last values, as before.
 */
dgxt_object_t **dgxt_objects_hold(dgx_tcl_t *tcl, uint32_t *n);

/*
 * Lets go of every object the interpreter holds, when it ends, the last
 * made first, those dgxt_objects_hold() held among them, whose holds go
 * then; the records values of the program hold stay, dead.
 */
void dgxt_objects_free(dgx_tcl_t *tcl, dgxt_object_t **held, uint32_t nheld);

/*
 * The live record a value leads to, of a type, or of any when type is
 * NULL: a reference of the interpreter whose object lives, or the record
 * its text names, by its name or by the address of its record, which is
 * read only when the interpreter has a live record there of the type the
 * text names. A reference of another interpreter is read as its text. A
 * text that is no reference, a reference to an object of another type, and
 * one that leads to no object are errors of Tcl.
 */
int32_t dgxt_object_find(dgxt_ctx_t *x, const dgx_tcl_type_t *type, dgxt_value_t v, dgxt_object_t **found, dgxt_value_t *out);

/*
 * dgxt_convert() of a word of a reference: a reference to the object, or,
 * for a word that may be left out, the empty string with ref NULL when it
 * is left out or given as the empty string.
 */
int32_t dgxt_object_word(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out);

/*
 * Instances, ref.c. The live instance of a path; NULL when there is none.
 * A path is a name among the names, which a text of a reference never is.
 */
dgxt_object_t *dgxt_instance_find(const dgx_tcl_t *tcl, const char *path, size_t len);

/*
 * dgxt_convert() of a word of the kind new: a path no instance has, made
 * a record among the pending of the interpreter for the call about to be
 * made, which dgx_tcl_return_instance() finds by its number; the error of
 * Tcl for a text that is no path, or one taken.
 */
int32_t dgxt_object_path(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out);

/*
 * dgxt_convert() of a word of the kind self: the instance of its path, of
 * the class of the word. One that is no more is invalid command name
 * ".p", as in Tcl; one of another class, made at the path again, an error
 * that names both classes.
 */
int32_t dgxt_object_self(dgxt_ctx_t *x, const dgx_tcl_word_t *w, dgxt_value_t *v, dgxt_value_t *out);

/*
 * Makes the record of a pending path a live instance of an object, among
 * the names, which hold it; DGXT_OBJECT_BAD_TYPE for no object, TAKEN for
 * a path an instance took meanwhile. Nothing changes unless it is
 * DGXT_OBJECT_OK.
 */
dgxt_object_status_t dgxt_instance_make(dgxt_object_t *o, void *object);

/* Takes a record of a path out of the pending of its interpreter, when its last value goes or it is made an instance (value.c). */
void dgxt_object_unpend(dgxt_object_t *o);

/*
 * Makes callback, a list of the words of a command, the handler of the
 * event, in place of the one it had; the empty list takes the handler
 * away. DGX_TCL_OK and the empty result, or out of memory.
 */
int32_t dgxt_on_event(dgxt_ctx_t *x, uint32_t event, dgxt_value_t callback, dgxt_value_t *out);

/*
 * Starts callback, a list of the words of a command, with value as its last
 * word, as a new script at the global level, as the handler of an event
 * starts; the empty list starts nothing. Takes value. DGX_TCL_ERROR for a
 * callback that is no list, or without memory, which the program is told of.
 */
dgx_tcl_status_t dgxt_callback_start(dgx_tcl_t *tcl, dgxt_value_t callback, dgxt_value_t value);

/*
 * A script that a command takes to run later, made while a script runs: a
 * list, which runs as one command, as Tcl runs a list; any other text is
 * compiled by the compiler on the chip, *script then its code, which stays
 * as long as the interpreter, or else is the error that says so. *script
 * is the list, with a reference of its own.
 */
int32_t dgxt_script_list(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *script, dgxt_value_t *out);

/* The context waits until it is woken, for what wait says (DGXT_WAIT_*), from now on. */
void dgxt_ctx_wait(dgxt_ctx_t *x, uint8_t wait, dgxt_time_t due, uint32_t event);

/* The context waits for a time, the deadline its next after next counts from. */
void dgxt_ctx_wait_time(dgxt_ctx_t *x, dgxt_time_t due);

/* The context pauses for ms milliseconds, none below 0, from now, or as after next does from its last deadline. */
void dgxt_ctx_pause(dgxt_ctx_t *x, bool next, int32_t ms);

/*
 * A call that pauses its context returns DGXT_PAUSED and leaves the context
 * not ready. Any integer is a code an exception may have, this one and the
 * two below too: a code of a script that is none of ok, error, return,
 * break and continue is never what a call returns, but comes as a return
 * of no level (other_code() of vm.c), so these three are the executor's
 * alone.
 */
#define DGXT_PAUSED (-2)

/*
 * A command in C whose body has no room on the stack is to be called again
 * with the error, at the next step: what its call returns then, the frame
 * of the command on top and the context ready.
 */
#define DGXT_AGAIN (-3)

/* A command in C asked to run a body or an expression, which has its frame on top: the loop goes on in it. */
#define DGXT_FRAMED (-4)

/* The time since the start in microseconds: dgx_tcl_config_t::uptime_us, or the time of the last dgx_tcl_step(). */
int64_t dgxt_uptime_us(const dgx_tcl_t *tcl);

/*
 * The time of the interpreter in ms: in a dgx_tcl_step(), its now_ms moved
 * on by dgx_tcl_config_t::uptime_us, which the interpreter keeps as its time
 * from then on, its microseconds in now_us; otherwise, and without
 * uptime_us, the time of the last dgx_tcl_step().
 */
uint32_t dgxt_now(dgx_tcl_t *tcl);

/*
 * The time a pause of ms made now ends at, never before ms have passed; for
 * 0 and below, now. It reads the clock as dgxt_now() does. Inside a step
 * whose program has no uptime_us, and outside a step, the pause counts from
 * the time of the last dgx_tcl_step().
 */
dgxt_time_t dgxt_deadline(dgx_tcl_t *tcl, int32_t ms);

/*
 * dgx_tcl_step() of a program whose clock is uptime_us, which has just given
 * at. What it returns less dgx_tcl_t::over_us microseconds is the wait.
 */
int32_t dgxt_step_at(dgx_tcl_t *tcl, int64_t at, uint32_t steps);

/* What dgx_tcl_step_wait() wakes its task with, dgx_tcl_t::waker: dgx_tcl_deinit() frees it. */
typedef struct dgxt_waker
{
    void (*free)(struct dgxt_waker *waker);
} dgxt_waker_t;

/*
 * Context x pauses, at once after it read the clock with dgxt_deadline(): the
 * step that ran it need not read the clock at its end, when x ran last.
 */
static inline void dgxt_now_paused(dgxt_ctx_t *x)
{
    /* a light context runs inside the command of another, which goes on after it */
    if (!x->light) x->tcl->clock_paused = true;
}

/* Frees the timers and the handlers of an interpreter. */
void dgxt_timers_free(dgx_tcl_t *tcl);

/* ---- Variables in the memory of the program, and watches: link.c --------- */

/*
 * A global variable that lives in the memory of the program: its cell holds
 * DGXT_CVAR, obj this record, which goes with the variable when the
 * interpreter ends. A structure has its description; a variable of one
 * value has a field of its own, at the start of its memory.
 */
struct dgxt_cfit;

typedef struct dgxt_clink
{
    uint8_t                *mem;
    const dgx_tcl_struct_t *desc; /* NULL for a variable of one value */
    dgx_tcl_field_t         one;  /* the field of a variable of one value */
    dgx_tcl_changed_func_t  changed;
    void                   *ctx;
    dgx_tcl_before_func_t   before; /* asked before each write, NULL for none */
    /* what asks it, dgxt_before(), set with it, so that a program that gives none leaves that out; NULL for none */
    dgx_tcl_write_t (*ask)(dgx_tcl_t *tcl, struct dgxt_clink *l, void *owner, int field, const struct dgxt_cfit *fit);
    bool asking; /* the function runs: a write it makes is not asked again */
} dgxt_clink_t;

/* field i of a structure linked, or the one field of a variable of one value */
static inline const dgx_tcl_field_t *dgxt_clink_field(const dgxt_clink_t *l, uint32_t i)
{
    return l->desc ? &l->desc->fields[i] : &l->one;
}

/* the value a field holds in memory: a number, or a copy of its text */
dgxt_status_t dgxt_cfield_read(dgxt_mem_t *m, const uint8_t *mem, const dgx_tcl_field_t *f, dgxt_value_t *out);

/* the value of a variable linked: that of its one field, or a structure of the values all its fields hold now */
dgxt_status_t dgxt_clink_read(dgxt_mem_t *m, const dgxt_clink_t *l, dgxt_value_t *out);

/* a value converted for a field: its number, or the text of a string, which lies in the value converted or in the record */
typedef struct dgxt_cfit
{
    union
    {
        int32_t i;
        float   f;
        int64_t wide; /* of a field int64 */
    };
    dgxt_text_t text;
} dgxt_cfit_t;

/* the longest text dgxt_cfield_fit() writes in why, with its NUL */
#define DGXT_CFIT_WHY_MAX 160

typedef enum
{
    DGXT_CFIT_OK,
    DGXT_CFIT_NOMEM,
    DGXT_CFIT_BAD, /* why: "\": expected integer but got \"x\"", the end of the message after the name of the variable */
} dgxt_cfit_status_t;

/* converts a value for a field, as its kind takes it: a number in range, a text that fits; the memory is not touched */
dgxt_cfit_status_t dgxt_cfield_fit(dgxt_mem_t *m, const dgx_tcl_field_t *f, dgxt_value_t v, dgxt_cfit_t *fit, char why[DGXT_CFIT_WHY_MAX]);

/* writes a value converted into a field of memory: whether its bytes changed */
bool dgxt_cfield_put(uint8_t *mem, const dgx_tcl_field_t *f, const dgxt_cfit_t *fit);

/*
 * A variable the program holds, a global one or a field of one, and its
 * watch. A dgx_tcl_var_t kept points to it, and tells it by its number,
 * which no other holding of any interpreter has. The field is kept as
 * text: a variable may hold structures of different types in turn.
 */
typedef struct dgxt_keep
{
    struct dgxt_keep    *next;
    uint32_t             id;
    dgxt_var_t          *var;
    dgxt_value_t         name; /* as the script gave it, held */
    dgx_tcl_watch_func_t fn;   /* NULL while not watched */
    void                *ctx;
    bool                 busy;    /* fn runs: writes it makes do not call it again */
    bool                 gone;    /* let go while functions of watches ran, freed when the last returns */
    uint16_t             flen;    /* the field, 0 for the whole variable */
    char                 field[]; /* with a NUL after it */
} dgxt_keep_t;

/* a record of a variable held, put last among those of the interpreter; NULL without memory */
dgxt_keep_t *dgxt_keep_new(dgx_tcl_t *tcl, dgxt_var_t *var, dgxt_value_t name, const char *field, size_t flen);

/* the record of a handle kept, found among those the interpreter holds: NULL for one let go, or of an interpreter ended */
dgxt_keep_t *dgxt_keep_of(dgx_tcl_t *tcl, const dgx_tcl_var_t *var);

/* lets every holding go, when the interpreter ends */
void dgxt_keeps_free(dgx_tcl_t *tcl);

/*
 * Calls the watches of a global variable after a write: of field, len bytes
 * of its name, or of the whole variable when field is NULL. A write of a
 * field is that of its variable, and a write of the variable that of each
 * of its fields.
 */
void dgxt_notify(dgx_tcl_t *tcl, dgxt_var_t *g, const char *field, size_t len);

/* Tells the program that field of a structure it linked has changed, through the function it gave. */
void dgxt_changed(dgx_tcl_t *tcl, const dgxt_clink_t *l, int field);

/* Writes variable param of a class in owner through the function set of the owner of the interpreter, which tells whether it took the value. */
dgx_tcl_status_t dgxt_owner_set(dgx_tcl_t *tcl, void *owner, uint32_t param, int32_t value);

/*
 * Whether a call of the program, named by call, is refused, the error
 * function of the configuration told why: the functions of watches and of
 * changes, and the output and the error functions of the configuration,
 * run inside the interpreter, which they must not run, load, start or end
 * meanwhile.
 */
bool dgxt_refused_inside(dgx_tcl_t *tcl, const char *call);

/*
 * Tells the error function of the configuration, if there is one, of an
 * error: inside it, as inside the output function, the program must not
 * run, load, start or end the interpreter, which dgxt_refused_inside()
 * refuses.
 */
void dgxt_tell_error(dgx_tcl_t *tcl, const char *message, const char *file, int line, const char *info);

/* Tells the error function why a call of the program is refused, the n parts of the text joined, a NULL as none; returns DGX_TCL_ERROR. */
dgx_tcl_status_t dgxt_refuse(dgx_tcl_t *tcl, const char *const *parts, size_t n);

/*
 * The same for a call that runs scripts or ends the interpreter, which the
 * function of a command in C must not make either: a command never runs a
 * script inside its function, so that the calls of its first entries share
 * one record (dgx_tcl_t::first).
 */
bool dgxt_refused_running(dgx_tcl_t *tcl, const char *call);

/* The global variable of a name, made when new; NULL without memory. */
dgxt_var_t *dgxt_global_make(dgx_tcl_t *tcl, const char *name, size_t len);
/* The same when it is there, else NULL. */
dgxt_var_t *dgxt_global_find(dgx_tcl_t *tcl, const char *name, size_t len);

/*
 * A context of its own, on the stack of C, for a call of the program
 * outside a command: it takes the code of an error and nothing else, which
 * dgxt_ctx_own_end() lets go.
 */
void dgxt_ctx_own(dgx_tcl_t *tcl, dgxt_ctx_t *own);
void dgxt_ctx_own_end(dgxt_ctx_t *own);

/* ---- The compiler on the chip: eval.c ------------------------------------ */

/*
 * Whether the build has the compiler for text that comes while the scripts
 * run: under ESP-IDF the option DGX_TCL_COMPILER says, on a computer it is
 * always there. Without it eval runs only lists, and a command that takes
 * scripts named only when it runs is an error.
 */
#ifndef DGXT_COMPILER
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#ifdef CONFIG_DGX_TCL_COMPILER
#define DGXT_COMPILER 1
#else
#define DGXT_COMPILER 0
#endif
#else
#define DGXT_COMPILER 1
#endif
#endif

/*
 * The nesting of a text the compiler on the chip takes, each level of which
 * takes some hundreds of bytes of the stack of the task: under ESP-IDF the
 * option DGX_TCL_COMPILER_DEPTH, on a computer DGXT_PARSE_DEPTH. A text
 * nested deeper is an error of compiling.
 */
#ifndef DGXT_COMPILER_DEPTH
#ifdef CONFIG_DGX_TCL_COMPILER_DEPTH
#define DGXT_COMPILER_DEPTH CONFIG_DGX_TCL_COMPILER_DEPTH
#else
#define DGXT_COMPILER_DEPTH DGXT_PARSE_DEPTH
#endif
#endif

/*
 * Whether the modules of the firmware leave out their tables of lines:
 * under ESP-IDF the option DGX_TCL_RELEASE says, and the compiler on the
 * chip then makes its modules without them too (dgx_tcl_t::nolines); on a
 * computer they keep them.
 */
#ifndef DGXT_RELEASE
#ifdef CONFIG_DGX_TCL_RELEASE
#define DGXT_RELEASE 1
#else
#define DGXT_RELEASE 0
#endif
#endif

/* The modules compiled while the scripts run that a transient one is kept among, once nothing holds it nor runs its code. */
#define DGXT_MADE_KEEP 4u

/*
 * What the executor calls the compiler on the chip for, through
 * dgx_tcl_t::compiler, which dgx_tcl_init() sets in a build that has it: a
 * build without it links none of it.
 */
typedef struct dgxt_compiler
{
    /*
     * The code of a text, compiled as made says (dgxt_made_t): a DGXT_CODE
     * value of block 0 of its module, found among those compiled before or
     * compiled now; or DGX_TCL_ERROR, the error of compiling in *out, and
     * where it is in *err, whose places are DGXT_COMPILE_NOWHERE when
     * nothing was compiled.
     */
    int32_t (*code)(dgxt_ctx_t *x, dgxt_value_t text, uint8_t made, dgxt_value_t *code, dgxt_compile_error_t *err, dgxt_value_t *out);
    /* nothing holds a module compiled so, nor runs its code in a frame: a transient one may go */
    void (*done)(dgx_tcl_t *tcl, dgxt_module_t *md);
} dgxt_compiler_t;

#if DGXT_COMPILER
extern const dgxt_compiler_t dgxt_compiler;
#endif

/*
 * Compiles a text into a module of the interpreter, as made says, with the
 * name of its file, and loads it: NULL with the error in err, its line
 * counted in the text. One that is not of the program and defines no
 * struct is transient (dgxt_module_t).
 */
dgxt_module_t *dgxt_made_compile(dgx_tcl_t *tcl, const char *name, const char *text, size_t len, uint8_t made, dgxt_compile_error_t *err);

/* Tells the program of the error that ended a context, with its chain of calls, through the error function of the configuration. */
void dgxt_ctx_report(dgx_tcl_t *tcl, const dgxt_ctx_t *x);

/*
 * Loads a module, as dgx_tcl_load() does, into *md; NULL with the reason
 * in why, of cap bytes, when it is refused. The module is put first among
 * those of the interpreter, which free it with themselves.
 */
dgx_tcl_status_t dgxt_module_load(dgx_tcl_t *tcl, const void *bytes, size_t size, dgxt_module_t **md, char *why, size_t cap);

/* Takes a module out of the interpreter and frees it, with its bytes when they are its own. */
void dgxt_module_drop(dgx_tcl_t *tcl, dgxt_module_t *md);

/* The strings PUSH_HEAP pushes, made for every string and list constant of a module; false without memory. */
bool dgxt_module_heap(dgxt_mem_t *m, dgxt_module_t *md);

/*
 * Whether a value runs as one command, as Tcl runs a list: a list made of
 * its elements, or a text that is the one its elements make. *list is then
 * the list, a new reference, else none.
 */
int32_t dgxt_as_command(dgxt_ctx_t *x, dgxt_value_t v, dgxt_value_t *list, dgxt_value_t *out);

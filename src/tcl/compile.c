/*
 * compile.c
 *
 *  The compiler of the Tcl interpreter: scripts parsed into commands and
 *  words are turned into blocks of code for a stack machine, and all the
 *  files given into one module. Here are the words, variables,
 *  expressions, calls, blocks, constants and the layout of the module; the
 *  core commands are compiled in compile_*.c by the table below.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdarg.h>
#include <string.h>

#include "dgx_tcl_priv.h"

#define NONE     UINT32_MAX
#define NOT_LIST (UINT32_MAX - 1)

/* How each core command is compiled: by a function, or as a call; lists has bit i set when word i is read as a list. */
typedef struct
{
    dgxt_compile_fn_t fn;
    uint8_t           lists;
} compiler_t;

static const compiler_t compilers[DGXT_CORE_COUNT] = {
    [DGXT_CORE_SET]      = {dgxt_compile_set,      0      },
    [DGXT_CORE_UNSET]    = {dgxt_compile_unset,    0      },
    [DGXT_CORE_INCR]     = {dgxt_compile_incr,     0      },
    [DGXT_CORE_APPEND]   = {dgxt_compile_append,   0      },
    [DGXT_CORE_GLOBAL]   = {dgxt_compile_global,   0      },
    [DGXT_CORE_INFO]     = {dgxt_compile_info,     0      },
    [DGXT_CORE_EXPR]     = {dgxt_compile_expr,     0      },
    [DGXT_CORE_IF]       = {dgxt_compile_if,       0      },
    [DGXT_CORE_WHILE]    = {dgxt_compile_while,    0      },
    [DGXT_CORE_FOR]      = {dgxt_compile_for,      0      },
    [DGXT_CORE_FOREACH]  = {dgxt_compile_foreach,  0      },
    [DGXT_CORE_BREAK]    = {dgxt_compile_break,    0      },
    [DGXT_CORE_CONTINUE] = {dgxt_compile_continue, 0      },
    [DGXT_CORE_PROC]     = {dgxt_compile_proc,     0      },
    [DGXT_CORE_RETURN]   = {dgxt_compile_return,   0      },
    [DGXT_CORE_CATCH]    = {dgxt_compile_catch,    0      },
    [DGXT_CORE_ERROR]    = {NULL,                  0      },
    [DGXT_CORE_LIST]     = {dgxt_compile_list,     0      },
    [DGXT_CORE_LINDEX]   = {dgxt_compile_lindex,   1u << 1},
    [DGXT_CORE_LLENGTH]  = {dgxt_compile_llength,  1u << 1},
    [DGXT_CORE_LAPPEND]  = {dgxt_compile_lappend,  0      },
    [DGXT_CORE_PUTS]     = {NULL,                  0      },
    [DGXT_CORE_LRANGE]   = {NULL,                  1u << 1},
    [DGXT_CORE_LINSERT]  = {NULL,                  1u << 1},
    [DGXT_CORE_LREPLACE] = {NULL,                  1u << 1},
    [DGXT_CORE_LSET]     = {dgxt_compile_lset,     0      },
    [DGXT_CORE_LSEARCH]  = {NULL,                  0      },
    [DGXT_CORE_LSORT]    = {NULL,                  0      },
    [DGXT_CORE_LREVERSE] = {NULL,                  1u << 1},
    [DGXT_CORE_LREPEAT]  = {NULL,                  0      },
    [DGXT_CORE_LASSIGN]  = {dgxt_compile_lassign,  1u << 1},
    [DGXT_CORE_JOIN]     = {NULL,                  1u << 1},
    [DGXT_CORE_SPLIT]    = {NULL,                  0      },
    [DGXT_CORE_CONCAT]   = {NULL,                  0      },
    [DGXT_CORE_LMAP]     = {dgxt_compile_lmap,     0      },
    [DGXT_CORE_STRING]   = {NULL,                  0      },
    [DGXT_CORE_FORMAT]   = {NULL,                  0      },
    [DGXT_CORE_SCAN]     = {NULL,                  0      },
    [DGXT_CORE_DICT]       = {dgxt_compile_dict,   0      },
    [DGXT_CORE_DICT_PAIRS] = {NULL,                0      },
    [DGXT_CORE_STRUCT]     = {dgxt_compile_struct, 0      },
    [DGXT_CORE_TRY]        = {dgxt_compile_try,    0      },
    [DGXT_CORE_THROW]      = {NULL,                0      },
    [DGXT_CORE_UPVAR]      = {dgxt_compile_upvar,  0      },
    [DGXT_CORE_SWITCH]     = {dgxt_compile_switch, 0      },
    [DGXT_CORE_SWITCH_OPTION] = {NULL,             0      },
    [DGXT_CORE_AFTER]      = {dgxt_compile_after,  0      },
    [DGXT_CORE_UPTIME]     = {NULL,                0      },
    [DGXT_CORE_EVAL]       = {dgxt_compile_eval,   0      },
    [DGXT_CORE_TAILCALL]   = {dgxt_compile_tailcall, 0    },
    [DGXT_CORE_CONST]      = {dgxt_compile_const,  0      },
    [DGXT_CORE_ENUM]       = {dgxt_compile_enum,   0      },
    [DGXT_CORE_UPLEVEL]    = {dgxt_compile_uplevel, 0     },
    [DGXT_CORE_RENAME]     = {dgxt_compile_rename, 0      },
};

/* ---- The compiler's state ----------------------------------------------- */

/* an array that grows */
typedef struct
{
    void    *data;
    uint32_t len, cap;
} vec_t;

#define AT(v, type, i) (((type *)(v).data)[i])

/* a text of the pool: every constant, name and list element, kept once */
typedef struct
{
    const char *bytes;
    uint32_t    len, hash, next;
    uint32_t    konst;      /* its number as a string constant, or NONE */
    uint32_t    list;       /* the list parsed from it, NONE before, NOT_LIST when it is no list */
    uint32_t    cmd, var;   /* its number as a command name and as a variable name, or NONE */
    uint32_t    meth;       /* its number as the name of a subcommand of a class, "label configure", or NONE */
    uint32_t    decl;       /* the path of an instance a module makes (decl_t), or NONE */
    uint32_t    offset;     /* in the module */
    bool        used, proc; /* written to the module; a procedure has this name */
    bool        strct;      /* a struct has this name */
    bool        renamed;    /* rename gives a procedure this name: a command whose words no definition of the files tells */
    uint32_t    script;     /* the code constant of the block compiled of it as a script of after, or NONE */
    uint32_t    ext;        /* a procedure or a struct of this name of a module given (ext_t), or NONE */
    uint32_t    cnst;       /* the last constant of this name, of a file or of the descriptions (cconst_t), or NONE */
} str_t;

/* a list parsed from a text: its elements are texts of the pool, at items[first ..] */
typedef struct
{
    uint32_t text, first, count;
    uint32_t konst, offset;
} lst_t;

typedef struct
{
    uint8_t  kind; /* dgxt_const_kind_t */
    uint32_t ref;  /* a text, a list, a block or cells */
} konst_t;

/* the cells of a constant: count of them from cells[first] on */
typedef struct
{
    uint32_t first, count, konst, offset;
} ccells_t;

typedef struct
{
    uint32_t str, konst;
    uint8_t  kind;
    uint32_t sig; /* a command in C: the signature of its description */
} cname_t;

typedef struct
{
    uint32_t name; /* string: its name, a constant when the module is laid out unless it is left out */
    uint32_t block;
    uint32_t defaults;
    uint8_t  nparams, flags;
    bool     nameless; /* left out of the module when it is laid out */
    uint32_t mdef;     /* a method: its definition (cdef_t); NONE for a procedure */
} cproc_t;

/* a procedure, or a struct, of a module given (opts.units) */
typedef struct
{
    const dgxt_unit_t *u;
    uint32_t           proc; /* the procedure, or NONE for a struct */
} ext_t;

/*
 * A path of an instance: one the files make, by a call of a command of a
 * class with the path written as it is, which they may call anywhere; or
 * one a module given makes, which a path the files make hides.
 */
typedef struct
{
    uint32_t               str;
    const dgx_tcl_class_t *cls;
    uint32_t               file, line; /* where the files make it */
    bool                   own;        /* the files make it */
    uint32_t               k;          /* an object of a class of the files: the class, cls NULL; else NONE */
} decl_t;

/* a call of a path the files did not make before it */
typedef struct
{
    uint32_t str, file, line;
} pcall_t;

/*
 * The paths and the names of objects the files make, found by a first
 * compiling that met a call of one made only after it: the second
 * compiling knows them from the start. Their texts are copies. And for
 * each class of the files, by its number among them, whether the first
 * compiling compiled a call new or create of its family.
 */
typedef struct
{
    char                  *text;
    uint32_t               len, file, line;
    const dgx_tcl_class_t *cls;
    uint32_t               k;
} prior_t;

typedef struct
{
    prior_t *paths;
    uint32_t count, cap;
    uint8_t *created;
    uint32_t nclasses;
} priors_t;

/* a call of a command that is no core command, checked when all files are compiled; a callback, nwords its words with the one added */
typedef struct
{
    uint32_t str, file, line;
    uint32_t nwords; /* a callback that names a procedure: the words it gives it; 0 for a call */
} call_t;

typedef struct
{
    uint32_t addr, depth; /* NONE until bound, or until a jump gives the depth */
} label_t;

typedef struct
{
    uint32_t at, label; /* the u16 of a target at code[at] */
} fixup_t;

typedef struct
{
    uint32_t start, end, target, target2, depth;
    uint8_t  kind;
    uint8_t  what; /* INFO: dgxt_info_t; target is a label or DGXT_COMP_NO_LABEL */
    uint16_t line; /* CATCH, INFO: the line of its script, from the line of the block */
} crange_t;

typedef enum
{
    C_LOOP,
    C_CATCH,
} construct_kind_t;

typedef struct
{
    uint8_t  kind;
    uint32_t brk, cont, depth;
} construct_t;

/* a block of code compiled */
typedef struct
{
    uint8_t  kind;
    uint32_t file, line, name, parent, stack, source;
    uint8_t  nlocals;
    /* a body or an expression whose variables are found by their names when it runs: DGXT_BLOCK_NAMED */
    bool     named;
    vec_t    code, lines, ranges, locals, cmds; /* uint8_t, dgxt_line_t, dgxt_range_t, uint16_t, dgxt_cmdmap_t */
    uint32_t at_code, at_lines, at_cmds;
    uint32_t proc; /* the procedure whose block it is, when the module is laid out; NONE for none */
} cblock_t;

/* locals without names a construct keeps for itself: count of them from slot on, taken while busy */
typedef struct
{
    uint8_t slot, count;
    bool    busy;
} hidden_t;

/* a block of code being compiled; one inside another while a procedure is compiled inside a script */
typedef struct builder
{
    struct builder *outer;
    uint32_t        block;
    uint8_t         kind;
    uint32_t        file, line;
    vec_t           code, lines, ranges, labels, fixups, constructs, locals; /* locals: texts */
    vec_t           cmds, done; /* with the text kept: dgxt_cmdmap_t of the commands as they begin, and their numbers as they end */
    vec_t           hidden;     /* a procedure: hidden_t of its locals without names */
    uint32_t        depth, max;
    bool            reachable;
    uint32_t        last_push; /* where the last instruction began if it was a push, else NONE */
    uint32_t        last_call; /* where it began if it was a call of a command in C that leaves its result (INVOKE_C...), else NONE */
    uint32_t        barrier;   /* the last address a label, a range or a line was set at */
    uint32_t        cmd_pos;   /* the command being compiled, or NONE */
    uint32_t        cmd_stop;  /* and the end of its text */
    uint32_t        catches;   /* catches open */
    uint32_t        bodies;    /* scripts and expressions of words being compiled in place: none at the level Tcl evaluates directly */
    uint32_t        evals;     /* scripts Tcl compiles when their command runs being compiled in place: as outside a procedure */
    uint8_t         nparams;   /* a procedure: its parameters, its first locals */
    bool            writes;    /* a procedure: a body run in its frame writes one of its parameters */
    bool            finds;     /* a procedure: it names variables by values known only when it runs (dgxt_comp_finds_vars()) */
    bool            named;     /* the body of uplevel: it runs in a frame the compiler does not know, not in that of the code around it */
    uint32_t        globals[(DGXT_MAX_LOCALS + 31) / 32]; /* a procedure: its locals global names, as they may be global variables */
} builder_t;

typedef struct chunk
{
    struct chunk *next;
    size_t        size;
} chunk_t;

/*
 * A class the files define, by oo::class create at the top level of a
 * file: its name, a text of the pool, where it is made, and its base as
 * superclass names it, a text of the pool or NONE, and where. Once all
 * files are read: its base, NONE for none; its number, after its base; the
 * class at the top of its family; whether the scripts make the objects of
 * its family, and of the class at the top whether the code compiled so far
 * calls new or create of it; its definitions in the order written, from
 * defs of corder on; its variables, cvar_t from vars on; those of the
 * object, its base's first, cparam_t from params on. Once laid out: the
 * constant of its name, and where its first values, its places and their
 * names lie.
 */
typedef struct
{
    uint32_t name, file, pos;
    uint32_t base_name, base_file, base_pos;
    uint32_t base, number, root;
    bool     objects, created;
    uint32_t defs, ndefs, vars, nvars, params, nparams;
    uint32_t ctor_file, ctor_pos; /* its constructor, NONE for none */
    uint32_t ctor_args;           /* where the arguments of its constructor are written, NONE for none */
    uint32_t dtor_file, dtor_pos; /* its destructor, NONE for none */
    uint32_t ctor_def, dtor_def;  /* of a class of objects, the definitions of its own constructor and destructor (cdef_t), NONE for none */
    uint32_t konst, at_params, at_slots, at_names;
    /*
     * A class at the top of its family whose base superclass names a class in C with a constructor, of a set or of the
     * descriptions: that class, which makes the objects of the family in C and gives them its methods; and the name of
     * its constructor (DGXT_NAME_METHOD) once the classes are resolved. NULL and NONE for any other class.
     */
    const dgx_tcl_class_t *cbase;
    uint32_t               cbase_link;
} cclass_t;

/* the definitions of a class the compiler keeps, cdef_t */
typedef enum
{
    CDEF_METHOD,
    CDEF_EXPORT,
    CDEF_UNEXPORT,
    CDEF_VARIABLE,
    CDEF_CTOR, /* the constructor of a class of objects, a procedure as a method is */
    CDEF_DTOR, /* its destructor */
} cdef_kind_t;

/*
 * A definition of class cls, in the order the files write them: a method,
 * export or unexport of a name, or a variable; its name, a text of the
 * pool, and where it lies, of a method the command method. A method: its
 * procedure once it is compiled, and the name of kind DGXT_NAME_OWN that
 * calls it once one does; NONE before.
 */
typedef struct
{
    uint32_t cls;
    uint8_t  kind; /* cdef_kind_t */
    uint32_t name, file, pos;
    uint32_t proc, own;
    uint32_t next; /* the name of kind DGXT_NAME_NEXT that next calls it by, made at its first use; NONE before */
} cdef_t;

/* a variable a class declares: its name, a text of the pool; DGXT_CFORM_PARAM and its number in the owner, or DGXT_CFORM_FIELD and the field's */
typedef struct
{
    uint32_t name;
    uint8_t  form;
    uint32_t number;
} cvar_t;

/* a variable of an object in the owner: its name, a text of the pool */
typedef struct
{
    uint32_t name;
} cparam_t;

/*
 * a name of a method two classes of the family of root take otherwise, which has a place in their tables; its
 * DGXT_NAME_SLOT name, or NONE; and the name of the method in C of the name (DGXT_NAME_METHOD), which a class of a
 * family below a class in C that defines no method of the name has in the place, or NONE
 */
typedef struct
{
    uint32_t root, name, link, cname;
} cslot_t;

/* a value the constructor of class cls gives its variable number */
typedef struct
{
    uint32_t cls, number;
    int32_t  value;
} cset_t;

/* a name a declaration of file gives to a set of names */
typedef struct
{
    uint32_t    file;
    const char *set;
    uint32_t    name;
} dname_t;

/* a word of a declaration, for -p: a text of the pool, a number, or a method by its definition */
#define DVAL_TEXT   0u
#define DVAL_NUMBER 1u
#define DVAL_METHOD 2u
typedef struct
{
    uint8_t  kind;
    uint32_t value;
} dval_t;

/* a declaration of class cls, its words dval_t from first on */
typedef struct
{
    const dgxt_tcmd_decl_t *decl;
    uint32_t                cls, first, count;
} cdecl_t;

/*
 * A constant, which the compiler puts in place of its name: of a file, by
 * the command const at its top level, or of the descriptions, by their
 * lines const and the members of their enums. Its name and its value are
 * texts of the pool; num is its number, DGXT_NUM_NONE for a text that is
 * none. next: the one before it of the same name, or NONE.
 */
typedef struct
{
    uint32_t   name, text, next;
    uint32_t   file; /* NONE for one of the descriptions */
    uint32_t   pos;  /* where the command const begins */
    dgxt_num_t num;
    /* of the descriptions, a name of two values, a constant and members of enums or members of two: no value for $name */
    bool ambiguous;
    /* of the descriptions, a member of an enum and no line const: a name the scripts declare takes its place */
    bool member;
} cconst_t;

/* an enum a file gives by its line enum at the top level: of the descriptions' enum e, its members fmembers[first] on */
typedef struct
{
    uint32_t file, pos, e, first, count;
} fenum_t;

/* a member of an enum a file gives: its name, a text of the pool, and its number */
typedef struct
{
    uint32_t name;
    int32_t  number;
} fmember_t;

/* a phrase, a word of the kind phrase: the name of its class, or NONE, and its text, of the pool, and where it is first */
typedef struct
{
    uint32_t cls, text, file, line;
} cphrase_t;

/* a call that has phrases: the name of its class, or NONE, its place, and the lists of its words, for opts.phrase_calls */
typedef struct
{
    const dgx_tcl_command_t *d;
    const char              *phrases, *words;
    uint32_t                 cls, file, line;
} cpcall_t;

struct dgxt_comp
{
    dgxt_mem_t           *m;
    const dgxt_source_t  *files;
    uint32_t              nfiles, file;
    dgxt_compile_opts_t   opts;
    dgxt_compile_error_t *err;
    bool                  failed;

    dgxt_parse_t p;
    vec_t        words, parts, nodes, marks; /* marks: four per node of an expression, below */
    uint32_t     line_pos, line_no;          /* a place of the file and its line, to count lines from */
    uint32_t     line_fixed;                 /* the line errors are told at while a text that is no source is compiled, else NONE */
    uint32_t     text_pos, text_no;          /* a place of that text and the line its code is said to be at, to count lines from */
    uint32_t     ncmds;                      /* the commands compiled so far */
    uint32_t     top_pos, top_stop;          /* the command at the top level of the file being compiled, and the end of its text */
    uint32_t     body_pos;                   /* the word of the body of a loop Tcl runs uncompiled being compiled, or NONE */
    uint8_t      body_info;                  /* what an error says of it, a dgxt_info_t */

    uint32_t source; /* with the text kept: the constant of the text of the file being compiled */
    bool     all_names; /* a procedure may be looked for by a name that is no word written in the module */
    /*
     * A first compiling of files with classes, which takes every family for
     * one of objects until it has found the calls new and create the code
     * makes: its errors of a class of objects are none, and the files are
     * compiled again. later: a first compiling met a name an object the
     * files make after it may have, which the files compiled again know.
     */
    bool survey, later;
    /*
     * guess: a first compiling of files with classes that takes each
     * family below no class in C for one of owners, which it is unless the
     * code makes objects of it; made: it met new or create of such a
     * family, and the files are compiled again knowing it. An error such a
     * family gives that a family of objects would not, of its kind, is
     * kept, the first, and the compiling goes on, the variables of the
     * classes taken for locals from then on: the error of the files when
     * no family is of objects, told so. missed: a compiling after it met
     * new or create of a family it took for one of owners.
     */
    bool                  guess, made, missed, told;
    dgxt_compile_error_t *kept;

    chunk_t   *chunks;
    char      *free_at;
    size_t     free_left;
    vec_t      strs, buckets; /* buckets: uint32_t heads of chains */
    vec_t      lists, items;  /* items: uint32_t texts */
    vec_t      cellsets, cells; /* ccells_t, dgxt_ucell_t */
    vec_t      consts, names, procs, defaults, blocks, calls, scratch;
    vec_t      exts;          /* ext_t */
    vec_t      decls, pcalls; /* decl_t, pcall_t */
    vec_t      pwords;        /* call_t of the procedures words of the kind proc name, checked when all files are compiled */
    vec_t      udecls;        /* dgxt_decl_t of the paths the files make, for the module */
    builder_t *b;
    /* the paths a first compiling found, or NULL */
    const priors_t *priors;
    /*
     * The classes (cclass_t), their definitions (cdef_t) and these by
     * class (corder, uint32_t), their variables (cvar_t, cparam_t), the
     * places of the families (cslot_t), the first values their
     * constructors give (cset_t); the declarations of the files (cdecl_t,
     * dval_t, dname_t). The definition of the method being compiled, or
     * NONE; the class whose bases' files a constant or an enum seen may
     * come from too, or NONE; the class the last oo::class create of the
     * file being compiled made, NONE before one. The fields of the owner
     * the methods read, by their numbers, and for each the name the module
     * reads it by (DGXT_NAME_FIELD), or NONE; whether an owner is known,
     * and the variables it holds.
     */
    vec_t    classes, cdefs, corder, cvars, cparams, cslots, csets, cdecls, dvals, dnames, vfields;
    uint32_t mdef, sight, last_class;
    /*
     * The constants (cconst_t): of the descriptions, then those of the
     * files, all read before any is compiled. A command const or enum of
     * each file that the reading refused: two uint32_t for each file, where
     * it is, NONE for none, and why, a text of the pool; the reason of the
     * last one refused.
     */
    vec_t    cconsts, cbad;
    uint32_t const_why; /* a text of the pool */
    /* the enums the files give (fenum_t), and their members (fmember_t) */
    vec_t fenums, fmembers;
    /*
     * The phrases (cphrase_t) by their numbers, and how many words have
     * been one so far. pclass is the class whose method or constructor is
     * compiled, or NONE: the scripts in it, which run at the global level,
     * have its phrases too.
     */
    vec_t    phrases, phcalls; /* cphrase_t, cpcall_t */
    uint32_t pwritten, pclass;
    const char *const *ofields;
    uint32_t           nofields, onparams;
    bool               owned;
};

/* ---- Errors ------------------------------------------------------------- */

static uint32_t line_of(dgxt_comp_t *c, uint32_t pos)
{
    if (c->line_fixed != NONE) return c->line_fixed;
    if (pos > c->p.len) pos = c->p.len;
    /* from the last place asked for, which is near: going back after a body is as cheap as going on */
    if (pos < c->line_pos) c->line_no -= dgxt_parse_newlines(&c->p, pos, c->line_pos);
    else c->line_no += dgxt_parse_newlines(&c->p, c->line_pos, pos);
    c->line_pos = pos;
    return c->line_no;
}

/*
 * The line the code compiled from pos is said to be at, which the chain of
 * calls of an error counts from. In a text that is no source it counts the
 * newlines of the text from the line the text begins on, as Tcl counts the
 * lines of a script it is given; an error of compiling is told at the line
 * of the file (line_of()).
 */
static uint32_t code_line(dgxt_comp_t *c, uint32_t pos)
{
    if (c->line_fixed == NONE) return line_of(c, pos);
    if (pos > c->p.len) pos = c->p.len;
    if (pos < c->text_pos) c->text_no -= dgxt_parse_newlines(&c->p, pos, c->text_pos);
    else c->text_no += dgxt_parse_newlines(&c->p, c->text_pos, pos);
    c->text_pos = pos;
    return c->text_no;
}

/* starts an error at pos: false when one is there already; the text is then added by err_put */
static bool err_begin(dgxt_comp_t *c, uint32_t pos)
{
    if (c->failed) return false;
    dgxt_compile_error_t *e = c->err;
    /* places in the source, not in a text that is no source */
    bool placed = c->p.src && c->line_fixed == NONE;
    c->failed   = true;
    e->file     = c->file;
    e->line     = c->p.src ? line_of(c, pos) : 0;
    e->text[0]  = 0;
    e->perr     = DGXT_PERR_NONE;
    e->info     = 0;

    e->cmd = e->cmd_end = e->top = e->top_end = e->at = e->expr = e->expr_end = e->body = DGXT_COMPILE_NOWHERE;
    if (!placed) return true;
    if (c->b && c->b->cmd_pos != NONE) e->cmd = c->b->cmd_pos, e->cmd_end = c->b->cmd_stop;
    e->top     = c->top_pos;
    e->top_end = c->top_stop;
    e->body    = c->body_pos;
    e->info    = c->body_info;
    return true;
}

static void err_put(dgxt_comp_t *c, const char *text, size_t len)
{
    size_t n = strlen(c->err->text);
    for (size_t i = 0; i < len && n + 1 < DGXT_COMPILE_ERROR_MAX; i++)
        c->err->text[n++] = text[i];
    c->err->text[n] = 0;
}

bool dgxt_comp_fail(dgxt_comp_t *c, uint32_t pos, ...)
{
    if (!err_begin(c, pos)) return false;
    va_list ap;
    va_start(ap, pos);
    for (const char *s; (s = va_arg(ap, const char *));)
        err_put(c, s, strlen(s));
    va_end(ap);
    return false;
}

/* an error that quotes a text */
static bool fail_quoting(dgxt_comp_t *c, uint32_t pos, const char *before, const char *text, size_t len, const char *after)
{
    if (!err_begin(c, pos)) return false;
    err_put(c, before, strlen(before));
    err_put(c, text, len);
    err_put(c, after, strlen(after));
    return false;
}

/*
 * An error a family of owners gives where a family of objects would not,
 * of its kind: kind_guessing() before it is made, kind_end() after. In a
 * first compiling that takes the families for ones of owners
 * (dgxt_comp_t::guess) the error is kept, the first only, and kind_end()
 * is true: the compiling goes on, the family being of objects if the code
 * makes one. Else it is the error, and kind_end() false.
 */
static bool kind_guessing(const dgxt_comp_t *c)
{
    return c->guess && !c->failed;
}

static bool oom(dgxt_comp_t *c);

static bool kind_end(dgxt_comp_t *c, bool guessing)
{
    /* out of memory, which may leave the arrays of the parser behind, ends any compiling */
    if (!guessing || !c->failed || !strcmp(c->err->text, "out of memory")) return false;
    c->failed = false;
    if (!c->kept) {
        c->kept = dgxt_alloc(c->m, sizeof *c->kept);
        if (!c->kept) return oom(c);
        *c->kept = *c->err;
    }
    return true;
}

static uint32_t here_pos(const dgxt_comp_t *c)
{
    return c->b && c->b->cmd_pos != NONE ? c->b->cmd_pos : 0;
}

static bool oom(dgxt_comp_t *c)
{
    return dgxt_comp_fail(c, here_pos(c), "out of memory", NULL);
}

bool dgxt_comp_failed(const dgxt_comp_t *c)
{
    return c->failed;
}

static bool internal(dgxt_comp_t *c, const char *what)
{
    return dgxt_comp_fail(c, here_pos(c), "internal error of the compiler: ", what, NULL);
}

/* the error of the last parse */
static bool parse_fail(dgxt_comp_t *c)
{
    if (!err_begin(c, c->p.err_pos)) return false;
    dgxt_parse_error(&c->p, c->err->text, DGXT_COMPILE_ERROR_MAX);
    c->err->perr = (uint8_t)c->p.err;
    if (c->err->cmd != DGXT_COMPILE_NOWHERE) c->err->at = c->p.err_pos;
    return false;
}

bool dgxt_comp_wrong_args(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    char text[DGXT_USAGE_MAX];
    dgxt_core_usage((dgxt_core_t)cmd->core, text);
    return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0), text, NULL);
}

/* ---- Memory ------------------------------------------------------------- */

static bool vec_room(dgxt_comp_t *c, vec_t *v, size_t elem, size_t more)
{
    if (more <= v->cap - v->len) return true;
    size_t cap = v->cap ? v->cap : 8;
    while (cap - v->len < more) {
        if (cap > UINT32_MAX / 2 || cap > SIZE_MAX / 2 / elem) return oom(c);
        cap *= 2;
    }
    void *d = dgxt_alloc(c->m, cap * elem);
    if (!d) return oom(c);
    if (v->len) memcpy(d, v->data, (size_t)v->len * elem);
    if (v->data) dgxt_free(c->m, v->data, (size_t)v->cap * elem);
    v->data = d;
    v->cap  = (uint32_t)cap;
    return true;
}

static void vec_free(dgxt_comp_t *c, vec_t *v, size_t elem)
{
    if (v->data) dgxt_free(c->m, v->data, (size_t)v->cap * elem);
    v->data = NULL;
    v->len = v->cap = 0;
}

#define PUSH(c, v, type, value) (vec_room((c), &(v), sizeof(type), 1) && ((((type *)(v).data)[(v).len++] = (value)), true))

/* bytes that stay where they are until the compiling ends */
static char *keep(dgxt_comp_t *c, size_t n)
{
    if (n > c->free_left) {
        size_t size = n > 512 ? n : 512;
        if (size > SIZE_MAX - sizeof(chunk_t)) return oom(c), NULL;
        chunk_t *k = dgxt_alloc(c->m, sizeof *k + size);
        if (!k) return oom(c), NULL;
        k->next      = c->chunks;
        k->size      = size;
        c->chunks    = k;
        c->free_at   = (char *)(k + 1);
        c->free_left = size;
    }
    char *p = c->free_at;
    c->free_at += n;
    c->free_left -= n;
    return p;
}

/* ---- Texts and constants ------------------------------------------------ */

static uint32_t hash_of(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;
}

static bool rehash(dgxt_comp_t *c)
{
    uint32_t n  = c->buckets.cap ? c->buckets.cap * 2 : 64;
    vec_t    nb = {0};
    if (!vec_room(c, &nb, sizeof(uint32_t), n)) return false;
    nb.len = nb.cap;
    for (uint32_t i = 0; i < nb.len; i++)
        AT(nb, uint32_t, i) = NONE;
    for (uint32_t i = 0; i < c->strs.len; i++) {
        str_t   *s          = &AT(c->strs, str_t, i);
        uint32_t b          = s->hash & (nb.len - 1);
        s->next             = AT(nb, uint32_t, b);
        AT(nb, uint32_t, b) = i;
    }
    vec_free(c, &c->buckets, sizeof(uint32_t));
    c->buckets = nb;
    return true;
}

/* the text in the pool, added when new */
static bool intern(dgxt_comp_t *c, const char *text, size_t len, uint32_t *index)
{
    if (len >= UINT32_MAX) return oom(c);
    uint32_t h = hash_of(text, len);
    if (c->buckets.len)
        for (uint32_t i = AT(c->buckets, uint32_t, h &(c->buckets.len - 1)); i != NONE; i = AT(c->strs, str_t, i).next) {
            const str_t *s = &AT(c->strs, str_t, i);
            if (s->hash == h && s->len == len && !memcmp(s->bytes, text, len)) {
                *index = i;
                return true;
            }
        }
    if (c->strs.len >= c->buckets.len && !rehash(c)) return false;
    if (!vec_room(c, &c->strs, sizeof(str_t), 1)) return false;
    char *bytes = keep(c, len + 1);
    if (!bytes) return false;
    memcpy(bytes, text, len);
    bytes[len]            = 0;
    uint32_t i            = c->strs.len++;
    uint32_t b            = h & (c->buckets.len - 1);
    AT(c->strs, str_t, i) = (str_t){
        .bytes = bytes, .len = (uint32_t)len, .hash = h, .next = AT(c->buckets, uint32_t, b), .konst = NONE, .list = NONE, .cmd = NONE, .var = NONE};
    AT(c->strs, str_t, i).script = NONE;
    AT(c->strs, str_t, i).ext    = NONE;
    AT(c->strs, str_t, i).meth   = NONE;
    AT(c->strs, str_t, i).decl   = NONE;
    AT(c->strs, str_t, i).cnst   = NONE;
    AT(c->buckets, uint32_t, b)  = i;
    *index                       = i;
    return true;
}

/* the text in the pool, NONE when it is not there */
static uint32_t find_str(const dgxt_comp_t *c, const char *text, size_t len)
{
    if (!c->buckets.len) return NONE;
    uint32_t h = hash_of(text, len);
    for (uint32_t i = AT(c->buckets, uint32_t, h &(c->buckets.len - 1)); i != NONE; i = AT(c->strs, str_t, i).next) {
        const str_t *s = &AT(c->strs, str_t, i);
        if (s->hash == h && s->len == len && !memcmp(s->bytes, text, len)) return i;
    }
    return NONE;
}

static bool sees_file(const dgxt_comp_t *c, uint32_t k, uint32_t file);

static builder_t *frame_builder(const dgxt_comp_t *c);

/*
 * Whether the code being compiled declares name s, a text of the pool: a
 * variable of the class of the method, or a local of the procedure. A
 * local that has the name of a member of an enum is a parameter, or stands
 * for a variable of an object: any other would be a write of a constant,
 * an error.
 */
static bool declared_here(const dgxt_comp_t *c, uint32_t s)
{
    if (c->mdef != NONE) {
        const cclass_t *k = &AT(c->classes, cclass_t, AT(c->cdefs, cdef_t, c->mdef).cls);
        for (uint32_t i = 0; i < k->nvars; i++)
            if (AT(c->cvars, cvar_t, k->vars + i).name == s) return true;
    }
    const builder_t *b = c->b ? frame_builder(c) : NULL;
    for (uint32_t i = 0; b && b->kind == DGXT_BLOCK_PROC && i < b->locals.len; i++)
        if (AT(b->locals, uint32_t, i) == s) return true;
    return false;
}

/*
 * The constant of a name, ::name too, that the file being compiled sees:
 * its own or one of the descriptions, and in a method of a class one of
 * the files that make the classes above it; NULL for none. A constant of
 * a file is found before a member of an enum of the descriptions, which
 * was added before it, and so is a variable the code declares, unless the
 * name is global, or begins with ::.
 */
static const cconst_t *const_seen(const dgxt_comp_t *c, const char *name, size_t len, bool global)
{
    if (!c->cconsts.len) return NULL;
    while (len >= 2 && name[0] == ':' && name[1] == ':')
        name += 2, len -= 2, global = true;
    uint32_t s = find_str(c, name, len);
    for (uint32_t i = s == NONE ? NONE : AT(c->strs, str_t, s).cnst; i != NONE; i = AT(c->cconsts, cconst_t, i).next) {
        const cconst_t *k = &AT(c->cconsts, cconst_t, i);
        if (k->member) return !global && declared_here(c, s) ? NULL : k;
        if (k->file == NONE || k->file == c->file || (c->sight != NONE && sees_file(c, c->sight, k->file))) return k;
    }
    return NULL;
}

static const cconst_t *const_named(const dgxt_comp_t *c, const char *name, size_t len)
{
    return const_seen(c, name, len, false);
}

static bool new_const(dgxt_comp_t *c, uint8_t kind, uint32_t ref, uint32_t *k)
{
    if (c->consts.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, here_pos(c), "too many constants in a module (more than 65535)", NULL);
    *k = c->consts.len;
    return PUSH(c, c->consts, konst_t, ((konst_t){kind, ref}));
}

static bool str_const(dgxt_comp_t *c, uint32_t s, uint16_t *k)
{
    uint32_t n = AT(c->strs, str_t, s).konst;
    if (n == NONE) {
        if (!new_const(c, DGXT_CONST_STR, s, &n)) return false;
        AT(c->strs, str_t, s).konst = n;
    }
    *k = (uint16_t)n;
    return true;
}

static bool text_const(dgxt_comp_t *c, const char *text, size_t len, uint16_t *k)
{
    uint32_t s;
    return intern(c, text, len, &s) && str_const(c, s, k);
}

/* parses text s as a list, once: *list is the list, or NOT_LIST with the error in *e */
static bool parse_list(dgxt_comp_t *c, uint32_t s, uint32_t *list, dgxt_error_t *e)
{
    str_t *t  = &AT(c->strs, str_t, s);
    e->status = DGXT_OK;
    if (t->list != NONE && t->list != NOT_LIST) {
        *list = t->list;
        return true;
    }
    dgxt_value_t v;
    if (dgxt_str_new(c->m, t->bytes, t->len, &v) != DGXT_OK) return oom(c);
    dgxt_status_t st = dgxt_list_get(c->m, &v, e);
    if (st == DGXT_ERR_NOMEM) {
        dgxt_drop(c->m, v);
        return oom(c);
    }
    if (st != DGXT_OK) {
        dgxt_drop(c->m, v);
        AT(c->strs, str_t, s).list = NOT_LIST;
        *list                      = NOT_LIST;
        return true;
    }
    uint32_t first = c->items.len, count = (uint32_t)dgxt_list_count(v);
    bool     ok = vec_room(c, &c->lists, sizeof(lst_t), 1);
    for (uint32_t i = 0; ok && i < count; i++) {
        dgxt_text_t text;
        uint32_t    item;
        dgxt_text_peek(dgxt_list_item(v, i), &text);
        ok = intern(c, text.bytes, text.len, &item) && PUSH(c, c->items, uint32_t, item);
    }
    dgxt_drop(c->m, v);
    if (!ok) return false;
    *list                               = c->lists.len;
    AT(c->lists, lst_t, c->lists.len++) = (lst_t){.text = s, .first = first, .count = count, .konst = NONE};
    AT(c->strs, str_t, s).list          = *list;
    return true;
}

/* a constant list of text s; *k is NONE when the text is no list */
static bool list_const(dgxt_comp_t *c, uint32_t s, uint32_t *k)
{
    uint32_t     list;
    dgxt_error_t e;
    *k = NONE;
    if (!parse_list(c, s, &list, &e)) return false;
    if (list == NOT_LIST) return true;
    if (AT(c->lists, lst_t, list).konst == NONE) {
        uint32_t n;
        if (!new_const(c, DGXT_CONST_LIST, list, &n)) return false;
        AT(c->lists, lst_t, list).konst = n;
    }
    *k = AT(c->lists, lst_t, list).konst;
    return true;
}

/* the constant of count cells, the same constant for the same cells */
static bool cells_const(dgxt_comp_t *c, const dgxt_ucell_t *cells, uint32_t count, uint16_t *k)
{
    for (uint32_t i = 0; i < c->cellsets.len; i++) {
        const ccells_t *set = &AT(c->cellsets, ccells_t, i);
        if (set->count == count && !memcmp(&AT(c->cells, dgxt_ucell_t, set->first), cells, count * sizeof *cells)) {
            *k = (uint16_t)set->konst;
            return true;
        }
    }
    uint32_t first = c->cells.len, n;
    if (!vec_room(c, &c->cells, sizeof *cells, count) || !vec_room(c, &c->cellsets, sizeof(ccells_t), 1) ||
        !new_const(c, DGXT_CONST_CELLS, c->cellsets.len, &n))
        return false;
    memcpy(&AT(c->cells, dgxt_ucell_t, first), cells, count * sizeof *cells);
    c->cells.len += count;
    AT(c->cellsets, ccells_t, c->cellsets.len++) = (ccells_t){first, count, n, 0};
    *k                                           = (uint16_t)n;
    return true;
}

bool dgxt_comp_list_const(dgxt_comp_t *c, const char *text, size_t len, uint32_t *k)
{
    uint32_t s;
    return intern(c, text, len, &s) && list_const(c, s, k);
}

bool dgxt_comp_dict_const(dgxt_comp_t *c, const char *text, size_t len, uint32_t *k)
{
    uint32_t     s, list;
    dgxt_error_t e;
    *k = NONE;
    if (!intern(c, text, len, &s) || !parse_list(c, s, &list, &e)) return false;
    if (list == NOT_LIST) return true;
    const lst_t *l = &AT(c->lists, lst_t, list);
    if (l->count % 2) return true;
    /* the elements are texts of the pool: a key written twice is the same text */
    for (uint32_t i = 0; i < l->count; i += 2)
        for (uint32_t j = i + 2; j < l->count; j += 2)
            if (AT(c->items, uint32_t, l->first + i) == AT(c->items, uint32_t, l->first + j)) return true;
    return list_const(c, s, k);
}

bool dgxt_comp_code_list(dgxt_comp_t *c, int32_t code, const char *words, size_t len, uint16_t *k)
{
    char   num[DGXT_NUM_TEXT_MAX];
    size_t n = dgxt_num_int_text(code, num);
    if (len > SIZE_MAX / 2) return oom(c);
    c->scratch.len = 0;
    if (!vec_room(c, &c->scratch, 1, n + 1 + len + 1)) return false;
    char *at = c->scratch.data;
    memcpy(at, num, n);
    if (len) {
        at[n] = ' ';
        memcpy(at + n + 1, words, len);
        n += 1 + len;
    }
    uint32_t list;
    if (!dgxt_comp_list_const(c, at, n, &list)) return false;
    if (list == NONE) return internal(c, "words that are no list");
    *k = (uint16_t)list;
    return true;
}

bool dgxt_comp_split(dgxt_comp_t *c, const char *text, size_t len, uint32_t pos, uint32_t *list)
{
    uint32_t     s;
    dgxt_error_t e;
    if (!intern(c, text, len, &s)) return false;
    if (AT(c->strs, str_t, s).list == NOT_LIST) {
        /* parsed before and found wrong: parse again for the message */
        AT(c->strs, str_t, s).list = NONE;
    }
    if (!parse_list(c, s, list, &e)) return false;
    if (*list != NOT_LIST) return true;
    char   msg[DGXT_ERROR_TEXT_MAX];
    size_t n = dgxt_error_text(&e, msg);
    return fail_quoting(c, pos, "", msg, n, "");
}

uint32_t dgxt_comp_split_count(const dgxt_comp_t *c, uint32_t list)
{
    return AT(c->lists, lst_t, list).count;
}

const char *dgxt_comp_split_item(const dgxt_comp_t *c, uint32_t list, uint32_t i, size_t *len)
{
    const str_t *s = &AT(c->strs, str_t, AT(c->items, uint32_t, AT(c->lists, lst_t, list).first + i));
    *len           = s->len;
    return s->bytes;
}

bool dgxt_comp_name(dgxt_comp_t *c, const char *name, size_t len, dgxt_name_kind_t kind, uint16_t *index)
{
    uint32_t s;
    if (!intern(c, name, len, &s)) return false;
    str_t    *t    = &AT(c->strs, str_t, s);
    uint32_t *slot = kind == DGXT_NAME_COMMAND ? &t->cmd : kind == DGXT_NAME_METHOD ? &t->meth : &t->var;
    uint32_t  n    = *slot;
    if (n == NONE) {
        if (c->names.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, here_pos(c), "too many names in a module (more than 65535)", NULL);
        n = c->names.len;
        /* its constant is made when the module is laid out: the name of a procedure left out has none */
        if (!PUSH(c, c->names, cname_t, ((cname_t){s, NONE, (uint8_t)kind, 0}))) return false;
        t     = &AT(c->strs, str_t, s);
        slot  = kind == DGXT_NAME_COMMAND ? &t->cmd : kind == DGXT_NAME_METHOD ? &t->meth : &t->var;
        *slot = n;
    }
    *index = (uint16_t)n;
    return true;
}

/* ---- Parsing ------------------------------------------------------------ */

/* an array of the parser twice as large, or cap entries at first; all it held is kept */
static bool grow(dgxt_comp_t *c, vec_t *v, size_t elem, uint32_t cap)
{
    if (v->cap) {
        if (v->cap > UINT32_MAX / 2) return oom(c);
        cap = v->cap * 2;
    }
    if (cap > SIZE_MAX / elem) return oom(c);
    void *d = dgxt_alloc(c->m, (size_t)cap * elem);
    if (!d) return oom(c);
    if (v->data) {
        memcpy(d, v->data, (size_t)v->cap * elem);
        dgxt_free(c->m, v->data, (size_t)v->cap * elem);
    }
    v->data = d;
    v->cap  = cap;
    return true;
}

/* more room for the parser: its arrays twice as large, and four marks for each node */
static bool parse_room(dgxt_comp_t *c)
{
    /* small at first: the compiler on the chip compiles a line of a console, or the text of eval, in the memory of the scripts */
    if (!grow(c, &c->words, sizeof(dgxt_word_t), 8) || !grow(c, &c->parts, sizeof(dgxt_part_t), 16) || !grow(c, &c->nodes, sizeof(dgxt_expr_t), 8) ||
        !grow(c, &c->marks, sizeof(uint32_t), 32))
        return false;
    c->p.words     = c->words.data;
    c->p.parts     = c->parts.data;
    c->p.nodes     = c->nodes.data;
    c->p.words_cap = c->words.cap;
    c->p.parts_cap = c->parts.cap;
    c->p.nodes_cap = c->nodes.cap;
    return true;
}

/* a command that does not parse is the innermost command of the error, and the one at the top level when it is there */
static bool parse_command(dgxt_comp_t *c, uint32_t pos, uint32_t end, uint32_t depth, dgxt_cmd_t *cmd)
{
    for (;;) {
        dgxt_parse_status_t st = dgxt_parse_command(&c->p, pos, end, depth, cmd);
        if (st == DGXT_PARSE_OK) return true;
        if (st == DGXT_PARSE_ERROR) {
            builder_t *b    = c->b;
            uint32_t   save = b->cmd_pos, stop = b->cmd_stop, start = cmd->start;
            /* the command begins at its first word, as Tcl quotes it */
            while (start < c->p.err_pos && (c->p.src[start] == ' ' || c->p.src[start] == '\t' || c->p.src[start] == '\n' || c->p.src[start] == '\r'))
                start++;
            cmd->start  = start;
            b->cmd_pos  = cmd->start;
            b->cmd_stop = c->p.err_pos;
            if (!depth && c->line_fixed == NONE) c->top_pos = cmd->start, c->top_stop = c->p.err_pos;
            parse_fail(c);
            b->cmd_pos  = save;
            b->cmd_stop = stop;
            return false;
        }
        if (!parse_room(c)) return false;
    }
}

static bool parse_expr(dgxt_comp_t *c, uint32_t from, uint32_t to, uint32_t depth, uint32_t *root)
{
    for (;;) {
        dgxt_parse_status_t st = dgxt_parse_expr(&c->p, from, to, depth, root);
        if (st == DGXT_PARSE_OK) return true;
        if (st == DGXT_PARSE_ERROR) {
            bool first = !c->failed;
            parse_fail(c);
            if (first && c->err->cmd != DGXT_COMPILE_NOWHERE) c->err->expr = from, c->err->expr_end = to;
            return false;
        }
        if (!parse_room(c)) return false;
    }
}

static const dgxt_word_t *word_at(const dgxt_comp_t *c, uint32_t w)
{
    return &AT(c->words, dgxt_word_t, w);
}

static const dgxt_part_t *part_at(const dgxt_comp_t *c, uint32_t i)
{
    return &AT(c->parts, dgxt_part_t, i);
}

dgxt_word_t dgxt_comp_word(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i)
{
    return *word_at(c, cmd->word + i);
}

uint32_t dgxt_comp_pos(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i)
{
    return word_at(c, cmd->word + (i < cmd->nwords ? i : 0))->start;
}

static const cconst_t *const_named(const dgxt_comp_t *c, const char *name, size_t len);

/*
 * The value of a word whose substitutions are all of constants, $name and
 * ${name}, written to out up to cap bytes: its length, or
 * DGXT_PARSE_SUBST for a word with another substitution. A constant is in
 * place of its name, as when the code runs.
 */
static size_t word_text(const dgxt_comp_t *c, const dgxt_word_t *wd, char *out, size_t cap)
{
    size_t n = dgxt_parse_text(&c->p, wd->part, wd->nparts, out, cap);
    if (n != DGXT_PARSE_SUBST || !c->cconsts.len) return n;
    n = 0;
    for (uint32_t i = wd->part; i < wd->part + wd->nparts; i++) {
        const dgxt_part_t *p = part_at(c, i);
        size_t             k;
        if (p->kind == DGXT_PART_VAR) {
            const cconst_t *cc = const_named(c, c->p.src + p->start, p->len);
            /* a name of two values is read as a variable, whose compiling tells the error */
            if (!cc || cc->ambiguous) return DGXT_PARSE_SUBST;
            const str_t *t = &AT(c->strs, str_t, cc->text);
            for (k = 0; k < t->len; k++, n++)
                if (n < cap) out[n] = t->bytes[k];
            continue;
        }
        k = dgxt_parse_text(&c->p, i, 1, n < cap ? out + n : NULL, n < cap ? cap - n : 0);
        if (k == DGXT_PARSE_SUBST) return k;
        n += k;
    }
    return n;
}

/* the length of the value of a word without substitutions but of constants, or DGXT_PARSE_SUBST */
static size_t const_len(const dgxt_comp_t *c, uint32_t w)
{
    return word_text(c, word_at(c, w), NULL, 0);
}

/* the value of a constant word in the scratch buffer */
static bool const_text(dgxt_comp_t *c, uint32_t w, const char **text, size_t *len)
{
    size_t n = const_len(c, w);
    if (n == DGXT_PARSE_SUBST) return internal(c, "word not constant");
    c->scratch.len = 0;
    if (!vec_room(c, &c->scratch, 1, n + 1)) return false;
    word_text(c, word_at(c, w), c->scratch.data, n);
    *text = c->scratch.data;
    *len  = n;
    return true;
}

bool dgxt_comp_const(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char **text, size_t *len)
{
    uint32_t w = cmd->word + i;
    if (word_at(c, w)->expand || const_len(c, w) == DGXT_PARSE_SUBST) return false;
    uint32_t s;
    if (!const_text(c, w, text, len) || !intern(c, *text, *len, &s)) {
        *text = NULL;
        return false;
    }
    *text = AT(c->strs, str_t, s).bytes;
    return true;
}

bool dgxt_comp_quote(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char **text)
{
    size_t   len;
    uint32_t s;
    if (dgxt_comp_const(c, cmd, i, text, &len)) return true;
    if (c->failed) return false;
    const dgxt_word_t *w = word_at(c, cmd->word + i);
    if (!intern(c, c->p.src + w->start, w->len, &s)) return false;
    *text = AT(c->strs, str_t, s).bytes;
    return true;
}

bool dgxt_comp_is(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *kw)
{
    uint32_t w = cmd->word + i;
    size_t   n = strlen(kw);
    char     buf[16];
    if (i >= cmd->nwords || word_at(c, w)->expand || n >= sizeof buf || const_len(c, w) != n) return false;
    word_text(c, word_at(c, w), buf, n);
    return !memcmp(buf, kw, n);
}

/*
 * The range of the source a word stands for as written, for a script or an
 * expression: the inside of braces, or a word of plain text with no
 * substitution or backslash sequence, the inside of its quotes.
 */
static bool source_of(const dgxt_comp_t *c, uint32_t w, uint32_t *from, uint32_t *to)
{
    const dgxt_word_t *wd = word_at(c, w);
    if (wd->expand) return false;
    if (wd->kind != DGXT_WORD_BRACE)
        for (uint32_t i = 0; i < wd->nparts; i++)
            if (part_at(c, wd->part + i)->kind != DGXT_PART_TEXT) return false;
    bool quoted = wd->kind != DGXT_WORD_BARE;
    *from       = wd->start + quoted;
    *to         = wd->start + wd->len - quoted;
    return true;
}

/* ---- Blocks and instructions -------------------------------------------- */

uint32_t dgxt_comp_here(dgxt_comp_t *c)
{
    c->b->barrier = c->b->code.len;
    return c->b->code.len;
}

uint32_t dgxt_comp_depth(const dgxt_comp_t *c)
{
    return c->b->depth;
}

static void set_depth(builder_t *b, uint32_t depth)
{
    b->depth = depth;
    if (depth > b->max) b->max = depth;
}

/* places an instruction of n bytes; label, unless NONE, is its target, at the last two bytes but those of FOREACH_NEXT */
static bool put(dgxt_comp_t *c, const uint8_t *bytes, uint32_t n, uint32_t label)
{
    builder_t *b  = c->b;
    uint32_t   at = b->code.len;
    if (at + n > DGXT_MAX_CODE) return dgxt_comp_fail(c, here_pos(c), "code of a block is longer than 65535 bytes", NULL);
    if (!vec_room(c, &b->code, 1, n)) return false;
    memcpy((uint8_t *)b->code.data + at, bytes, n);
    b->code.len += n;
    dgxt_insn_t in;
    if (!dgxt_insn_decode(b->code.data, b->code.len, at, &in) || in.len != n) return internal(c, "bad instruction");
    if (b->depth < in.pop) return internal(c, "stack underflow");
    uint32_t after = b->depth - in.pop;
    if (label != NONE) {
        bool     next   = in.op == DGXT_I_FOREACH_NEXT || in.op == DGXT_I_FOREACH_NEXT_L;
        uint32_t target = next ? b->depth : after;
        /* the target of FOREACH_NEXT follows the count of lists, that of FOREACH_NEXT_L the slot after it */
        uint32_t place = next ? at + 2 + (in.op == DGXT_I_FOREACH_NEXT_L) : at + n - 2;
        label_t *l     = &AT(b->labels, label_t, label);
        if (l->depth == NONE) l->depth = target;
        else if (l->depth != target) return internal(c, "stack depths differ at a label");
        if (!PUSH(c, b->fixups, fixup_t, ((fixup_t){place, label}))) return false;
    }
    set_depth(b, after + in.push);
    if (b->depth > DGXT_MAX_STACK) return dgxt_comp_fail(c, here_pos(c), "stack of a block deeper than 65520 values", NULL);
    if (in.flags & DGXT_INSN_ENDS) b->reachable = false;
    b->last_push =
        in.op == DGXT_I_PUSH_EMPTY || in.op == DGXT_I_PUSH_CONST || in.op == DGXT_I_PUSH_INT || in.op == DGXT_I_PUSH_I32 || in.op == DGXT_I_PUSH_FLOAT
            ? at
            : NONE;
    b->last_call = dgxt_op_void_form(in.op) != DGXT_I_COUNT ? at : NONE;
    return true;
}

bool dgxt_comp_emit(dgxt_comp_t *c, uint8_t op)
{
    return put(c, &op, 1, NONE);
}

bool dgxt_comp_emit8(dgxt_comp_t *c, uint8_t op, uint8_t a)
{
    uint8_t bytes[] = {op, a};
    return put(c, bytes, sizeof bytes, NONE);
}

bool dgxt_comp_emit16(dgxt_comp_t *c, uint8_t op, uint16_t a)
{
    uint8_t bytes[] = {op, (uint8_t)a, (uint8_t)(a >> 8)};
    return put(c, bytes, sizeof bytes, NONE);
}

bool dgxt_comp_emit8_8(dgxt_comp_t *c, uint8_t op, uint8_t a, uint8_t b)
{
    uint8_t bytes[] = {op, a, b};
    return put(c, bytes, sizeof bytes, NONE);
}

bool dgxt_comp_emit8_16(dgxt_comp_t *c, uint8_t op, uint8_t a, uint16_t b)
{
    uint8_t bytes[] = {op, a, (uint8_t)b, (uint8_t)(b >> 8)};
    return put(c, bytes, sizeof bytes, NONE);
}

bool dgxt_comp_emit16_8(dgxt_comp_t *c, uint8_t op, uint16_t a, uint8_t b)
{
    uint8_t bytes[] = {op, (uint8_t)a, (uint8_t)(a >> 8), b};
    return put(c, bytes, sizeof bytes, NONE);
}

/* writes v at p, little-endian */
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

bool dgxt_comp_emit32(dgxt_comp_t *c, uint8_t op, int32_t a)
{
    uint8_t bytes[5] = {op};
    put32(bytes + 1, (uint32_t)a);
    return put(c, bytes, sizeof bytes, NONE);
}

bool dgxt_comp_emit8_32(dgxt_comp_t *c, uint8_t op, uint8_t a, int32_t b)
{
    uint8_t bytes[6] = {op, a};
    put32(bytes + 2, (uint32_t)b);
    return put(c, bytes, sizeof bytes, NONE);
}

/* not inlined: its buffer is on the stack of C only while it runs */
__attribute__((noinline)) bool dgxt_comp_emit_foreach(dgxt_comp_t *c, uint8_t n, uint32_t label, const uint8_t *counts)
{
    uint8_t bytes[4 + 255] = {DGXT_I_FOREACH_NEXT, n};
    memcpy(bytes + 4, counts, n);
    return put(c, bytes, 4u + n, label);
}

__attribute__((noinline)) bool dgxt_comp_emit_foreach_l(dgxt_comp_t *c, uint8_t slot, uint8_t n, uint32_t label, const uint8_t *counts)
{
    uint8_t bytes[5 + 255] = {DGXT_I_FOREACH_NEXT_L, n, slot};
    memcpy(bytes + 5, counts, n);
    return put(c, bytes, 5u + n, label);
}

bool dgxt_comp_try_match(dgxt_comp_t *c, uint16_t k, uint32_t label)
{
    uint8_t bytes[] = {DGXT_I_TRY_MATCH, (uint8_t)k, (uint8_t)(k >> 8), 0, 0};
    return put(c, bytes, sizeof bytes, label);
}

bool dgxt_comp_case(dgxt_comp_t *c, const char *text, size_t len, uint32_t label)
{
    uint16_t k;
    if (!text_const(c, text, len, &k)) return false;
    uint8_t bytes[] = {DGXT_I_CASE, (uint8_t)k, (uint8_t)(k >> 8), 0, 0};
    return put(c, bytes, sizeof bytes, label);
}

bool dgxt_comp_popn(dgxt_comp_t *c, uint32_t n)
{
    for (; n; n -= n > 255 ? 255 : n)
        if (!dgxt_comp_emit8(c, DGXT_I_POPN, (uint8_t)(n > 255 ? 255 : n))) return false;
    return true;
}

bool dgxt_comp_pop(dgxt_comp_t *c)
{
    builder_t *b = c->b;
    if (b->last_push != NONE && b->barrier != b->code.len) {
        b->code.len = b->last_push;
        b->depth -= 1;
        b->last_push = NONE;
        /* the commands that ended with the push end where it was: the last ones to end, as nothing came after it */
        for (uint32_t i = b->done.len; i--;) {
            dgxt_cmdmap_t *m = &AT(b->cmds, dgxt_cmdmap_t, AT(b->done, uint32_t, i));
            if (m->end <= b->code.len) break;
            m->end = (uint16_t)b->code.len;
            if (m->start > m->end) m->start = m->end;
        }
        return true;
    }
    /* a call of a command in C, its result not used, becomes the form that lets the result go */
    if (b->last_call != NONE && b->barrier != b->code.len) {
        uint8_t *op = (uint8_t *)b->code.data + b->last_call;
        *op         = (uint8_t)dgxt_op_void_form(*op);
        b->depth -= 1;
        b->last_call = NONE;
        return true;
    }
    return dgxt_comp_emit(c, DGXT_I_POP);
}

bool dgxt_comp_label(dgxt_comp_t *c, uint32_t *label)
{
    *label = c->b->labels.len;
    return PUSH(c, c->b->labels, label_t, ((label_t){NONE, NONE}));
}

bool dgxt_comp_labels(dgxt_comp_t *c, uint32_t n, uint32_t *first)
{
    *first = c->b->labels.len;
    if (!vec_room(c, &c->b->labels, sizeof(label_t), n)) return false;
    for (uint32_t i = 0; i < n; i++)
        AT(c->b->labels, label_t, c->b->labels.len++) = (label_t){NONE, NONE};
    return true;
}

bool dgxt_comp_jump(dgxt_comp_t *c, uint8_t op, uint32_t label)
{
    uint8_t bytes[] = {op, 0, 0};
    return put(c, bytes, sizeof bytes, label);
}

bool dgxt_comp_bind_entry(dgxt_comp_t *c, uint32_t label, uint32_t depth)
{
    builder_t *b = c->b;
    if (b->reachable) return internal(c, "an entry the code before it reaches");
    set_depth(b, depth);
    return dgxt_comp_bind(c, label);
}

bool dgxt_comp_bind(dgxt_comp_t *c, uint32_t label)
{
    builder_t *b = c->b;
    label_t   *l = &AT(b->labels, label_t, label);
    if (l->addr != NONE) return internal(c, "label bound twice");
    if (b->reachable) {
        if (l->depth == NONE) l->depth = b->depth;
        else if (l->depth != b->depth) return internal(c, "stack depths differ at a label");
    } else {
        if (l->depth == NONE) l->depth = b->depth;
        else b->depth = l->depth;
        b->reachable = true;
    }
    l->addr      = b->code.len;
    b->barrier   = b->code.len;
    b->last_push = NONE;
    b->last_call = NONE;
    return true;
}

/* the line of the command at pos, for the instructions from here on */
static bool mark_line(dgxt_comp_t *c, uint32_t pos)
{
    builder_t *b    = c->b;
    uint32_t   line = code_line(c, pos), here = b->code.len;
    if (line < b->line || line - b->line > UINT16_MAX) return dgxt_comp_fail(c, pos, "a block spans more than 65535 lines", NULL);
    dgxt_line_t *last  = b->lines.len ? &AT(b->lines, dgxt_line_t, b->lines.len - 1) : NULL;
    uint16_t     delta = (uint16_t)(line - b->line);
    if (last && last->delta == delta) return true;
    if (!last && !delta) return true;
    b->barrier = here;
    if (last && last->addr == here) {
        last->delta = delta;
        return true;
    }
    return PUSH(c, b->lines, dgxt_line_t, ((dgxt_line_t){(uint16_t)here, delta}));
}

static void builder_free(dgxt_comp_t *c, builder_t *b)
{
    vec_free(c, &b->code, 1);
    vec_free(c, &b->lines, sizeof(dgxt_line_t));
    vec_free(c, &b->ranges, sizeof(crange_t));
    vec_free(c, &b->labels, sizeof(label_t));
    vec_free(c, &b->fixups, sizeof(fixup_t));
    vec_free(c, &b->constructs, sizeof(construct_t));
    vec_free(c, &b->locals, sizeof(uint32_t));
    vec_free(c, &b->cmds, sizeof(dgxt_cmdmap_t));
    vec_free(c, &b->done, sizeof(uint32_t));
    vec_free(c, &b->hidden, sizeof(hidden_t));
    dgxt_free(c->m, b, sizeof *b);
}

/* starts the code of block `block`, which lies from pos of the file */
static bool builder_begin(dgxt_comp_t *c, uint32_t block, dgxt_block_kind_t kind, uint32_t pos)
{
    builder_t *b = dgxt_alloc(c->m, sizeof *b);
    if (!b) return oom(c);
    memset(b, 0, sizeof *b);
    b->outer     = c->b;
    b->block     = block;
    b->kind      = (uint8_t)kind;
    b->file      = c->file;
    b->line      = code_line(c, pos);
    b->reachable = true;
    b->last_push = NONE;
    b->last_call = NONE;
    b->barrier   = NONE;
    b->cmd_pos   = NONE;
    b->cmd_stop  = NONE;
    c->b         = b;
    return true;
}

/* a new block, numbered */
static bool new_block(dgxt_comp_t *c, uint32_t *block)
{
    if (c->blocks.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, here_pos(c), "too many blocks in a module (more than 65535)", NULL);
    *block = c->blocks.len;
    return PUSH(c, c->blocks, cblock_t, ((cblock_t){0}));
}

/* ends the block being compiled: targets filled in, ranges and locals made, all moved to the block; name a string or NONE */
static bool builder_end(dgxt_comp_t *c, uint32_t name)
{
    builder_t *b    = c->b;
    cblock_t  *blk  = &AT(c->blocks, cblock_t, b->block);
    uint8_t   *code = b->code.data;
    for (uint32_t i = 0; i < b->fixups.len; i++) {
        fixup_t  f    = AT(b->fixups, fixup_t, i);
        uint32_t addr = AT(b->labels, label_t, f.label).addr;
        if (addr == NONE) return internal(c, "label not bound");
        code[f.at]     = (uint8_t)addr;
        code[f.at + 1] = (uint8_t)(addr >> 8);
    }
    dgxt_join(code, b->code.len);
    vec_t ranges = {0}, locals = {0};
    bool  ok = vec_room(c, &ranges, sizeof(dgxt_range_t), b->ranges.len) && vec_room(c, &locals, sizeof(uint16_t), b->locals.len);
    for (uint32_t i = 0; ok && i < b->ranges.len; i++) {
        crange_t r  = AT(b->ranges, crange_t, i);
        uint32_t t  = r.kind == DGXT_RANGE_INFO && r.target == DGXT_COMP_NO_LABEL ? DGXT_NONE16 : AT(b->labels, label_t, r.target).addr;
        uint32_t t2 = r.kind != DGXT_RANGE_LOOP ? r.line : r.target2 == DGXT_COMP_NO_LABEL ? DGXT_NONE16 : AT(b->labels, label_t, r.target2).addr;
        if (t == NONE || t2 == NONE) {
            ok = internal(c, "label not bound");
            break;
        }
        AT(ranges, dgxt_range_t, ranges.len++) =
            (dgxt_range_t){(uint16_t)r.start, (uint16_t)r.end, (uint16_t)t, (uint16_t)t2, (uint16_t)r.depth, r.kind, r.what};
    }
    if (b->cmds.len > DGXT_MAX_CONSTS) ok = ok && dgxt_comp_fail(c, here_pos(c), "too many commands in a block (more than 65535)", NULL);
    /* a command whose last push was taken away when the block ended may end past its code */
    for (uint32_t i = 0; i < b->cmds.len; i++) {
        dgxt_cmdmap_t *m = &AT(b->cmds, dgxt_cmdmap_t, i);
        if (m->end > b->code.len) m->end = (uint16_t)b->code.len;
        if (m->start > m->end) m->start = m->end;
    }
    for (uint32_t i = 0; ok && i < b->locals.len; i++) {
        uint16_t k = DGXT_NONE16;
        ok         = AT(b->locals, uint32_t, i) == NONE || str_const(c, AT(b->locals, uint32_t, i), &k);
        if (ok) AT(locals, uint16_t, locals.len++) = k;
    }
    uint16_t file;
    ok = ok && text_const(c, c->files[b->file].name, strlen(c->files[b->file].name), &file);
    if (!ok) {
        vec_free(c, &ranges, sizeof(dgxt_range_t));
        vec_free(c, &locals, sizeof(uint16_t));
        return false;
    }
    blk->kind    = b->kind;
    blk->named   = (b->kind == DGXT_BLOCK_BODY || b->kind == DGXT_BLOCK_EXPR) && dgxt_comp_named_frame(c);
    blk->file    = file;
    blk->line    = b->line;
    blk->name    = name;
    blk->parent  = NONE;
    blk->stack   = b->max;
    blk->source  = c->source;
    blk->nlocals = (uint8_t)b->locals.len;
    blk->code    = b->code;
    blk->lines   = b->lines;
    blk->ranges  = ranges;
    blk->locals  = locals;
    blk->cmds    = b->cmds;
    b->code      = (vec_t){0};
    b->lines     = (vec_t){0};
    b->cmds      = (vec_t){0};
    c->b         = b->outer;
    builder_free(c, b);
    return true;
}

/* ---- Loops, catches, exceptions ----------------------------------------- */

bool dgxt_comp_loop_begin(dgxt_comp_t *c, uint32_t brk, uint32_t cont)
{
    return PUSH(c, c->b->constructs, construct_t, ((construct_t){C_LOOP, brk, cont, c->b->depth}));
}

bool dgxt_comp_catch_begin(dgxt_comp_t *c)
{
    c->b->catches++;
    return PUSH(c, c->b->constructs, construct_t, ((construct_t){C_CATCH, NONE, NONE, c->b->depth}));
}

void dgxt_comp_construct_end(dgxt_comp_t *c)
{
    builder_t *b = c->b;
    if (AT(b->constructs, construct_t, b->constructs.len - 1).kind == C_CATCH) b->catches--;
    b->constructs.len--;
}

bool dgxt_comp_range(dgxt_comp_t *c, dgxt_range_kind_t kind, uint32_t start, uint32_t end, uint32_t target, uint32_t target2, uint32_t depth)
{
    if (start >= end) return true;
    return PUSH(c, c->b->ranges, crange_t, ((crange_t){start, end, target, target2, depth, (uint8_t)kind, 0, 0}));
}

/* the line a script at pos begins on, from the line of the block */
static bool script_line(dgxt_comp_t *c, uint32_t pos, bool own, uint16_t *delta)
{
    builder_t *b    = c->b;
    uint32_t   line = b->kind == DGXT_BLOCK_PROC && !own ? b->line : code_line(c, pos);
    /* DGXT_NONE16 says the lines count as those around */
    if (line < b->line || line - b->line >= UINT16_MAX) return dgxt_comp_fail(c, pos, "a block spans more than 65535 lines", NULL);
    *delta = (uint16_t)(line - b->line);
    return true;
}

/*
 * The range of a catch remembers where the line of an error in it counts
 * from, as Tcl counts -errorline: in a procedure from its body, the whole
 * of which Tcl compiles at once; elsewhere from the script of the catch,
 * and so in a script Tcl compiles without the procedure around it.
 */
bool dgxt_comp_catch_range(dgxt_comp_t *c, uint32_t start, uint32_t end, uint32_t target, uint32_t depth, uint32_t pos, dgxt_lines_t lines)
{
    uint16_t line = DGXT_NONE16;
    bool     own  = lines == DGXT_LINES_OWN || (lines == DGXT_LINES_CATCH && dgxt_comp_no_proc(c));
    if (lines != DGXT_LINES_AROUND && !script_line(c, pos, own, &line)) return false;
    if (start >= end) return true;
    return PUSH(c, c->b->ranges, crange_t, ((crange_t){start, end, target, DGXT_COMP_NO_LABEL, depth, DGXT_RANGE_CATCH, 0, line}));
}

bool dgxt_comp_info_range(dgxt_comp_t *c, uint32_t start, uint32_t end, uint32_t at, uint32_t depth, uint32_t pos, dgxt_info_t what)
{
    uint16_t line = 0; /* script_line() sets it; GCC 13 at -O2 does not see that */
    if (!script_line(c, pos, true, &line)) return false;
    if (start >= end) return true;
    return PUSH(c, c->b->ranges, crange_t, ((crange_t){start, end, at, DGXT_COMP_NO_LABEL, depth, DGXT_RANGE_INFO, (uint8_t)what, line}));
}

bool dgxt_comp_direct(const dgxt_comp_t *c)
{
    return (c->b->kind == DGXT_BLOCK_SCRIPT || c->opts.uncompiled) && c->b->block < c->nfiles && !c->b->bodies;
}

/* the depth a command that ended the path leaves in the model: as if it had pushed its result */
static void as_result(dgxt_comp_t *c, uint32_t depth)
{
    set_depth(c->b, depth + 1);
}

/*
 * break and continue: a jump when the stack holds nothing above the depth
 * of the loop. Values above it are words of a command around, or the
 * pattern an arm of switch keeps under its body, which a range of the
 * script they are in may hold the stack at: popped there, they would take
 * the stack below that range, which the check of the module refuses. So
 * then the loop takes the exception, by its range, as from a catch.
 */
bool dgxt_comp_break(dgxt_comp_t *c, bool cont)
{
    builder_t         *b   = c->b;
    uint32_t           d   = b->depth;
    const construct_t *top = b->constructs.len ? &AT(b->constructs, construct_t, b->constructs.len - 1) : NULL;
    if (top && top->kind == C_LOOP && (!cont || top->cont != DGXT_COMP_NO_LABEL) && d == top->depth) {
        if (!dgxt_comp_jump(c, DGXT_I_JUMP, cont ? top->cont : top->brk)) return false;
    } else if (!dgxt_comp_emit(c, cont ? DGXT_I_CONTINUE : DGXT_I_BREAK)) return false;
    as_result(c, d);
    return true;
}

bool dgxt_comp_return(dgxt_comp_t *c)
{
    uint32_t d = c->b->depth - 1;
    /* the end of a body or an expression is not that of its procedure: return comes to the command that ran it */
    bool raise = c->b->catches || c->b->kind == DGXT_BLOCK_BODY || c->b->kind == DGXT_BLOCK_EXPR;
    if (!dgxt_comp_emit(c, raise ? DGXT_I_RETURN : DGXT_I_DONE)) return false;
    as_result(c, d);
    return true;
}

/* ---- Words -------------------------------------------------------------- */

static bool compile_script(dgxt_comp_t *c, uint32_t pos, uint32_t end, uint32_t depth, bool discard);
static bool compile_expr_range(dgxt_comp_t *c, uint32_t from, uint32_t to, uint32_t depth, uint32_t jump, bool sense, bool *raw);
static bool load_var(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, uint32_t index_part, uint32_t index_count, uint32_t depth,
                     dgxt_var_op_t op);

/*
 * The number whose text is exactly this, the text the executor writes for
 * it: an integer, or a float that is not NaN. Pushed as that number, its
 * value has the text written; 0x10, 08 or 1e3 would not.
 */
static bool exact_number(const char *text, size_t len, dgxt_num_t *num)
{
    char   back[DGXT_NUM_TEXT_MAX];
    size_t n;
    if (!len || len >= DGXT_NUM_TEXT_MAX || dgxt_num_scan(text, len, DGXT_NUM_SIGN, num) != len) return false;
    if (num->kind == DGXT_NUM_INT) n = dgxt_num_int_text(num->i, back);
    else if (num->kind == DGXT_NUM_FLOAT && num->f == num->f) n = dgxt_num_float_text(num->f, back);
    else return false;
    return n == len && !memcmp(back, text, len);
}

bool dgxt_comp_exact_int(const char *text, size_t len, int32_t *v)
{
    dgxt_num_t num;
    if (!exact_number(text, len, &num) || num.kind != DGXT_NUM_INT) return false;
    *v = num.i;
    return true;
}

bool dgxt_comp_small_int(const char *text, size_t len, int8_t *v)
{
    int32_t i;
    if (!dgxt_comp_exact_int(text, len, &i) || i < INT8_MIN || i > INT8_MAX) return false;
    *v = (int8_t)i;
    return true;
}

/* pushes a number: an integer of 8 bits in PUSH_INT, any other in PUSH_I32, a float in PUSH_FLOAT */
static bool push_number(dgxt_comp_t *c, const dgxt_num_t *num)
{
    uint32_t bits;
    if (num->kind == DGXT_NUM_INT && num->i >= INT8_MIN && num->i <= INT8_MAX) return dgxt_comp_emit8(c, DGXT_I_PUSH_INT, (uint8_t)num->i);
    if (num->kind == DGXT_NUM_INT) return dgxt_comp_emit32(c, DGXT_I_PUSH_I32, num->i);
    memcpy(&bits, &num->f, sizeof bits);
    return dgxt_comp_emit32(c, DGXT_I_PUSH_FLOAT, (int32_t)bits);
}

bool dgxt_comp_push_text(dgxt_comp_t *c, const char *text, size_t len)
{
    dgxt_num_t num;
    uint16_t   k;
    if (!len) return dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
    if (exact_number(text, len, &num)) return push_number(c, &num);
    return text_const(c, text, len, &k) && dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, k);
}

bool dgxt_comp_push_string(dgxt_comp_t *c, const char *text, size_t len)
{
    uint16_t k;
    if (!len) return dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
    return text_const(c, text, len, &k) && dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, k);
}

/* room for one more piece of a word: 255 pieces on the stack are joined into one first */
static bool piece(dgxt_comp_t *c, uint32_t *pieces, uint8_t op)
{
    if (*pieces == 255) {
        if (!dgxt_comp_emit8(c, op, 255)) return false;
        *pieces = 1;
    }
    (*pieces)++;
    return true;
}

/* pushes the text gathered in the scratch buffer, if any; counts the value pushed */
static bool flush_text(dgxt_comp_t *c, bool *open, uint32_t *pieces)
{
    if (!*open) return true;
    *open = false;
    if (!c->scratch.len) return true;
    return piece(c, pieces, DGXT_I_CONCAT) && dgxt_comp_push_text(c, c->scratch.data, c->scratch.len);
}

/*
 * Pushes the value of count parts from first: text, backslash sequences
 * and substitutions joined. skip bytes are left off the start of the first
 * part and cut off the end of the last, both text.
 */
static bool push_parts(dgxt_comp_t *c, uint32_t first, uint32_t count, uint32_t depth, uint32_t skip, uint32_t cut)
{
    uint32_t pieces = 0;
    bool     open   = false;
    c->scratch.len  = 0;
    for (uint32_t i = first; i < first + count; i++) {
        dgxt_part_t t = *part_at(c, i);
        if (i == first) t.start += skip, t.len -= skip;
        if (i == first + count - 1) t.len -= cut;
        if (t.kind == DGXT_PART_TEXT || t.kind == DGXT_PART_BS) {
            char        bs[DGXT_UTF8_MAX];
            const char *bytes = c->p.src + t.start;
            size_t      len   = t.len, used;
            if (t.kind == DGXT_PART_BS) {
                len   = dgxt_backslash(bytes, t.len, bs, &used);
                bytes = bs;
            }
            if (!open) c->scratch.len = 0;
            open = true;
            if (!vec_room(c, &c->scratch, 1, len + 1)) return false;
            memcpy((char *)c->scratch.data + c->scratch.len, bytes, len);
            c->scratch.len += (uint32_t)len;
            continue;
        }
        if (!flush_text(c, &open, &pieces) || !piece(c, &pieces, DGXT_I_CONCAT)) return false;
        bool ok;
        switch (t.kind) {
        case DGXT_PART_VAR:
            ok = load_var(c, c->p.src + t.start, t.len, t.start, NONE, 0, depth, DGXT_VAR_LOAD);
            break;
        case DGXT_PART_ELEM:
            ok = load_var(c, c->p.src + t.start, t.len, t.start, i + 1, t.count, depth, DGXT_VAR_LOAD);
            i += t.count;
            break;
        case DGXT_PART_EXPR: {
            bool raw = false;
            ok       = compile_expr_range(c, t.start, t.start + t.len, depth + 1, NONE, false, &raw) && (!raw || dgxt_comp_emit(c, DGXT_I_TRY_NUM));
            break;
        }
        default:
            ok = compile_script(c, t.start, t.start + t.len, depth + 1, false);
            break;
        }
        if (!ok) return false;
        c->scratch.len = 0;
    }
    if (!flush_text(c, &open, &pieces)) return false;
    if (!pieces) return dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
    return pieces == 1 || dgxt_comp_emit8(c, DGXT_I_CONCAT, (uint8_t)pieces);
}

/* pushes the value of word w, a constant list when it is a constant and list is set */
static bool push_word(dgxt_comp_t *c, uint32_t w, uint32_t depth, bool list)
{
    if (const_len(c, w) != DGXT_PARSE_SUBST) {
        const char *text;
        size_t      len;
        uint32_t    s, k = NONE;
        if (!const_text(c, w, &text, &len)) return false;
        if (!list) return dgxt_comp_push_text(c, text, len);
        if (!intern(c, text, len, &s) || !list_const(c, s, &k)) return false;
        if (k != NONE) return dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, (uint16_t)k);
        return dgxt_comp_push_text(c, AT(c->strs, str_t, s).bytes, AT(c->strs, str_t, s).len);
    }
    const dgxt_word_t *wd = word_at(c, w);
    /* a word that is a variable alone, read as a list, is read so in the variable itself */
    if (list && wd->nparts) {
        const dgxt_part_t *p = part_at(c, wd->part);
        if ((p->kind == DGXT_PART_VAR && wd->nparts == 1) || (p->kind == DGXT_PART_ELEM && wd->nparts == 1 + p->count))
            return load_var(c, c->p.src + p->start, p->len, p->start, p->kind == DGXT_PART_ELEM ? wd->part + 1 : NONE, p->count, depth,
                            DGXT_VAR_LOAD_LIST);
    }
    return push_parts(c, wd->part, wd->nparts, depth, 0, 0);
}

bool dgxt_comp_push(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, bool list)
{
    return push_word(c, cmd->word + i, cmd->depth, list);
}

/* ---- Variables of a class ---------------------------------------------- */

static bool   has_namespace(const char *name, size_t len);
static size_t field_at(const char *name, size_t len);
static bool   self_method(const dgxt_comp_t *c);

/*
 * In a method the variables its class declares are fields of the owner of
 * the light context or of the call from C that runs it, the object: those
 * it holds, which the method reads and writes as the instructions PARAM
 * and the others do, and those the owner gives, which FIELD reads (code.h).
 */

/* whether field, a name of the owner, NULL for none, is the name of len bytes, which may hold a NUL */
static bool field_named(const char *field, const char *name, size_t len)
{
    return field && strlen(field) == len && !memcmp(field, name, len);
}

/* the form of a variable of the name the class of the method being compiled declares: DGXT_CFORM_PARAM or _FIELD, and its number; 0 for neither */
static uint8_t member_form(const dgxt_comp_t *c, const char *name, size_t len, uint32_t *number)
{
    /*
     * those of an object a script makes are locals of the method that stand for them; after an error of the kind of a
     * family kept, those of any class, as the family may be one of objects
     */
    if (c->mdef == NONE || self_method(c) || c->kept) return 0;
    const cclass_t *k = &AT(c->classes, cclass_t, AT(c->cdefs, cdef_t, c->mdef).cls);
    for (uint32_t i = 0; i < k->nvars; i++) {
        const cvar_t *v = &AT(c->cvars, cvar_t, k->vars + i);
        const str_t  *t = &AT(c->strs, str_t, v->name);
        if (t->len == len && !memcmp(t->bytes, name, len)) {
            *number = v->number;
            return v->form;
        }
    }
    return 0;
}

/*
 * The form of a name no variable of the code being compiled may have: a
 * constant it sees, DGXT_CFORM_CONST, ::name too, or in a method a
 * variable of its class; with its number; 0 for none. global: the name was
 * written with ::, taken off.
 */
static uint8_t var_form(const dgxt_comp_t *c, const char *name, size_t len, bool global, uint32_t *number)
{
    const cconst_t *k = const_seen(c, name, len, global);
    if (k) {
        *number = (uint32_t)(k - (const cconst_t *)c->cconsts.data);
        return DGXT_CFORM_CONST;
    }
    return member_form(c, name, len, number);
}

/*
 * the error of a name of a variable of the class, or of a constant, where no such variable may stand: "name" is one,
 * then why; true when it is kept, one of a variable of a class, which the compiling then takes for a local (kind_end())
 */
static bool member_refuse(dgxt_comp_t *c, uint32_t pos, const char *before, const char *name, size_t len, uint8_t form, const char *why)
{
    bool guessing = form != DGXT_CFORM_CONST && kind_guessing(c);
    if (!err_begin(c, pos)) return false;
    err_put(c, before, strlen(before));
    err_put(c, "\"", 1);
    err_put(c, name, len);
    const char *what = form == DGXT_CFORM_PARAM ? "\" is a variable of the class"
                     : form == DGXT_CFORM_CONST ? "\" is a constant"
                                                : "\" is a field of the owner";
    err_put(c, what, strlen(what));
    err_put(c, why, strlen(why));
    return kind_end(c, guessing);
}

bool dgxt_comp_not_member(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, const char *why)
{
    uint32_t number;
    uint8_t  form = var_form(c, name, len, false, &number);
    return !form || member_refuse(c, pos, "", name, len, form, why);
}

/* the name of kind DGXT_NAME_FIELD of field number of the owner, made at its first use */
static bool field_name(dgxt_comp_t *c, uint32_t number, uint16_t *index)
{
    if (!c->vfields.len) {
        if (!vec_room(c, &c->vfields, sizeof(uint32_t), c->nofields)) return false;
        for (uint32_t i = 0; i < c->nofields; i++)
            AT(c->vfields, uint32_t, i) = NONE;
        c->vfields.len = c->nofields;
    }
    if (AT(c->vfields, uint32_t, number) == NONE) {
        const char *name = c->ofields[number];
        uint32_t    s;
        if (c->names.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, here_pos(c), "too many names in a module (more than 65535)", NULL);
        if (!intern(c, name, strlen(name), &s) || !PUSH(c, c->names, cname_t, ((cname_t){s, NONE, DGXT_NAME_FIELD, number}))) return false;
        AT(c->vfields, uint32_t, number) = c->names.len - 1;
    }
    *index = (uint16_t)AT(c->vfields, uint32_t, number);
    return true;
}

static bool var_base(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, bool field, dgxt_cvar_t *v);

/* a variable of the class, or a constant, as var_base() finds one */
static bool member_var(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, bool field, uint8_t form, uint32_t number, dgxt_cvar_t *v)
{
    uint32_t s;
    /* the error kept, the name is that of a local */
    if (field) return member_refuse(c, pos, "", name, len, form, " and has no elements") && var_base(c, name, len, pos, field, v);
    v->form    = form;
    v->operand = (uint16_t)number;
    v->index   = NONE;
    v->pos     = pos;
    v->name    = 0;
    if (form == DGXT_CFORM_CONST) return true;
    if (form == DGXT_CFORM_FIELD) return field_name(c, number, &v->name);
    return intern(c, name, len, &s) && str_const(c, s, &v->name);
}

/*
 * $name of a name of two values among the descriptions: what it is, a
 * constant or a member of an enum with each value, as the descriptions
 * give them
 */
static bool ambiguous_name(dgxt_comp_t *c, uint32_t pos, const char *name)
{
    const dgxt_tcmd_t *t = c->opts.cmds;
    char               what[DGXT_COMPILE_ERROR_MAX];
    size_t             n = 0;
    for (uint32_t i = 0; i < t->nconsts; i++) {
        const dgxt_tcmd_const_t *k = &t->consts[i];
        const char              *e = NULL;
        if (k->named || strcmp(k->name, name)) continue;
        for (uint32_t j = 0; k->member && j < t->nenums && !e; j++)
            if (t->enums[j].given && i >= t->enums[j].first && i - t->enums[j].first < t->enums[j].count) e = t->enums[j].name;
        const char *piece[] = {n ? " and " : "", e ? "a member of " : "a constant", e ? e : "", " (", k->text, ")"};
        for (size_t p = 0; p < sizeof piece / sizeof piece[0]; p++)
            for (const char *q = piece[p]; *q && n + 1 < sizeof what; q++)
                what[n++] = *q;
    }
    what[n] = 0;
    return dgxt_comp_fail(c, pos, "\"", name, "\" is ", what, ": write the number, or the name as a word of its kind", NULL);
}

/* an operation on a constant: its value read, as a literal, and nothing else */
static bool const_op(dgxt_comp_t *c, const dgxt_cvar_t *v, dgxt_var_op_t op)
{
    const cconst_t *k = &AT(c->cconsts, cconst_t, v->operand);
    const str_t    *n = &AT(c->strs, str_t, k->name), *t = &AT(c->strs, str_t, k->text);
    switch (op) {
    case DGXT_VAR_LOAD:
    case DGXT_VAR_LOAD_LIST:
        if (k->ambiguous) return ambiguous_name(c, v->pos, n->bytes);
        return dgxt_comp_push_text(c, t->bytes, t->len);
    case DGXT_VAR_EXISTS:
        if (k->ambiguous) return ambiguous_name(c, v->pos, n->bytes);
        return dgxt_comp_emit8(c, DGXT_I_PUSH_INT, 1);
    default:
        return fail_quoting(c, v->pos, op == DGXT_VAR_UNSET ? "can't unset \"" : "can't set \"", n->bytes, n->len, "\": variable is a constant");
    }
}

/*
 * an operation on a variable of the class: those in the owner are read and written, the fields only read; extra as
 * dgxt_comp_var_op() takes it
 */
static bool member_op(dgxt_comp_t *c, const dgxt_cvar_t *v, dgxt_var_op_t op, uint8_t extra)
{
    if (v->form == DGXT_CFORM_CONST) return const_op(c, v, op);
    bool        param = v->form == DGXT_CFORM_PARAM;
    const char *name  = param ? AT(c->strs, str_t, AT(c->consts, konst_t, v->name).ref).bytes : c->ofields[v->operand];
    switch (op) {
    case DGXT_VAR_LOAD:
    case DGXT_VAR_LOAD_LIST:
        return dgxt_comp_emit8_16(c, param ? DGXT_I_PARAM : DGXT_I_FIELD, (uint8_t)v->operand, v->name);
    case DGXT_VAR_EXISTS:
        return dgxt_comp_emit8(c, DGXT_I_PUSH_INT, 1);
    case DGXT_VAR_STORE:
    case DGXT_VAR_INCR:
        if (param) return dgxt_comp_emit8_16(c, op == DGXT_VAR_STORE ? DGXT_I_PARAM_SET : DGXT_I_PARAM_INCR, (uint8_t)v->operand, v->name);
        break;
    default:
        break;
    }
    const char *verb     = op == DGXT_VAR_UNSET ? "can't unset \"" : "can't set \"";
    bool        guessing = kind_guessing(c);
    if (!param) dgxt_comp_fail(c, v->pos, verb, name, "\": variable is read-only", NULL);
    else
        dgxt_comp_fail(c, v->pos, verb, name,
                       op == DGXT_VAR_UNSET ? "\": a variable of the class is never unset"
                                            : "\": a variable of the class is an integer, which only set and incr change",
                       NULL);
    if (!kind_end(c, guessing)) return false;
    /* the error kept: the operation on the global variable of the name, which leaves the stack as it would */
    dgxt_cvar_t g = {.form = DGXT_FORM_G, .index = NONE, .pos = v->pos};
    return dgxt_comp_name(c, name, strlen(name), DGXT_NAME_VARIABLE, &g.operand) && dgxt_comp_var_op(c, &g, op, extra);
}

bool dgxt_comp_param_incr(dgxt_comp_t *c, const dgxt_cvar_t *v, int8_t k)
{
    uint8_t bytes[] = {DGXT_I_PARAM_INCR_K, (uint8_t)v->operand, (uint8_t)v->name, (uint8_t)(v->name >> 8), (uint8_t)k};
    return put(c, bytes, sizeof bytes, NONE);
}

/* ---- Constants ---------------------------------------------------------- */

/*
 * A constant is in place of its name: in every word of the file, of its
 * procedures and of the code compiled with them, $name gives its value as
 * a literal written there would, and an expression reads it as such a
 * literal. Nothing of it is kept for when the code runs. The constants of
 * a file are read before it is compiled, in the order of their lines, so
 * that a procedure defined before const sees them too and the value of
 * one folds only the constants before it.
 */

/* whether the text of len bytes holds kw of n bytes somewhere */
static bool has_text(const char *text, size_t len, const char *kw, size_t n)
{
    for (const char *at = text, *end = text + len; (size_t)(end - at) >= n;) {
        const char *p = memchr(at, kw[0], (size_t)(end - at) - n + 1);
        if (!p) return false;
        if (!memcmp(p, kw, n)) return true;
        at = p + 1;
    }
    return false;
}

/* whether a text names the core command kw, ::kw too */
static bool names_core(const char *text, size_t len, const char *kw)
{
    size_t n = strlen(kw);
    while (len > n && text[0] == ':' && text[1] == ':')
        text += 2, len -= 2;
    return len == n && !memcmp(text, kw, n);
}

/* the number of a constant of the name the file being compiled sees, for dgxt_fold() */
static bool fold_name(void *arg, const char *name, size_t len, dgxt_num_t *num)
{
    const cconst_t *k = const_named(arg, name, len);
    if (!k || k->ambiguous || k->num.kind == DGXT_NUM_NONE) return false;
    *num = k->num;
    return true;
}

/* adds a constant, its name and its text texts of the pool, of file, NONE for the descriptions */
static bool add_const(dgxt_comp_t *c, uint32_t name, uint32_t text, uint32_t file, uint32_t pos)
{
    if (c->cconsts.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, pos, "too many constants (more than 65535)", NULL);
    const str_t *t   = &AT(c->strs, str_t, text);
    dgxt_num_t   num = {DGXT_NUM_NONE, {0}};
    /* the number the executor reads of its text, 0x10 too, for the values folded after it */
    dgxt_num_kind_t k = dgxt_num_parse(t->bytes, t->len, &num);
    if (k != DGXT_NUM_INT && k != DGXT_NUM_FLOAT) num.kind = DGXT_NUM_NONE;
    if (!PUSH(c, c->cconsts, cconst_t, ((cconst_t){name, text, AT(c->strs, str_t, name).cnst, file, pos, num, false, false}))) return false;
    AT(c->strs, str_t, name).cnst = c->cconsts.len - 1;
    return true;
}

/* refuses a command const or enum: why, the pieces joined up to a NULL, kept in the pool for the compiling of the command; false */
static bool const_refuse(dgxt_comp_t *c, ...)
{
    char    why[DGXT_COMPILE_ERROR_MAX];
    size_t  n = 0;
    va_list ap;
    va_start(ap, c);
    for (const char *s; (s = va_arg(ap, const char *));)
        for (; *s && n + 1 < sizeof why; s++)
            why[n++] = *s;
    va_end(ap);
    why[n] = 0;
    intern(c, why, n, &c->const_why);
    return false;
}

/*
 * The value of a constant, word w of const: written as it is, constants in
 * place of their names, or $(...) or [expr {...}] of numbers and the
 * constants before it, folded. Its text into *text; false when refused, or failed.
 */
static bool const_value(dgxt_comp_t *c, uint32_t w, const char *name, uint32_t *text)
{
    static const char form[] = "\": the value of a constant is written as it is, or as [expr {...}] of numbers and constants";
    const char       *t;
    size_t            len;
    if (!word_at(c, w)->expand && const_len(c, w) != DGXT_PARSE_SUBST) return const_text(c, w, &t, &len) && intern(c, t, len, text);
    dgxt_part_kind_t kind = word_at(c, w)->nparts == 1 ? (dgxt_part_kind_t)part_at(c, word_at(c, w)->part)->kind : DGXT_PART_TEXT;
    if (word_at(c, w)->expand || (kind != DGXT_PART_CMD && kind != DGXT_PART_EXPR)) return const_refuse(c, "const \"", name, form, NULL);
    uint32_t            nw = c->p.nwords, np = c->p.nparts, nn = c->p.nnodes, from, to, root, at = word_at(c, w)->part;
    uint32_t            start = part_at(c, at)->start, end = start + part_at(c, at)->len;
    bool                ok = true;
    dgxt_cmd_t          cmd, after;
    dgxt_parse_status_t st = DGXT_PARSE_OK;
    if (kind == DGXT_PART_EXPR) from = start, to = end;
    else {
        while ((st = dgxt_parse_command(&c->p, start, end, 1, &cmd)) == DGXT_PARSE_FULL)
            if (!parse_room(c)) return false;
        uint32_t e = cmd.word;
        if (st != DGXT_PARSE_OK || cmd.nwords != 2 || word_at(c, e)->expand || const_len(c, e) != 4 || !const_text(c, e, &t, &len) ||
            memcmp(t, "expr", 4) || !source_of(c, e + 1, &from, &to))
            ok = const_refuse(c, "const \"", name, form, NULL);
        while (ok && (st = dgxt_parse_command(&c->p, cmd.next, end, 1, &after)) == DGXT_PARSE_FULL)
            if (!parse_room(c)) return false;
        if (ok && (st != DGXT_PARSE_OK || after.nwords)) ok = const_refuse(c, "const \"", name, form, NULL);
    }
    while (ok && (st = dgxt_parse_expr(&c->p, from, to, 2, &root)) == DGXT_PARSE_FULL)
        if (!parse_room(c)) return false;
    if (ok && st != DGXT_PARSE_OK) {
        char msg[DGXT_COMPILE_ERROR_MAX];
        dgxt_parse_error(&c->p, msg, sizeof msg);
        ok = const_refuse(c, "const \"", name, "\": ", msg, NULL);
    }
    dgxt_num_t num;
    char       why[DGXT_COMPILE_ERROR_MAX];
    if (ok && !dgxt_fold(c->m, &c->p, nn, root, fold_name, c, &num, why, sizeof why))
        ok = why[0] ? const_refuse(c, "const \"", name, "\": ", why, NULL) : oom(c);
    c->p.nwords = nw;
    c->p.nparts = np;
    c->p.nnodes = nn;
    if (!ok) return false;
    char   buf[DGXT_NUM_TEXT_MAX];
    size_t n = num.kind == DGXT_NUM_INT ? dgxt_num_int_text(num.i, buf) : dgxt_num_float_text(num.f, buf);
    return intern(c, buf, n, text);
}

/* a command const of file f at the top level, read before the file is compiled: false when refused, or failed */
static bool const_declare(dgxt_comp_t *c, const dgxt_cmd_t *cmd, uint32_t f)
{
    const char *name;
    size_t      len;
    uint32_t    s = 0, text, w = cmd->word + 1; /* intern() sets s; GCC 13 at -O2 does not see that */
    if (cmd->nwords != 3) return const_refuse(c, "wrong # args: should be \"const varName value\"", NULL);
    if (word_at(c, w)->expand || dgxt_parse_text(&c->p, word_at(c, w)->part, word_at(c, w)->nparts, NULL, 0) == DGXT_PARSE_SUBST)
        return const_refuse(c, "const: the name of a constant is written as it is, with no substitution", NULL);
    if (!const_text(c, w, &name, &len) || !intern(c, name, len, &s)) return false;
    name = AT(c->strs, str_t, s).bytes;
    if (!len || has_namespace(name, len) || field_at(name, len)) return const_refuse(c, "const: \"", name, "\" is no simple name of a variable", NULL);
    const cconst_t *k = const_named(c, name, len);
    if (k && !k->member)
        return const_refuse(c, "const: \"", name, k->file == NONE ? "\" is a constant of the descriptions" : "\" is declared twice in the file",
                            NULL);
    return const_value(c, cmd->word + 2, name, &text) && add_const(c, s, text, f, word_at(c, cmd->word)->start);
}

/*
 * A command enum of file f at the top level: enum kind member ..., the
 * members of an enum of numbers the descriptions declare with file, each
 * a name or {name number}, numbered on from 0 or from the number before;
 * false when refused, or failed.
 */
static bool enum_declare(dgxt_comp_t *c, const dgxt_cmd_t *cmd, uint32_t f)
{
    const char *kind, *name;
    size_t      klen, nlen;
    uint32_t    w = cmd->word + 1;
    if (cmd->nwords < 2) return const_refuse(c, "wrong # args: should be \"enum name ?member ...?\"", NULL);
    for (uint32_t i = 1; i < cmd->nwords; i++) {
        const dgxt_word_t *wd = word_at(c, w + i - 1);
        if (wd->expand || dgxt_parse_text(&c->p, wd->part, wd->nparts, NULL, 0) == DGXT_PARSE_SUBST)
            return const_refuse(c, "enum: its name and its members are written as they are, with no substitution", NULL);
    }
    uint32_t ks;
    if (!const_text(c, w, &kind, &klen) || !intern(c, kind, klen, &ks)) return false;
    kind                      = AT(c->strs, str_t, ks).bytes;
    const dgxt_tcmd_enum_t *e = dgxt_tcmd_enum(c->opts.cmds, kind, klen);
    if (!e) return const_refuse(c, "enum: no enum \"", kind, "\" is described whose members a file gives: enum ", kind, " file", NULL);
    if (!e->by_file) return const_refuse(c, "enum: the members of enum \"", kind, "\" are those of the descriptions", NULL);
    uint32_t en = (uint32_t)(e - c->opts.cmds->enums);
    for (uint32_t i = 0; i < c->fenums.len; i++)
        if (AT(c->fenums, fenum_t, i).file == f && AT(c->fenums, fenum_t, i).e == en)
            return const_refuse(c, "enum: the members of enum \"", kind, "\" are given twice in the file", NULL);
    uint32_t first = c->fmembers.len;
    int32_t  next  = 0;
    bool     more  = true; /* a number follows that of the member before */
    for (uint32_t i = 2; i < cmd->nwords; i++) {
        uint32_t     s, list, n = 0, ns;
        dgxt_error_t err;
        const char  *text;
        size_t       len;
        dgxt_num_t   num = {.kind = DGXT_NUM_INT, .i = next};
        if (!const_text(c, cmd->word + i, &text, &len) || !intern(c, text, len, &s) || !parse_list(c, s, &list, &err)) return false;
        if (list != NOT_LIST) n = AT(c->lists, lst_t, list).count;
        text = AT(c->strs, str_t, s).bytes;
        if (n < 1 || n > 2) return const_refuse(c, "enum ", kind, ": \"", text, "\" is no member, a name or {name number}", NULL);
        name = dgxt_comp_split_item(c, list, 0, &nlen);
        dgxt_num_t as_num;
        /* a name that reads as a number would be taken for the number, which a word of the enum may be */
        if (!nlen || has_namespace(name, nlen) || field_at(name, nlen) || memchr(name, ' ', nlen) || dgxt_num_parse(name, nlen, &as_num) != DGXT_NUM_NONE)
            return const_refuse(c, "enum ", kind, ": \"", text, "\" is no name of a member", NULL);
        if (n == 1 && i > 2 && !more)
            return const_refuse(c, "enum ", kind, ": the number of member \"", text, "\" would be past 2147483647", NULL);
        if (!intern(c, name, nlen, &ns)) return false;
        if (n == 2) {
            size_t      vlen;
            uint32_t    vs;
            const char *value = dgxt_comp_split_item(c, list, 1, &vlen);
            if (dgxt_num_parse(value, vlen, &num) != DGXT_NUM_INT) {
                if (!intern(c, value, vlen, &vs)) return false;
                return const_refuse(c, "enum ", kind, ": the number \"", AT(c->strs, str_t, vs).bytes, "\" of member \"", AT(c->strs, str_t, ns).bytes,
                                    "\" is no integer of 32 bits", NULL);
            }
        }
        for (uint32_t j = first; j < c->fmembers.len; j++)
            if (AT(c->fmembers, fmember_t, j).name == ns) return const_refuse(c, "enum ", kind, ": the member \"", AT(c->strs, str_t, ns).bytes, "\" is given twice", NULL);
        if (!PUSH(c, c->fmembers, fmember_t, ((fmember_t){ns, num.i}))) return false;
        more = num.i != INT32_MAX;
        next = more ? num.i + 1 : 0;
    }
    return PUSH(c, c->fenums, fenum_t, ((fenum_t){f, word_at(c, cmd->word)->start, en, first, c->fmembers.len - first}));
}

/* the constants and the enums of file f being compiled: each command const or enum at its top level, written as it is */
static bool const_scan(dgxt_comp_t *c, uint32_t f)
{
    uint32_t pos = 0, nw = c->p.nwords, np = c->p.nparts;
    if (c->opts.root != DGXT_BLOCK_SCRIPT || c->opts.uncompiled) return true;
    /* most files have neither word at all */
    if (!has_text(c->p.src, c->p.len, "const", 5) && !has_text(c->p.src, c->p.len, "enum", 4)) return true;
    bool ok = true;
    while (ok) {
        dgxt_cmd_t          cmd;
        dgxt_parse_status_t st = dgxt_parse_command(&c->p, pos, c->p.len, 0, &cmd);
        if (st == DGXT_PARSE_FULL) {
            ok = parse_room(c);
            continue;
        }
        if (st != DGXT_PARSE_OK || !cmd.nwords) break;
        const char *text;
        size_t      len;
        uint32_t    w = cmd.word;
        if (!word_at(c, w)->expand && const_len(c, w) != DGXT_PARSE_SUBST) {
            ok = const_text(c, w, &text, &len);
            bool is_const = ok && names_core(text, len, "const"), is_enum = ok && !is_const && names_core(text, len, "enum");
            if ((is_const && !const_declare(c, &cmd, f)) || (is_enum && !enum_declare(c, &cmd, f))) {
                /* refused: the compiling of the command says why; the constants after it may need it */
                ok                               = !c->failed;
                AT(c->cbad, uint32_t, 2 * f)     = word_at(c, w)->start;
                AT(c->cbad, uint32_t, 2 * f + 1) = c->const_why;
                break;
            }
        }
        c->p.nwords = nw;
        c->p.nparts = np;
        pos         = cmd.next;
    }
    c->p.nwords = nw;
    c->p.nparts = np;
    return ok;
}

bool dgxt_compile_const(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t   pos = dgxt_comp_pos(c, cmd, 0);
    builder_t *b   = c->b;
    if (!cmd->depth && !b->outer && b->kind == DGXT_BLOCK_SCRIPT && c->opts.root == DGXT_BLOCK_SCRIPT && !c->opts.uncompiled && c->line_fixed == NONE) {
        if (pos == AT(c->cbad, uint32_t, 2 * c->file))
            return dgxt_comp_fail(c, pos, AT(c->strs, str_t, AT(c->cbad, uint32_t, 2 * c->file + 1)).bytes, NULL);
        for (uint32_t i = c->cconsts.len; i--;) {
            const cconst_t *k = &AT(c->cconsts, cconst_t, i);
            if (k->file == c->file && k->pos == pos) return cmd->discard || dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
        }
    }
    return dgxt_comp_fail(c, pos, "const stands only at the top level of a file", NULL);
}

bool dgxt_compile_enum(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t   pos = dgxt_comp_pos(c, cmd, 0);
    builder_t *b   = c->b;
    if (!cmd->depth && !b->outer && b->kind == DGXT_BLOCK_SCRIPT && c->opts.root == DGXT_BLOCK_SCRIPT && !c->opts.uncompiled && c->line_fixed == NONE) {
        if (pos == AT(c->cbad, uint32_t, 2 * c->file))
            return dgxt_comp_fail(c, pos, AT(c->strs, str_t, AT(c->cbad, uint32_t, 2 * c->file + 1)).bytes, NULL);
        for (uint32_t i = 0; i < c->fenums.len; i++) {
            const fenum_t *e = &AT(c->fenums, fenum_t, i);
            if (e->file == c->file && e->pos == pos) return cmd->discard || dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
        }
    }
    return dgxt_comp_fail(c, pos, "enum stands only at the top level of a file", NULL);
}

/* the error of a word that is no member of enum e: its members told when they are few */
static bool bad_member(dgxt_comp_t *c, const dgxt_tcmd_enum_t *e, const fenum_t *fe, const char *text, size_t len, uint32_t pos)
{
    uint32_t count = fe ? fe->count : e->count;
    if (!err_begin(c, pos)) return false;
    err_put(c, "bad ", 4);
    err_put(c, e->name, strlen(e->name));
    err_put(c, " \"", 2);
    err_put(c, text, len);
    if (!count) {
        static const char none[] = "\": enum ";
        err_put(c, none, sizeof none - 1);
        err_put(c, e->name, strlen(e->name));
        err_put(c, " has no members", 15);
        return false;
    }
    if (count > 8) {
        static const char many[] = "\": no member of enum ";
        err_put(c, many, sizeof many - 1);
        err_put(c, e->name, strlen(e->name));
        return false;
    }
    err_put(c, "\": must be ", 11);
    for (uint32_t i = 0; i < count; i++) {
        const char *name = fe ? AT(c->strs, str_t, AT(c->fmembers, fmember_t, fe->first + i).name).bytes : c->opts.cmds->consts[e->first + i].name;
        if (i) err_put(c, count > 2 ? ", " : " ", count > 2 ? 2 : 1);
        if (i && i + 1 == count) err_put(c, "or ", 3);
        err_put(c, name, strlen(name));
    }
    return false;
}

/*
 * The number of a member of enum e, of the descriptions, or with by_file of
 * the enum the file being compiled gives, or in a method of a class one of
 * the files of the classes above it gives; false with the error of one
 * that is no member.
 */
static bool enum_number(dgxt_comp_t *c, const dgxt_tcmd_enum_t *e, const char *text, size_t len, uint32_t pos, int32_t *number)
{
    const fenum_t *fe    = NULL;
    bool           found = false;
    *number              = 0;
    if (e->by_file) {
        uint32_t en = (uint32_t)(e - c->opts.cmds->enums);
        for (uint32_t i = 0; i < c->fenums.len && !fe; i++)
            if (AT(c->fenums, fenum_t, i).file == c->file && AT(c->fenums, fenum_t, i).e == en) fe = &AT(c->fenums, fenum_t, i);
        for (uint32_t i = 0; i < c->fenums.len && !fe && c->sight != NONE; i++)
            if (AT(c->fenums, fenum_t, i).e == en && sees_file(c, c->sight, AT(c->fenums, fenum_t, i).file)) fe = &AT(c->fenums, fenum_t, i);
        if (!fe)
            return fail_quoting(c, pos, "the members of enum \"", e->name, strlen(e->name),
                                "\" are those the file gives at its top level, and it gives none: enum name member ...");
        for (uint32_t i = 0; i < fe->count && !found; i++) {
            const fmember_t *m = &AT(c->fmembers, fmember_t, fe->first + i);
            const str_t     *n = &AT(c->strs, str_t, m->name);
            if ((found = n->len == len && !memcmp(n->bytes, text, len))) *number = m->number;
        }
    } else
        for (uint32_t i = 0; i < e->count && !found; i++) {
            const dgxt_tcmd_const_t *k = &c->opts.cmds->consts[e->first + i];
            if ((found = strlen(k->name) == len && !memcmp(k->name, text, len))) *number = k->num.i;
        }
    return found || bad_member(c, e, fe, text, len, pos);
}

bool dgxt_comp_enum_word(dgxt_comp_t *c, const dgx_tcl_word_t *w, const char **text, size_t *len, uint32_t pos)
{
    const dgxt_tcmd_enum_t *e = dgxt_tcmd_word_enum(c->opts.cmds, w);
    dgxt_num_t              num;
    int32_t                 number;
    if (!e || dgxt_num_parse(*text, *len, &num) != DGXT_NUM_NONE) return true;
    if (!enum_number(c, e, *text, *len, pos, &number)) return false;
    char     buf[DGXT_NUM_TEXT_MAX];
    size_t   n = dgxt_num_int_text(number, buf);
    uint32_t s;
    if (!intern(c, buf, n, &s)) return false;
    *text = AT(c->strs, str_t, s).bytes;
    *len  = n;
    return true;
}

/* the members of the enums the files give, for opts.enums */
static void tell_enums(dgxt_comp_t *c)
{
    for (uint32_t i = 0; c->opts.enums && i < c->fenums.len; i++) {
        const fenum_t *e = &AT(c->fenums, fenum_t, i);
        for (uint32_t k = 0; k < e->count; k++) {
            const fmember_t *m = &AT(c->fmembers, fmember_t, e->first + k);
            c->opts.enums(c->opts.enums_arg, e->file, c->opts.cmds->enums[e->e].name, AT(c->strs, str_t, m->name).bytes, m->number);
        }
    }
}

/* the constants of the descriptions, the lines const and the members of their enums: seen by every file */
static bool desc_consts(dgxt_comp_t *c)
{
    const dgxt_tcmd_t *t = c->opts.cmds;
    for (uint32_t i = 0; t && i < t->nconsts; i++) {
        uint32_t name, text;
        if (t->consts[i].named) continue;
        if (!intern(c, t->consts[i].name, strlen(t->consts[i].name), &name) || !intern(c, t->consts[i].text, strlen(t->consts[i].text), &text))
            return false;
        /* a constant and members of enums, or members of two, of one name: one constant of one value, else a name of none */
        uint32_t had = AT(c->strs, str_t, name).cnst;
        if (had != NONE) {
            cconst_t *k = &AT(c->cconsts, cconst_t, had);
            if (k->text != text && !dgxt_tcmd_same_value(&k->num, &t->consts[i].num)) k->ambiguous = true;
            k->member = k->member && t->consts[i].member;
            continue;
        }
        if (!add_const(c, name, text, NONE, 0)) return false;
        AT(c->cconsts, cconst_t, c->cconsts.len - 1).member = t->consts[i].member;
    }
    return true;
}

/* ---- Variables ---------------------------------------------------------- */

/*
 * The builder of the block whose frame the code being compiled runs in: a
 * body or an expression runs in that of the code around it, but for the
 * body of uplevel, which runs in a frame of its own choosing.
 */
static builder_t *frame_builder(const dgxt_comp_t *c)
{
    builder_t *b = c->b;
    while ((b->kind == DGXT_BLOCK_BODY || b->kind == DGXT_BLOCK_EXPR) && b->outer && !b->named)
        b = b->outer;
    return b;
}

bool dgxt_comp_named_frame(const dgxt_comp_t *c)
{
    const builder_t *b = frame_builder(c);
    return b->named || (c->opts.named && b->kind != DGXT_BLOCK_PROC && !b->outer);
}

bool dgxt_comp_global_level(const dgxt_comp_t *c)
{
    return frame_builder(c)->kind != DGXT_BLOCK_PROC && !dgxt_comp_named_frame(c);
}

bool dgxt_comp_no_proc(const dgxt_comp_t *c)
{
    /* a script Tcl compiles when its command runs, as that of eval, without the procedure around it */
    for (const builder_t *b = c->b; b; b = b->outer) {
        if (b->evals) return true;
        if (!((b->kind == DGXT_BLOCK_BODY || b->kind == DGXT_BLOCK_EXPR) && b->outer && !b->named)) break;
    }
    return frame_builder(c)->kind != DGXT_BLOCK_PROC;
}

bool dgxt_comp_local(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, uint8_t *slot)
{
    builder_t *b = frame_builder(c);
    uint32_t   s;
    if (b->kind != DGXT_BLOCK_PROC) return internal(c, "no locals");
    if (!intern(c, name, len, &s)) return false;
    for (uint32_t i = 0; i < b->locals.len; i++)
        if (AT(b->locals, uint32_t, i) == s) {
            *slot = (uint8_t)i;
            return true;
        }
    if (b->locals.len >= DGXT_MAX_LOCALS) return dgxt_comp_fail(c, pos, "too many local variables in a procedure (more than 255)", NULL);
    *slot = (uint8_t)b->locals.len;
    return PUSH(c, b->locals, uint32_t, s);
}

void dgxt_comp_finds_vars(dgxt_comp_t *c)
{
    frame_builder(c)->finds = true;
}

bool dgxt_comp_has_locals(const dgxt_comp_t *c)
{
    return frame_builder(c)->kind == DGXT_BLOCK_PROC;
}

bool dgxt_comp_hidden(dgxt_comp_t *c, uint32_t count, uint32_t pos, uint8_t *slot)
{
    builder_t *b = frame_builder(c);
    for (uint32_t i = 0; i < b->hidden.len; i++) {
        hidden_t *h = &AT(b->hidden, hidden_t, i);
        if (h->busy || h->count != count) continue;
        h->busy = true;
        *slot   = h->slot;
        return true;
    }
    if (b->locals.len + count > DGXT_MAX_LOCALS) return dgxt_comp_fail(c, pos, "too many local variables in a procedure (more than 255)", NULL);
    *slot = (uint8_t)b->locals.len;
    /* a name no text interns: none finds these */
    for (uint32_t i = 0; i < count; i++)
        if (!PUSH(c, b->locals, uint32_t, NONE)) return false;
    return PUSH(c, b->hidden, hidden_t, ((hidden_t){*slot, (uint8_t)count, true}));
}

void dgxt_comp_hidden_end(dgxt_comp_t *c, uint8_t slot)
{
    builder_t *b = frame_builder(c);
    for (uint32_t i = 0; i < b->hidden.len; i++)
        if (AT(b->hidden, hidden_t, i).slot == slot) AT(b->hidden, hidden_t, i).busy = false;
}

static bool has_namespace(const char *name, size_t len)
{
    for (size_t i = 0; i + 1 < len; i++)
        if (name[i] == ':' && name[i + 1] == ':') return true;
    return false;
}

/*
 * The variable whose name, without its field, is name: a local, or a global
 * one by a leading :: or at the global level. The name of a global variable
 * stays in the module as written, ::x as well, for messages to quote it as
 * Tcl does; the executor finds the variable without the ::.
 */
static bool var_base(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, bool field, dgxt_cvar_t *v)
{
    const char *written = name;
    size_t      wlen    = len;
    bool        global  = false;
    if (len >= 2 && name[0] == ':' && name[1] == ':') {
        while (len && *name == ':')
            name++, len--;
        global = true;
    }
    if (has_namespace(name, len)) return dgxt_comp_fail(c, pos, "namespaces are not supported", NULL);
    /* a constant, ::name too; in a method, a variable of its class */
    uint32_t number;
    uint8_t  form = var_form(c, name, len, global, &number);
    if (global && form != DGXT_CFORM_CONST) form = 0;
    if (form) return member_var(c, name, len, pos, field, form, number, v);
    if (global || dgxt_comp_global_level(c)) {
        v->form = field ? DGXT_FORM_GE : DGXT_FORM_G;
        return dgxt_comp_name(c, written, wlen, DGXT_NAME_VARIABLE, &v->operand);
    }
    /* a local of a frame the compiler does not know, found by its name when the code runs */
    if (dgxt_comp_named_frame(c)) {
        v->form = DGXT_FORM_S;
        return true;
    }
    uint8_t slot;
    if (!dgxt_comp_local(c, name, len, pos, &slot)) return false;
    v->form    = field ? DGXT_FORM_LE : DGXT_FORM_L;
    v->operand = slot;
    return true;
}

/* where the field of a name a(b) begins, at the first (, when it ends with ); 0 when it has none */
static size_t field_at(const char *name, size_t len)
{
    if (len < 2 || name[len - 1] != ')') return 0;
    const char *open = memchr(name, '(', len - 1);
    return open ? (size_t)(open - name) + 1 : 0;
}

void dgxt_comp_mark_global(dgxt_comp_t *c, uint8_t slot)
{
    builder_t *b = frame_builder(c);
    b->globals[slot / 32] |= 1u << (slot % 32);
}

/*
 * A field of a structure of the program, written as it is: checked against
 * the description of the structure when the variable is the global one, a
 * global variable here or a local that global named. name is that of the
 * variable as written, ::name too, without its field.
 */
static bool check_cfield(dgxt_comp_t *c, const char *name, size_t len, const char *field, size_t flen, bool global, uint32_t pos)
{
    if (len >= 2 && name[0] == ':' && name[1] == ':')
        while (len && *name == ':')
            name++, len--;
    const dgxt_tcmd_struct_t *st = global ? dgxt_tcmd_struct(c->opts.cmds, name, len) : NULL;
    if (!st || dgxt_cstruct_find(&st->desc, field, flen) >= 0) return true;
    /* of a path the first step is the field */
    if (!dgxt_path_whole(field, flen)) {
        const char *rest = field, *step;
        size_t      left = flen, slen;
        dgxt_path_step(&rest, &left, &step, &slen);
        if (dgxt_cstruct_find(&st->desc, step, slen) >= 0) return true;
        field = step, flen = slen;
    }
    char text[DGXT_COMPILE_ERROR_MAX];
    dgxt_cstruct_field_error(&st->desc, name, len, field, flen, text, sizeof text);
    return dgxt_comp_fail(c, pos, text, NULL);
}

/* whether a variable of a field form is the global one: .ge, or a local of a procedure that global named */
static bool cvar_global(const dgxt_comp_t *c, const dgxt_cvar_t *v)
{
    return v->form == DGXT_FORM_GE || (v->form == DGXT_FORM_LE && (frame_builder(c)->globals[v->operand / 32] & (1u << (v->operand % 32))));
}

/* the variable of a constant name; check: a field of a structure of the program is checked, as info exists does not */
static bool var_name(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, dgxt_cvar_t *v, bool check)
{
    size_t field = field_at(name, len);
    v->index     = NONE;
    if (field && !intern(c, name + field, len - field - 1, &v->index)) return false;
    if (!var_base(c, name, field ? field - 1 : len, pos, field != 0, v)) return false;
    /* found by its name when it runs: the whole name, its field too, is pushed */
    if (v->form == DGXT_FORM_S) return intern(c, name, len, &v->index);
    return !field || !check || check_cfield(c, name, field - 1, name + field, len - field - 1, cvar_global(c, v), pos);
}

bool dgxt_comp_var_name(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, dgxt_cvar_t *v)
{
    return var_name(c, name, len, pos, v, true);
}

bool dgxt_comp_check_var(dgxt_comp_t *c, const char *name, size_t len, bool global, uint32_t pos)
{
    size_t field = field_at(name, len);
    /* a command that finds the variable by its name when it runs finds no variable of a class and no field of the owner */
    if (!global &&
        !dgxt_comp_not_member(c, name, field ? field - 1 : len, pos, ", which a command that finds a variable by its name when it runs cannot take"))
        return false;
    if (!field || !c->opts.cmds || !c->opts.cmds->nstructs) return true;
    const char *base = name;
    size_t      blen = field - 1;
    global           = global || (blen >= 2 && base[0] == ':' && base[1] == ':');
    if (!global && !dgxt_comp_global_level(c)) {
        /* a local of the procedure that global named, which the call finds by its name */
        builder_t *b = frame_builder(c);
        uint32_t   s;
        if (!intern(c, base, blen, &s)) return false;
        for (uint32_t i = 0; i < b->locals.len && !global; i++)
            global = AT(b->locals, uint32_t, i) == s && (b->globals[i / 32] & (1u << (i % 32)));
    } else global = true;
    return check_cfield(c, base, blen, name + field, len - field - 1, global, pos);
}

bool dgxt_comp_var_push(dgxt_comp_t *c, const dgxt_cvar_t *v)
{
    if (v->index == NONE) return true;
    const str_t *s = &AT(c->strs, str_t, v->index);
    return dgxt_comp_push_text(c, s->bytes, s->len);
}

bool dgxt_comp_store_void(dgxt_comp_t *c, const dgxt_cvar_t *v)
{
    if (v->form == DGXT_CFORM_ELEM) return dgxt_comp_elem(c, v, DGXT_ELEM_STORE_VOID);
    if (v->form == DGXT_CFORM_PARAM) return dgxt_comp_emit8_16(c, DGXT_I_PARAM_SET_VOID, (uint8_t)v->operand, v->name);
    /* an error, or one kept, after which the value written is left as STORE leaves it */
    if (v->form == DGXT_CFORM_FIELD || v->form == DGXT_CFORM_CONST) return member_op(c, v, DGXT_VAR_STORE, 0) && dgxt_comp_pop(c);
    if (v->form == DGXT_FORM_L) return dgxt_comp_emit8(c, DGXT_I_STORE_L_VOID, (uint8_t)v->operand);
    if (v->form == DGXT_FORM_G) return dgxt_comp_emit16(c, DGXT_I_STORE_G_VOID, v->operand);
    return dgxt_comp_var_op(c, v, DGXT_VAR_STORE, 0) && dgxt_comp_pop(c);
}

bool dgxt_comp_var_op(dgxt_comp_t *c, const dgxt_cvar_t *v, dgxt_var_op_t op, uint8_t extra)
{
    if (v->form == DGXT_CFORM_ELEM)
        return dgxt_comp_elem(c, v, op == DGXT_VAR_STORE ? DGXT_ELEM_STORE : op == DGXT_VAR_INCR ? DGXT_ELEM_INCR : DGXT_ELEM_LOAD);
    if (v->form >= DGXT_FORMS) return member_op(c, v, op, extra);
    uint8_t bytes[4], n = 0;
    bytes[n++] = DGXT_I_VAR_OP(op, v->form);
    if (v->form == DGXT_FORM_L || v->form == DGXT_FORM_LE) bytes[n++] = (uint8_t)v->operand;
    else if (v->form == DGXT_FORM_G || v->form == DGXT_FORM_GE) {
        bytes[n++] = (uint8_t)v->operand;
        bytes[n++] = (uint8_t)(v->operand >> 8);
    }
    if (op == DGXT_VAR_APPEND || op == DGXT_VAR_LAPPEND || op == DGXT_VAR_UNSET) bytes[n++] = extra;
    return put(c, bytes, n, NONE);
}

/* ---- Elements of a vector ----------------------------------------------- */

/*
 * The index of $v(...) or of a word v(...) in its values: one integer or
 * two with a comma between, each a value, an integer written or a
 * substitution, or a value + or - another (ELEM of code.h).
 */
typedef struct
{
    struct
    {
        uint32_t part, count; /* of a substitution its parts; part NONE for an integer */
        int32_t  k;
        uint32_t start, len; /* a step written out: part is STEP */
    } v[DGXT_PATH_MAX];
    uint32_t n;
    uint8_t  shape;
    int8_t   add[2]; /* what elem_index() took from the values */
    bool     path;   /* the steps of a path, as PATH takes them */
} index_t;

#define STEP (NONE - 1)

/* reads the index in count parts from first, skip bytes left off its start and cut off its end; false when it is no such index */
static bool split_index(const dgxt_comp_t *c, uint32_t first, uint32_t count, uint32_t skip, uint32_t cut, index_t *ix)
{
    /* what comes next: a value, what follows one, a value after a sign, what follows that */
    enum
    {
        VALUE,
        AFTER,
        SECOND,
        END
    } next = VALUE;
    *ix    = (index_t){0};
    for (uint32_t i = first; i < first + count; i++) {
        dgxt_part_t t = *part_at(c, i);
        if (i == first) t.start += skip, t.len -= skip;
        if (i == first + count - 1) t.len -= cut;
        if (t.kind == DGXT_PART_BS) return false;
        if (t.kind != DGXT_PART_TEXT) {
            if (next != VALUE && next != SECOND) return false;
            ix->v[ix->n].part    = i;
            ix->v[ix->n++].count = 1 + t.count;
            next                 = next == VALUE ? AFTER : END;
            i += t.count;
            continue;
        }
        const char *s = c->p.src + t.start, *end = s + t.len;
        while (s < end) {
            if (next == VALUE || next == SECOND) {
                const char *from = s;
                if (next == VALUE && *s == '-') s++;
                while (s < end && *s >= '0' && *s <= '9')
                    s++;
                if (!dgxt_comp_exact_int(from, (size_t)(s - from), &ix->v[ix->n].k)) return false;
                ix->v[ix->n++].part = NONE;
                next                = next == VALUE ? AFTER : END;
            } else if (next == AFTER && (*s == '+' || *s == '-')) {
                ix->shape |= (uint8_t)((*s++ == '+' ? DGXT_ELEM_PLUS : DGXT_ELEM_MINUS) << (ix->shape & DGXT_ELEM_TWO ? 2 : 0));
                next = SECOND;
            } else if (*s == ',' && !(ix->shape & DGXT_ELEM_TWO)) {
                ix->shape |= DGXT_ELEM_TWO;
                if (++s < end && *s == ' ') ix->shape |= DGXT_ELEM_SPACE, s++;
                next = VALUE;
            } else return false;
        }
    }
    return next == AFTER || next == END;
}

/*
 * As split_index(), of a path (PATH of code.h): steps with dots between, each written out, or a substitution, or, one of
 * them, a substitution and a small constant added to it. A name after a dot, and a step in pieces, are left to the text.
 */
static bool split_path(const dgxt_comp_t *c, uint32_t first, uint32_t count, uint32_t skip, uint32_t cut, index_t *ix)
{
    bool open = true; /* a step may begin here */
    *ix       = (index_t){.path = true};
    for (uint32_t i = first; i < first + count; i++) {
        dgxt_part_t t = *part_at(c, i);
        if (i == first) t.start += skip, t.len -= skip;
        if (i == first + count - 1) t.len -= cut;
        if (t.kind == DGXT_PART_BS) return false;
        if (t.kind != DGXT_PART_TEXT) {
            if (!open || ix->n == DGXT_PATH_MAX) return false;
            ix->v[ix->n].part    = i;
            ix->v[ix->n++].count = 1 + t.count;
            open                 = false;
            i += t.count;
            continue;
        }
        const char *s = c->p.src + t.start, *end = s + t.len;
        if (!open && s < end && *s != '.') {
            /* after a substitution: + or - and an integer, once */
            const char *from = s;
            int32_t     k;
            while (s < end && *s != '.')
                s++;
            if (ix->add[0] || (*from != '+' && *from != '-') || !dgxt_comp_exact_int(from + 1, (size_t)(s - from - 1), &k) || k <= 0 || k > 127)
                return false;
            ix->add[0] = (int8_t)(*from == '+' ? k : -k);
            ix->shape  = (uint8_t)((ix->n - 1) << 4);
        }
        while (s < end) {
            if (!open) {
                s++, open = true;
                continue;
            }
            const char *from = s;
            while (s < end && *s != '.')
                s++;
            if (s == from || ix->n == DGXT_PATH_MAX || (s == end && i != first + count - 1)) return false;
            ix->v[ix->n].part  = STEP;
            ix->v[ix->n].start = (uint32_t)(from - c->p.src);
            ix->v[ix->n++].len = (uint32_t)(s - from);
            open               = false;
        }
    }
    ix->shape |= (uint8_t)ix->n;
    return !open;
}

/* an index of an instruction: a small constant after a sign is no value but a part of the instruction */
static bool elem_index(const dgxt_comp_t *c, uint32_t first, uint32_t count, uint32_t skip, uint32_t cut, index_t *ix)
{
    if (!split_index(c, first, count, skip, cut, ix)) return split_path(c, first, count, skip, cut, ix) && ix->n > 1;
    uint32_t to = 0, from = 0;
    for (uint32_t k = 0; k < ((ix->shape & DGXT_ELEM_TWO) ? 2u : 1u); k++) {
        const uint32_t sign = ix->shape >> 2 * k & DGXT_ELEM_SIGN;
        ix->v[to++]         = ix->v[from++];
        if (!sign) continue;
        ix->v[to] = ix->v[from++];
        if (ix->v[to].part == NONE && ix->v[to].k > 0 && ix->v[to].k <= 127) {
            ix->add[k] = (int8_t)(sign == DGXT_ELEM_PLUS ? ix->v[to].k : -ix->v[to].k);
            ix->shape  = (uint8_t)((ix->shape & ~(DGXT_ELEM_SIGN << 2 * k)) | DGXT_ELEM_ADD << k);
        } else to++;
    }
    ix->n = to;
    return true;
}

static bool push_index(dgxt_comp_t *c, const index_t *ix, uint32_t depth)
{
    for (uint32_t i = 0; i < ix->n; i++) {
        dgxt_num_t k = {DGXT_NUM_INT, {.i = ix->v[i].k}};
        if (ix->v[i].part == STEP) {
            const char *s = c->p.src + ix->v[i].start;
            if (!(dgxt_comp_exact_int(s, ix->v[i].len, &k.i) ? push_number(c, &k) : dgxt_comp_push_text(c, s, ix->v[i].len))) return false;
            continue;
        }
        if (!(ix->v[i].part == NONE ? push_number(c, &k) : push_parts(c, ix->v[i].part, ix->v[i].count, depth, 0, 0))) return false;
    }
    return true;
}

/* an integer written, v(3), is the name of a field in the forms .le and .ge, whose instructions find an element by it as well */
static bool index_of_field(const index_t *ix)
{
    return ix->n == 1 && ix->v[0].part == NONE && !ix->shape;
}

/* v, of a form with a field, as the variable of an ELEM of the index */
static bool elem_var(dgxt_comp_t *c, const char *name, size_t len, const index_t *ix, dgxt_cvar_t *v)
{
    v->base  = v->form == DGXT_FORM_LE ? DGXT_ELEM_LOCAL : v->form == DGXT_FORM_GE ? DGXT_ELEM_GLOBAL : DGXT_ELEM_NAMED;
    v->form  = DGXT_CFORM_ELEM;
    v->shape = ix->shape;
    v->index = NONE;
    v->path  = ix->path;
    memcpy(v->add, ix->add, sizeof v->add);
    return v->base != DGXT_ELEM_NAMED || text_const(c, name, len, &v->operand);
}

bool dgxt_comp_elem(dgxt_comp_t *c, const dgxt_cvar_t *v, uint8_t what)
{
    uint8_t bytes[] = {DGXT_I_ELEM,
                       (uint8_t)(what << DGXT_ELEM_SHIFT | v->base),
                       v->shape,
                       (uint8_t)v->operand,
                       (uint8_t)(v->operand >> 8),
                       (uint8_t)v->add[0],
                       (uint8_t)v->add[1]};
    if (v->path) bytes[0] = DGXT_I_PATH;
    return put(c, bytes, sizeof bytes - v->path, NONE);
}

bool dgxt_comp_var_elem(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v)
{
    const dgxt_word_t *wd = word_at(c, cmd->word + i);
    if (wd->nparts && !wd->expand && !dgxt_comp_named_frame(c)) {
        const dgxt_part_t head = *part_at(c, wd->part), tail = *part_at(c, wd->part + wd->nparts - 1);
        const char       *name = c->p.src + head.start;
        const char       *open = head.kind == DGXT_PART_TEXT ? memchr(name, '(', head.len) : NULL;
        size_t            len  = open ? (size_t)(open - name) : 0;
        index_t           ix;
        if (open && tail.kind == DGXT_PART_TEXT && tail.len && c->p.src[tail.start + tail.len - 1] == ')' &&
            elem_index(c, wd->part, wd->nparts, (uint32_t)len + 1, 1, &ix) && !index_of_field(&ix)) {
            if (!var_base(c, name, len, wd->start, true, v)) return false;
            if (wd->nparts == 1 && !check_cfield(c, name, len, open + 1, head.len - len - 2, cvar_global(c, v), wd->start)) return false;
            return push_index(c, &ix, cmd->depth) && elem_var(c, name, len, &ix, v);
        }
    }
    return dgxt_comp_var(c, cmd, i, v);
}

/* the variable word i names; with push, its name or field is pushed as the form needs; check as var_name() takes it */
static bool var_word(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v, bool push, bool check)
{
    uint32_t    w = cmd->word + i;
    const char *text;
    size_t      len;
    if (dgxt_comp_const(c, cmd, i, &text, &len))
        return var_name(c, text, len, dgxt_comp_pos(c, cmd, i), v, check) && (!push || dgxt_comp_var_push(c, v));
    if (c->failed) return false;
    v->index = NONE;

    /* a(...) with substitutions in the field only: the name is known, the field is pushed */
    const dgxt_word_t *wd = word_at(c, w);
    if (wd->nparts >= 2 && !dgxt_comp_named_frame(c)) {
        const dgxt_part_t *head = part_at(c, wd->part), *tail = part_at(c, wd->part + wd->nparts - 1);
        const char        *h    = c->p.src + head->start;
        const char        *open = head->kind == DGXT_PART_TEXT ? memchr(h, '(', head->len) : NULL;
        if (open && tail->kind == DGXT_PART_TEXT && tail->len && c->p.src[tail->start + tail->len - 1] == ')') {
            size_t base = (size_t)(open - h);
            return var_base(c, h, base, wd->start, true, v) && (!push || push_parts(c, wd->part, wd->nparts, cmd->depth, (uint32_t)base + 1, 1));
        }
    }
    v->form = DGXT_FORM_S;
    dgxt_comp_finds_vars(c);
    return !push || push_word(c, w, cmd->depth, false);
}

bool dgxt_comp_var(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v)
{
    return var_word(c, cmd, i, v, true, true);
}

bool dgxt_comp_var_form(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v)
{
    return var_word(c, cmd, i, v, false, true);
}

bool dgxt_comp_var_exists(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_cvar_t *v)
{
    return var_word(c, cmd, i, v, true, false);
}

/* pushes the value of a variable by op, LOAD or LOAD_LIST: $name, or $name(index) with index_count parts from index_part */
static bool load_var(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, uint32_t index_part, uint32_t index_count, uint32_t depth,
                     dgxt_var_op_t op)
{
    dgxt_cvar_t v;
    if (index_part == NONE) {
        if (!dgxt_comp_var_name(c, name, len, pos, &v) || !dgxt_comp_var_push(c, &v)) return false;
    } else {
        v.index                = NONE;
        const dgxt_part_t *fpt = index_count == 1 ? part_at(c, index_part) : NULL;
        if (!var_base(c, name, len, pos, true, &v)) return false;
        /* found by its name when it runs: the name, the field and the parenthesis joined */
        if (v.form == DGXT_FORM_S) {
            c->scratch.len = 0;
            if (!vec_room(c, &c->scratch, 1, len + 2)) return false;
            char *text = c->scratch.data;
            memcpy(text, name, len);
            text[len] = '(';
            return dgxt_comp_push_string(c, text, len + 1) && push_parts(c, index_part, index_count, depth + 1, 0, 0) &&
                   dgxt_comp_push_string(c, ")", 1) && dgxt_comp_emit8(c, DGXT_I_CONCAT, 3) && dgxt_comp_var_op(c, &v, op, 0);
        }
        /* a field written as it is, of a structure of the program */
        if (fpt && fpt->kind == DGXT_PART_TEXT && !check_cfield(c, name, len, c->p.src + fpt->start, fpt->len, cvar_global(c, &v), pos)) return false;
        index_t ix;
        /* one value stays a field where a list is read: that of a structure is made a list in its place */
        if (elem_index(c, index_part, index_count, 0, 0, &ix) && !index_of_field(&ix) && (ix.n > 1 || ix.shape || op != DGXT_VAR_LOAD_LIST))
            return push_index(c, &ix, depth + 1) && elem_var(c, name, len, &ix, &v) &&
                   dgxt_comp_elem(c, &v, ix.path && op == DGXT_VAR_LOAD_LIST ? DGXT_PATH_LIST >> DGXT_ELEM_SHIFT | DGXT_ELEM_LOAD : DGXT_ELEM_LOAD);
        if (!push_parts(c, index_part, index_count, depth + 1, 0, 0)) return false;
    }
    return dgxt_comp_var_op(c, &v, op, 0);
}

/* ---- Expressions -------------------------------------------------------- */

/*
 * Each node of an expression has four marks: two labels of its own, made
 * when needed (0: the jump of its first operand, 1: its end), and the
 * context it is compiled in. In a value context it pushes its value; in a
 * jump context it pushes nothing and goes on at a label when its value is
 * true, or false, as its sense says: && || ! and the comparisons then jump
 * by themselves, with no 0 or 1 made. A node whose value an instruction of
 * the operator above it takes as an operand, a constant or a plain local,
 * is folded: it emits nothing.
 */
#define MARK_JUMP  2 /* the label of a jump context, or NONE for a value context */
#define MARK_FLAGS 3

#define MARK_SENSE  1u /* a jump context goes on at its label when the value is true */
#define MARK_FOLDED 2u

static uint32_t *mark(dgxt_comp_t *c, uint32_t node, uint32_t which)
{
    return &AT(c->marks, uint32_t, node * 4 + which);
}

/* a label of a node: 0 the jump of its first operand, 1 its end */
static bool node_label(dgxt_comp_t *c, uint32_t node, uint32_t which, uint32_t *label)
{
    if (*mark(c, node, which) == NONE) {
        uint32_t l;
        if (!dgxt_comp_label(c, &l)) return false;
        *mark(c, node, which) = l;
    }
    *label = *mark(c, node, which);
    return true;
}

static const dgxt_expr_t *node_at(const dgxt_comp_t *c, uint32_t i)
{
    return &AT(c->nodes, dgxt_expr_t, i);
}

static void set_jump(dgxt_comp_t *c, uint32_t node, uint32_t label, bool sense)
{
    *mark(c, node, MARK_JUMP)  = label;
    *mark(c, node, MARK_FLAGS) = (*mark(c, node, MARK_FLAGS) & ~MARK_SENSE) | (sense ? MARK_SENSE : 0);
}

static void fold(dgxt_comp_t *c, uint32_t node)
{
    *mark(c, node, MARK_FLAGS) |= MARK_FOLDED;
}

static bool folded(dgxt_comp_t *c, uint32_t node)
{
    return *mark(c, node, MARK_FLAGS) & MARK_FOLDED;
}

/* a word that is $name of a constant alone, which an expression reads as the literal of its value: its text */
static const str_t *const_word(const dgxt_comp_t *c, const dgxt_expr_t *e)
{
    if (e->kind != DGXT_EXPR_WORD || !c->cconsts.len) return NULL;
    const dgxt_word_t *w = word_at(c, e->word);
    if (w->expand || w->nparts != 1 || part_at(c, w->part)->kind != DGXT_PART_VAR) return NULL;
    const cconst_t *k = const_named(c, c->p.src + part_at(c, w->part)->start, part_at(c, w->part)->len);
    return k && !k->ambiguous ? &AT(c->strs, str_t, k->text) : NULL;
}

/* an integer literal written as the text of its value, or a constant whose text is one */
static bool exact_literal(const dgxt_comp_t *c, const dgxt_expr_t *e, int32_t *v)
{
    int32_t      i;
    const str_t *t = const_word(c, e);
    if (t) {
        if (!dgxt_comp_exact_int(t->bytes, t->len, &i)) return false;
        *v = i;
        return true;
    }
    if (e->kind != DGXT_EXPR_INT || e->op || !dgxt_comp_exact_int(c->p.src + e->start, e->len, &i)) return false;
    *v = i;
    return true;
}

/* an integer known when compiling: such a literal, or one negated */
static bool const_int(const dgxt_comp_t *c, uint32_t node, int32_t *v)
{
    const dgxt_expr_t *e = node_at(c, node);
    int32_t            i;
    if (e->kind == DGXT_EXPR_UNARY && e->op == DGXT_OP_NEG) {
        if (!exact_literal(c, node_at(c, e->a), &i) || i == INT32_MIN) return false;
        *v = -i;
        return true;
    }
    return exact_literal(c, e, v);
}

/* a float known when compiling: a literal PUSH_FLOAT would push, or one negated */
static bool const_float(const dgxt_comp_t *c, uint32_t node, float *v)
{
    const dgxt_expr_t *e   = node_at(c, node);
    bool               neg = e->kind == DGXT_EXPR_UNARY && e->op == DGXT_OP_NEG;
    dgxt_num_t         num;
    if (neg) e = node_at(c, e->a);
    const str_t *t = const_word(c, e);
    if (t) {
        if (!exact_number(t->bytes, t->len, &num) || num.kind != DGXT_NUM_FLOAT) return false;
    } else if (e->kind != DGXT_EXPR_FLOAT || !exact_number(c->p.src + e->start, e->len, &num) || num.kind != DGXT_NUM_FLOAT)
        return false;
    *v = neg ? -num.f : num.f;
    return true;
}

/* the form .KF of an operator, which takes a float for b, or -1 when it has none */
static int float_k_op(uint8_t op)
{
    switch (op) {
    case DGXT_OP_MUL:
        return DGXT_I_MUL_KF;
    case DGXT_OP_DIV:
        return DGXT_I_DIV_KF;
    case DGXT_OP_ADD:
        return DGXT_I_ADD_KF;
    case DGXT_OP_SUB:
        return DGXT_I_SUB_KF;
    default:
        return -1;
    }
}

/* the form .L of an operator, which reads b from a local, or -1 when it has none: the operators that have a form .KF */
static int local_op(uint8_t op)
{
    _Static_assert(DGXT_I_SUB_L - DGXT_I_MUL_L == DGXT_I_SUB_KF - DGXT_I_MUL_KF, "the operators .L have the order of the operators .KF");
    int kf = float_k_op(op);
    return kf < 0 ? -1 : kf - DGXT_I_MUL_KF + DGXT_I_MUL_L;
}

/* $name alone, name a local of the procedure being compiled: no ::, no field */
static bool plain_local(const dgxt_comp_t *c, uint32_t node, const dgxt_part_t **part)
{
    const dgxt_expr_t *e = node_at(c, node);
    if (e->kind != DGXT_EXPR_WORD || frame_builder(c)->kind != DGXT_BLOCK_PROC) return false;
    const dgxt_word_t *w = word_at(c, e->word);
    if (w->expand || w->nparts != 1) return false;
    const dgxt_part_t *p    = part_at(c, w->part);
    const char        *name = c->p.src + p->start;
    uint32_t           number;
    if (p->kind != DGXT_PART_VAR || !p->len || has_namespace(name, p->len) || field_at(name, p->len) ||
        var_form(c, name, p->len, false, &number))
        return false;
    *part = p;
    return true;
}

/* the slot of a folded plain local, made when new, as loading it would */
static bool folded_slot(dgxt_comp_t *c, uint32_t node, uint8_t *slot)
{
    const dgxt_part_t *p;
    if (!plain_local(c, node, &p)) return internal(c, "no local");
    return dgxt_comp_local(c, c->p.src + p->start, p->len, p->start, slot);
}

static bool is_comparison(uint8_t op)
{
    return op >= DGXT_OP_LT && op <= DGXT_OP_NE;
}

/* < > <= >=, which compare numbers only */
static bool is_order(uint8_t op)
{
    return op >= DGXT_OP_LT && op <= DGXT_OP_GE;
}

static bool is_not(const dgxt_expr_t *e)
{
    return e->kind == DGXT_EXPR_UNARY && e->op == DGXT_OP_NOT;
}

/* the outcomes of a comparison (DGXT_CMP_*) for which it holds: NE holds for numbers unordered, as != does */
static uint8_t holds_for(uint8_t op)
{
    static const uint8_t holds[] = {
        [DGXT_OP_LT - DGXT_OP_LT] = DGXT_CMP_BELOW,
        [DGXT_OP_GT - DGXT_OP_LT] = DGXT_CMP_ABOVE,
        [DGXT_OP_LE - DGXT_OP_LT] = DGXT_CMP_BELOW | DGXT_CMP_EQUAL,
        [DGXT_OP_GE - DGXT_OP_LT] = DGXT_CMP_ABOVE | DGXT_CMP_EQUAL,
        [DGXT_OP_EQ - DGXT_OP_LT] = DGXT_CMP_EQUAL,
        [DGXT_OP_NE - DGXT_OP_LT] = DGXT_CMP_BELOW | DGXT_CMP_ABOVE | DGXT_CMP_UNORDERED,
    };
    return holds[op - DGXT_OP_LT];
}

/* the outcomes as they are with a and b changed over */
static uint8_t swap_cmp(uint8_t m)
{
    return (uint8_t)((m & (DGXT_CMP_EQUAL | DGXT_CMP_UNORDERED)) | (m & DGXT_CMP_BELOW ? DGXT_CMP_ABOVE : 0) |
                     (m & DGXT_CMP_ABOVE ? DGXT_CMP_BELOW : 0));
}

/*
 * The operator that gives a op b with its operands changed over, or -1:
 * those that give the same value and the same errors. < and > are not
 * among them: their errors name the operator.
 */
static int swapped_op(uint8_t op)
{
    switch (op) {
    case DGXT_OP_MUL:
    case DGXT_OP_ADD:
    case DGXT_OP_EQ:
    case DGXT_OP_NE:
    case DGXT_OP_BITAND:
    case DGXT_OP_BITXOR:
    case DGXT_OP_BITOR:
        return op;
    default:
        return -1;
    }
}

/*
 * Gives the operands of node i their contexts, and folds the operands its
 * instruction takes: walked from the root down, a node has its context
 * before its operands get theirs.
 */
static bool plan_node(dgxt_comp_t *c, uint32_t i)
{
    dgxt_expr_t        e     = *node_at(c, i);
    uint32_t           jump  = *mark(c, i, MARK_JUMP), l;
    bool               sense = *mark(c, i, MARK_FLAGS) & MARK_SENSE;
    int32_t            v;
    const dgxt_part_t *p;
    if (folded(c, i) || (e.kind == DGXT_EXPR_UNARY && const_int(c, i, &v))) {
        /* a folded node, or a constant pushed as its value: the literal under it emits nothing */
        if (e.kind == DGXT_EXPR_UNARY) fold(c, e.a);
        return true;
    }
    switch (e.kind) {
    case DGXT_EXPR_UNARY:
        /*
         * !a jumps as a does, the other way: a value that is no truth is
         * then the error of the jump, as Tcl gives it where a jump follows
         * !, which Tcl does once: in !!a the inner ! stays, and so does !
         * of a literal, which Tcl works out itself.
         */
        if (is_not(&e) && jump != NONE && (e.parent == DGXT_PARSE_NONE || !is_not(node_at(c, e.parent))) && node_at(c, e.a)->kind != DGXT_EXPR_INT &&
            node_at(c, e.a)->kind != DGXT_EXPR_FLOAT)
            set_jump(c, e.a, jump, !sense);
        return true;
    case DGXT_EXPR_COND:
        /* the operands after ? are values, which a jump after ?: then reads, as in Tcl */
        if (!node_label(c, i, 0, &l)) return false;
        set_jump(c, e.a, l, false);
        return true;
    case DGXT_EXPR_BINARY:
        break;
    default:
        return true;
    }
    if (e.op == DGXT_OP_AND || e.op == DGXT_OP_OR) {
        bool and = e.op == DGXT_OP_AND;
        /* a value: both go to the end that gives the other value; a jump: a decides alone when it goes the way of the whole */
        if (jump == NONE) {
            if (!node_label(c, i, 0, &l)) return false;
            set_jump(c, e.a, l, !and);
            set_jump(c, e.b, l, !and);
        } else if (sense != and) {
            set_jump(c, e.a, jump, sense);
            set_jump(c, e.b, jump, sense);
        } else {
            if (!node_label(c, i, 1, &l)) return false;
            set_jump(c, e.a, l, !sense);
            set_jump(c, e.b, jump, sense);
        }
        return true;
    }
    int32_t va, vb;
    bool    ka = const_int(c, e.a, &va), kb = const_int(c, e.b, &vb);
    if (jump != NONE && is_comparison(e.op)) {
        /* compared and jumped in one instruction, which reads a constant and plain locals itself */
        bool la = plain_local(c, e.a, &p), lb = plain_local(c, e.b, &p);
        if ((la && (lb || kb)) || (ka && lb)) {
            fold(c, e.a);
            fold(c, e.b);
        } else if (kb) fold(c, e.b);
        else if (ka) fold(c, e.a);
        return true;
    }
    float f;
    if (kb) fold(c, e.b);
    else if (ka && swapped_op(e.op) >= 0) fold(c, e.a);
    else if (float_k_op(e.op) >= 0 && const_float(c, e.b, &f)) fold(c, e.b);
    else if (float_k_op(e.op) >= 0 && swapped_op(e.op) >= 0 && const_float(c, e.a, &f)) fold(c, e.a);
    else if (local_op(e.op) >= 0 && plain_local(c, e.b, &p)) fold(c, e.b);
    return true;
}

/* the jump of a comparison and its operands, the folded ones read by the instruction */
static bool emit_compare(dgxt_comp_t *c, const dgxt_expr_t *e, uint32_t jump, bool sense)
{
    uint8_t  m = holds_for(e->op), bytes[9], slot, other;
    uint32_t n = 0;
    int32_t  v;
    if (!sense) m = (uint8_t)(~m & DGXT_CMP_ALL);
    bool fa = folded(c, e->a), fb = folded(c, e->b);
    if (fa && fb) {
        /* a local and a local, or a local and a constant, in either order */
        bool ka = const_int(c, e->a, &v);
        if (!ka && !const_int(c, e->b, &v)) {
            if (!folded_slot(c, e->a, &slot) || !folded_slot(c, e->b, &other)) return false;
            bytes[n++] = DGXT_I_JUMP_CMP_LL;
            bytes[n++] = slot;
            bytes[n++] = other;
        } else {
            if (!folded_slot(c, ka ? e->b : e->a, &slot)) return false;
            if (ka) m = swap_cmp(m);
            bytes[n++] = DGXT_I_JUMP_CMP_LK;
            bytes[n++] = slot;
            put32(bytes + n, (uint32_t)v);
            n += 4;
        }
    } else if (fa || fb) {
        const_int(c, fa ? e->a : e->b, &v);
        if (fa) m = swap_cmp(m);
        bytes[n++] = DGXT_I_JUMP_CMP_K;
        put32(bytes + n, (uint32_t)v);
        n += 4;
    } else bytes[n++] = DGXT_I_JUMP_CMP;
    /* the operator as written, for its errors, whichever way the operands went */
    if (is_order(e->op)) m |= (uint8_t)((e->op - DGXT_OP_LT + 1) << DGXT_CMP_OP_SHIFT);
    bytes[n++] = m;
    bytes[n++] = 0;
    bytes[n++] = 0;
    return put(c, bytes, n, jump);
}

/* a binary operator, with a folded operand when it has one: an integer, a float, or a local for b */
static bool emit_binary(dgxt_comp_t *c, const dgxt_expr_t *e)
{
    int32_t  v;
    float    f;
    uint32_t bits;
    int      op = e->op;
    if (folded(c, e->a)) op = swapped_op(e->op);
    else if (!folded(c, e->b)) return dgxt_comp_emit(c, (uint8_t)(DGXT_I_OP + e->op));
    uint32_t           k = folded(c, e->a) ? e->a : e->b;
    const dgxt_part_t *p;
    if (plain_local(c, k, &p)) {
        uint8_t slot;
        return folded_slot(c, k, &slot) && dgxt_comp_emit8(c, (uint8_t)local_op(e->op), slot);
    }
    if (!const_int(c, k, &v)) {
        const_float(c, k, &f);
        memcpy(&bits, &f, sizeof bits);
        return dgxt_comp_emit32(c, (uint8_t)float_k_op((uint8_t)op), (int32_t)bits);
    }
    return dgxt_comp_emit32(c, (uint8_t)(DGXT_I_OPK + op - DGXT_OP_POW), v);
}

/*
 * A node whose truth is known when compiling, in a jump context: a jump
 * when it goes the way of the context, else nothing, the label still given
 * the depth a jump from here would give it.
 */
static bool const_truth(dgxt_comp_t *c, uint32_t i, uint32_t jump, bool sense, bool *done)
{
    int32_t v;
    *done = const_int(c, i, &v);
    if (!*done) return true;
    if ((v != 0) == sense) return dgxt_comp_jump(c, DGXT_I_JUMP, jump);
    label_t *l = &AT(c->b->labels, label_t, jump);
    if (l->depth == NONE) l->depth = c->b->depth;
    else if (l->depth != c->b->depth) return internal(c, "stack depths differ at a label");
    return true;
}

/*
 * An operand of < > <= >= that is a literal and no number, a word with no
 * substitution or NaN: the error it would give when it runs, given now.
 */
static bool order_operand(dgxt_comp_t *c, uint32_t i)
{
    const dgxt_expr_t *e = node_at(c, i);
    if (e->parent == DGXT_PARSE_NONE) return true;
    const dgxt_expr_t *par = node_at(c, e->parent);
    if (par->kind != DGXT_EXPR_BINARY || !is_order(par->op)) return true;
    dgxt_num_t  num = {.kind = DGXT_NUM_FLOAT, .f = e->f};
    const char *text, *what;
    size_t      len = 0;
    if (e->kind == DGXT_EXPR_WORD) {
        if (const_len(c, e->word) == DGXT_PARSE_SUBST) return true;
        if (!const_text(c, e->word, &text, &len)) return false;
        dgxt_num_parse(text, len, &num);
    }
    switch (num.kind) {
    case DGXT_NUM_INT:
        return true;
    case DGXT_NUM_FLOAT:
        if (num.f == num.f) return true;
        what = "non-numeric floating-point value";
        break;
    case DGXT_NUM_OVERFLOW:
        return dgxt_comp_fail(c, e->start, "integer overflow", NULL);
    default:
        what = !len ? "empty string" : dgxt_num_bad_octal(text, len) ? "invalid octal number" : "non-numeric string";
        break;
    }
    static const char *const texts[] = {"<", ">", "<=", ">="};
    return dgxt_comp_fail(c, e->start, "can't use ", what, " as operand of \"", texts[par->op - DGXT_OP_LT], "\"", NULL);
}

/* a literal: a number when its text is the text of that number, else the text written, which expr reads as a number in the end */
static bool push_literal(dgxt_comp_t *c, const dgxt_expr_t *e, bool *raw)
{
    dgxt_num_t num;
    *raw = !exact_number(c->p.src + e->start, e->len, &num);
    return *raw ? dgxt_comp_push_text(c, c->p.src + e->start, e->len) : push_number(c, &num);
}

/* the end of a && b or a || b as a value, both having jumped to label 0 when they decide: 1 or 0 */
static bool logic_end(dgxt_comp_t *c, uint32_t i, bool and)
{
    uint32_t skip, end;
    return node_label(c, i, 0, &skip) && node_label(c, i, 1, &end) && dgxt_comp_emit8(c, DGXT_I_PUSH_INT, and ? 1 : 0) &&
           dgxt_comp_jump(c, DGXT_I_JUMP, end) && dgxt_comp_bind(c, skip) && dgxt_comp_emit8(c, DGXT_I_PUSH_INT, and ? 0 : 1) &&
           dgxt_comp_bind(c, end);
}

/*
 * $name(index) ?? value, the element at part part: what DGXT_ELEM_LOAD
 * pushes the values of its index; LOAD_ZERO and LOAD_ELSE read it then, the
 * latter when the value past the edge is on the stack too.
 */
static bool elem_else(dgxt_comp_t *c, uint32_t part, uint32_t depth, uint8_t what)
{
    const dgxt_part_t t    = *part_at(c, part);
    const char       *name = c->p.src + t.start;
    index_t           ix;
    dgxt_cvar_t       v;
    if (!elem_index(c, part + 1, t.count, 0, 0, &ix) && !split_path(c, part + 1, t.count, 0, 0, &ix))
        return dgxt_comp_fail(
            c, t.start, "bad index of an element before \"??\": must be integer?[+-]integer?, two of them with a comma between, or a path", NULL);
    if (what == DGXT_ELEM_LOAD) return push_index(c, &ix, depth);
    return var_base(c, name, t.len, t.start, true, &v) && elem_var(c, name, t.len, &ix, &v) && dgxt_comp_elem(c, &v, what);
}

/* whether node i, the value after ??, is a plain 0, which needs no place on the stack */
static bool else_zero(const dgxt_comp_t *c, uint32_t i)
{
    const dgxt_expr_t *e = node_at(c, i);
    return e->kind == DGXT_EXPR_INT && e->len == 1 && c->p.src[e->start] == '0';
}

/* whether the word of a node is an element by an index in parts alone; *part is it */
static bool element_word(const dgxt_comp_t *c, const dgxt_expr_t *e, uint32_t *part)
{
    const dgxt_word_t *w = word_at(c, e->word);
    index_t            ix;
    *part = w->part;
    return w->kind == DGXT_WORD_BARE && w->nparts && part_at(c, w->part)->kind == DGXT_PART_ELEM && part_at(c, w->part)->count + 1 == w->nparts &&
           split_index(c, w->part + 1, w->nparts - 1, 0, 0, &ix);
}

/*
 * Compiles the expression of the nodes nn to root, its root the last one,
 * walking them in order with no recursion over the tree: the operands come
 * before their operator. With jump NONE it pushes its value, and *raw tells
 * whether that may be an operand as written, which expr reads as a number;
 * otherwise it pushes nothing and goes on at label jump when the value is
 * true, or false, as sense says. With zero an element past the edge of a
 * vector is 0, as in vector for.
 */
static bool compile_nodes(dgxt_comp_t *c, uint32_t nn, uint32_t root, uint32_t depth, uint32_t jump, bool sense, bool zero, bool *raw)
{
    for (uint32_t i = nn; i <= root; i++)
        *mark(c, i, 0) = *mark(c, i, 1) = *mark(c, i, MARK_JUMP) = NONE, *mark(c, i, MARK_FLAGS) = 0;
    if (jump != NONE) set_jump(c, root, jump, sense);
    for (uint32_t i = root + 1; i-- > nn;)
        if (!plan_node(c, i)) return false;
    bool literal_raw = false;
    for (uint32_t i = nn; i <= root; i++) {
        dgxt_expr_t e  = *node_at(c, i);
        uint32_t    j  = *mark(c, i, MARK_JUMP), l;
        bool        s  = *mark(c, i, MARK_FLAGS) & MARK_SENSE;
        bool        ok = true, done = false;
        int32_t     v;
        if (folded(c, i)) continue;
        switch (e.kind) {
        case DGXT_EXPR_INT:
        case DGXT_EXPR_FLOAT:
            if (e.kind == DGXT_EXPR_FLOAT && !(ok = order_operand(c, i))) break;
            if (e.parent != DGXT_PARSE_NONE && node_at(c, e.parent)->kind == DGXT_EXPR_ELSE && node_at(c, e.parent)->b == i && else_zero(c, i)) break;
            if (j != NONE && !(ok = const_truth(c, i, j, s, &done))) break;
            /* one past 32 bits is the argument of int64_t(), which reads its text; of <<< and >>> it is their 32 bits */
            if (!done && e.kind == DGXT_EXPR_INT && e.op && e.parent != DGXT_PARSE_NONE && node_at(c, e.parent)->kind == DGXT_EXPR_CALL)
                ok = dgxt_comp_push_string(c, c->p.src + e.start, e.len);
            else if (!done) ok = push_literal(c, &e, &literal_raw);
            break;
        case DGXT_EXPR_WORD: {
            const dgxt_expr_t *par  = e.parent == DGXT_PARSE_NONE ? NULL : node_at(c, e.parent);
            uint32_t           part;
            if (par && par->kind == DGXT_EXPR_ELSE && par->a == i) {
                ok = elem_else(c, word_at(c, e.word)->part, depth + 1, DGXT_ELEM_LOAD);
                break;
            }
            if (zero && element_word(c, &e, &part)) {
                ok = elem_else(c, part, depth + 1, DGXT_ELEM_LOAD) && elem_else(c, part, depth + 1, DGXT_ELEM_LOAD_ZERO);
                break;
            }
            bool               list = par && par->kind == DGXT_EXPR_BINARY && (par->op == DGXT_OP_IN || par->op == DGXT_OP_NI) && par->b == i;
            /* a constant integer in a jump context goes its way when compiling */
            ok = order_operand(c, i) && (j == NONE || const_truth(c, i, j, s, &done)) && (done || push_word(c, e.word, depth + 1, list));
            break;
        }
        case DGXT_EXPR_UNARY:
            if (e.op == DGXT_OP_NOT && *mark(c, e.a, MARK_JUMP) != NONE) done = true;
            else if (const_int(c, i, &v)) {
                /* - of a literal: the integer it makes, pushed as one */
                dgxt_num_t num = {DGXT_NUM_INT, {.i = v}};
                if (j != NONE) ok = const_truth(c, i, j, s, &done);
                else ok = push_number(c, &num);
            } else ok = dgxt_comp_emit(c, (uint8_t)(DGXT_I_OP + e.op));
            break;
        case DGXT_EXPR_BINARY:
            if (e.op == DGXT_OP_AND || e.op == DGXT_OP_OR) {
                if (j == NONE) ok = logic_end(c, i, e.op == DGXT_OP_AND);
                else if (*mark(c, i, 1) != NONE) ok = dgxt_comp_bind(c, *mark(c, i, 1));
                done = true;
            } else if (j != NONE && is_comparison(e.op)) {
                ok   = emit_compare(c, &e, j, s);
                done = true;
            } else ok = emit_binary(c, &e);
            break;
        case DGXT_EXPR_COND:
            ok = node_label(c, i, 1, &l) && dgxt_comp_bind(c, l);
            break;
        case DGXT_EXPR_ELSE:
            ok = elem_else(c, word_at(c, node_at(c, e.a)->word)->part, depth + 1, else_zero(c, e.b) ? DGXT_ELEM_LOAD_ZERO : DGXT_ELEM_LOAD_ELSE);
            break;
        case DGXT_EXPR_CALL:
            if (e.nargs > 255) {
                ok = fail_quoting(c, e.start, "too many arguments for math function \"", dgxt_fns[e.op].name, strlen(dgxt_fns[e.op].name), "\"");
                break;
            }
            /* int64_t() is the command, so that a build whose scripts have neither leaves the integers of 64 bits out */
            ok = e.op == DGXT_FN_INT64 ? dgxt_comp_emit8_8(c, DGXT_I_INVOKE_CORE, DGXT_CORE_INT64, 1)
                                       : dgxt_comp_emit8_8(c, DGXT_I_CALL_FN, e.op, (uint8_t)e.nargs);
            break;
        default:
            ok = internal(c, "bad node");
            break;
        }
        if (ok && j != NONE && !done) ok = dgxt_comp_jump(c, s ? DGXT_I_JUMP_TRUE : DGXT_I_JUMP_FALSE, j);
        if (!ok) return false;
        /* after the second operand of ?: comes the jump past the third */
        const dgxt_expr_t *par = i == root ? NULL : node_at(c, e.parent);
        if (par && par->kind == DGXT_EXPR_COND && par->b == i) {
            uint32_t end, other;
            if (!node_label(c, e.parent, 1, &end) || !dgxt_comp_jump(c, DGXT_I_JUMP, end) || !node_label(c, e.parent, 0, &other) ||
                !dgxt_comp_bind(c, other))
                return false;
        }
    }
    uint8_t kind = node_at(c, root)->kind;
    *raw         = kind == DGXT_EXPR_WORD || kind == DGXT_EXPR_COND || kind == DGXT_EXPR_ELSE ||
           ((kind == DGXT_EXPR_INT || kind == DGXT_EXPR_FLOAT) && literal_raw);
    return true;
}

/* compile_nodes() of the expression in src[from, to) */
static bool compile_expr_range(dgxt_comp_t *c, uint32_t from, uint32_t to, uint32_t depth, uint32_t jump, bool sense, bool *raw)
{
    uint32_t nn = c->p.nnodes, nw = c->p.nwords, np = c->p.nparts, root;
    if (!parse_expr(c, from, to, depth, &root) || !compile_nodes(c, nn, root, depth, jump, sense, false, raw)) return false;
    c->p.nnodes = nn;
    c->p.nwords = nw;
    c->p.nparts = np;
    return true;
}

/* the name of a core command in a message; dict for is the one subcommand of dict with a script */
static const char *cmd_name(const dgxt_ccmd_t *cmd)
{
    return cmd->core == DGXT_CORE_DICT ? "dict for" : dgxt_core[cmd->core].name;
}

static bool not_braced(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what)
{
    return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, i), what, " of \"", cmd_name(cmd), "\" must be in braces or have no substitution", NULL);
}

/* what a text is compiled as: a script that pushes its result or leaves nothing, an expression that pushes its value or jumps by it */
typedef enum
{
    AS_SCRIPT,
    AS_VOID,
    AS_EXPR,
    AS_TRUE,  /* goes on at the label when the value is true */
    AS_FALSE, /* when it is false */
} as_t;

static bool compile_as(dgxt_comp_t *c, uint32_t from, uint32_t to, uint32_t depth, as_t as, uint32_t label, bool *raw)
{
    if (as == AS_SCRIPT || as == AS_VOID) return compile_script(c, from, to, depth, as == AS_VOID);
    return compile_expr_range(c, from, to, depth, as == AS_EXPR ? NONE : label, as == AS_TRUE, raw);
}

/*
 * Compiles a text that is not the source as written: the value of a word
 * with backslash sequences, or words of expr, of eval or of uplevel
 * joined, which stands at pos of the text being compiled. A parser over
 * the text shares the arrays of the parser of the file. An error of
 * compiling in it is told at the line of pos in the file; its code is said
 * to be at the lines counted in the text, from the line of pos
 * (code_line()).
 */
static bool compile_text(dgxt_comp_t *c, const char *text, size_t len, uint32_t pos, uint32_t depth, as_t as, uint32_t label, bool *raw)
{
    uint32_t s, line = line_of(c, pos), base = code_line(c, pos);
    if (!intern(c, text, len, &s)) return false;
    const char  *bytes = AT(c->strs, str_t, s).bytes;
    builder_t   *b     = c->b;
    dgxt_parse_t outer = c->p;
    uint32_t     fixed = c->line_fixed, cmd_pos = b->cmd_pos, text_pos = c->text_pos, text_no = c->text_no;
    dgxt_parse_init(&c->p, bytes, (uint32_t)len);
    c->p.depth_max  = outer.depth_max;
    c->p.words      = outer.words;
    c->p.parts      = outer.parts;
    c->p.nodes      = outer.nodes;
    c->p.words_cap  = outer.words_cap;
    c->p.parts_cap  = outer.parts_cap;
    c->p.nodes_cap  = outer.nodes_cap;
    c->p.nwords     = outer.nwords;
    c->p.nparts     = outer.nparts;
    c->p.nnodes     = outer.nnodes;
    c->line_fixed   = line;
    c->text_pos     = 0;
    c->text_no      = base;
    b->cmd_pos      = NONE;
    b->bodies++;
    bool ok = compile_as(c, 0, (uint32_t)len, depth, as, label, raw);
    b->bodies--;
    outer.words     = c->p.words;
    outer.parts     = c->p.parts;
    outer.nodes     = c->p.nodes;
    outer.words_cap = c->p.words_cap;
    outer.parts_cap = c->p.parts_cap;
    outer.nodes_cap = c->p.nodes_cap;
    c->p            = outer;
    c->line_fixed   = fixed;
    c->text_pos     = text_pos;
    c->text_no      = text_no;
    b->cmd_pos      = cmd_pos;
    return ok && (cmd_pos == NONE || mark_line(c, cmd_pos));
}

/* whether a word can be compiled as a script or an expression: in braces, or with no substitution */
static bool compilable(const dgxt_comp_t *c, uint32_t w)
{
    return !word_at(c, w)->expand && const_len(c, w) != DGXT_PARSE_SUBST;
}

bool dgxt_comp_compilable(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i)
{
    return compilable(c, cmd->word + i);
}

bool dgxt_comp_dynamic(const dgxt_comp_t *c)
{
    return c->opts.dynamic;
}

/* compiles a word that is compilable() as a script or an expression: from its source when that is its value, else from its value */
static bool compile_word_as(dgxt_comp_t *c, uint32_t w, uint32_t depth, as_t as, uint32_t label, bool *raw)
{
    uint32_t a, b;
    if (source_of(c, w, &a, &b)) {
        c->b->bodies++;
        bool ok = compile_as(c, a, b, depth, as, label, raw);
        c->b->bodies--;
        return ok;
    }
    const char *text;
    size_t      len;
    return const_text(c, w, &text, &len) && compile_text(c, text, len, word_at(c, w)->start, depth, as, label, raw);
}

/*
 * expr: one word in braces, or words without substitutions, which expr
 * would join with spaces: those are compiled from their value, which is
 * what Tcl evaluates. A substitution in a word not in braces would be
 * done twice, so it is an error.
 */
bool dgxt_comp_expr(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from, uint32_t to, const char *what)
{
    bool raw = false, ok;
    for (uint32_t i = from; i < to; i++)
        if (!compilable(c, cmd->word + i)) return not_braced(c, cmd, i, what);
    if (to - from == 1) ok = compile_word_as(c, cmd->word + from, cmd->depth + 1, AS_EXPR, NONE, &raw);
    else {
        size_t total = to - from - 1;
        for (uint32_t i = from; i < to; i++)
            total += const_len(c, cmd->word + i);
        c->scratch.len = 0;
        if (!vec_room(c, &c->scratch, 1, total + 1)) return false;
        char  *out = c->scratch.data;
        size_t at  = 0;
        for (uint32_t i = from; i < to; i++) {
            const dgxt_word_t *wd = word_at(c, cmd->word + i);
            if (i > from) out[at++] = ' ';
            at += word_text(c, wd, out + at, total - at);
        }
        ok = compile_text(c, out, total, dgxt_comp_pos(c, cmd, from), cmd->depth + 1, AS_EXPR, NONE, &raw);
    }
    return ok && (!raw || dgxt_comp_emit(c, DGXT_I_TRY_NUM));
}

bool dgxt_comp_cond(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, uint8_t jump, uint32_t label)
{
    bool raw;
    if (!compilable(c, cmd->word + i)) return not_braced(c, cmd, i, what);
    return compile_word_as(c, cmd->word + i, cmd->depth + 1, jump == DGXT_I_JUMP_TRUE ? AS_TRUE : AS_FALSE, label, &raw);
}

bool dgxt_comp_script(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, bool discard)
{
    bool raw;
    if (!compilable(c, cmd->word + i)) return not_braced(c, cmd, i, what);
    return compile_word_as(c, cmd->word + i, cmd->depth + 1, discard ? AS_VOID : AS_SCRIPT, NONE, &raw);
}

/* ---- vector for and vector reduce ---------------------------------------- */

/*
 * The expression of these becomes the code of DGXT_FOR_CODE (code.h),
 * a string constant. What reads none of its variables is worked out once,
 * before it, by ordinary instructions, and lies on the stack, as do the
 * vectors: they go to the command as a list, by the numbers in the code.
 */
typedef struct
{
    struct
    {
        uint32_t start, len; /* in the source */
    } names[3];              /* the indices, and the accumulator at ACC */
    uint32_t    axes;
    const char *what;     /* the command */
    uint32_t    from, to; /* the expression */
    uint32_t    read;     /* the name for_name() met last */
    uint32_t    given;    /* the values on the stack */
    vec_t       code;     /* bytes */
    vec_t       vectors;  /* for_vector_t */
} for_t;

typedef struct
{
    uint32_t start, len; /* the name */
    uint8_t  k;
} for_vector_t;

#define ACC       2u
#define MARK_LOOP 4u /* of MARK_FLAGS: the node reads one of the names */

static bool for_put(dgxt_comp_t *c, for_t *f, const uint8_t *bytes, uint32_t n)
{
    if (!vec_room(c, &f->code, 1, n)) return false;
    memcpy((uint8_t *)f->code.data + f->code.len, bytes, n);
    f->code.len += n;
    return true;
}
#define FOR_PUT(c, f, ...) for_put(c, f, (const uint8_t[]){__VA_ARGS__}, sizeof(uint8_t[]){__VA_ARGS__})

static bool for_number(dgxt_comp_t *c, for_t *f, uint8_t op, int32_t v)
{
    const uint32_t u = (uint32_t)v;
    if (op == DGXT_FOR_INT && v >= INT8_MIN && v <= INT8_MAX) return FOR_PUT(c, f, DGXT_FOR_INT8, (uint8_t)v);
    return FOR_PUT(c, f, op, (uint8_t)u, (uint8_t)(u >> 8), (uint8_t)(u >> 16), (uint8_t)(u >> 24));
}

/* a character of the name of a variable after $ */
static bool is_name_char(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_';
}

/* which of the names one in the source is, or -1 */
static int for_name(const dgxt_comp_t *c, for_t *f, uint32_t start, uint32_t len)
{
    for (uint32_t i = 0; i < 3; i++)
        if (f->names[i].len && len == f->names[i].len && !memcmp(c->p.src + start, c->p.src + f->names[i].start, len)) return (int)(f->read = i);
    return -1;
}

/* whether a script or an expression in src[from, to) reads one of the names, $x or ${x}: as a text, which is not parsed yet */
static bool for_text(const dgxt_comp_t *c, for_t *f, uint32_t from, uint32_t to)
{
    const char *s = c->p.src;
    while (from < to) {
        if (s[from] == '\\') from++;
        else if (s[from] == '$' && from + 1 < to) {
            uint32_t at = from + 1 + (s[from + 1] == '{'), end = at;
            while (end < to && (is_name_char(s[end])))
                end++;
            if (end > at && for_name(c, f, at, end - at) >= 0) return true;
        }
        from++;
    }
    return false;
}

static bool for_reads(const dgxt_comp_t *c, for_t *f, uint32_t part, uint32_t count)
{
    for (uint32_t i = part; i < part + count; i++) {
        const dgxt_part_t *t = part_at(c, i);
        if ((t->kind == DGXT_PART_VAR || t->kind == DGXT_PART_ELEM) && for_name(c, f, t->start, t->len) >= 0) return true;
        if ((t->kind == DGXT_PART_CMD || t->kind == DGXT_PART_EXPR) && for_text(c, f, t->start, t->start + t->len)) return true;
    }
    return false;
}

/* one more value on the stack for the code; *k is its number */
static bool for_given(dgxt_comp_t *c, for_t *f, uint32_t pos, uint8_t *k)
{
    if (f->given == 255) return dgxt_comp_fail(c, pos, "expression of \"", f->what, "\" reads more than 255 values", NULL);
    *k = (uint8_t)f->given++;
    return true;
}

/* the number on top of the stack, raw when its text is not read yet, for the code */
static bool for_scalar(dgxt_comp_t *c, for_t *f, uint32_t pos, bool raw)
{
    uint8_t k = 0;
    return (!raw || dgxt_comp_emit(c, DGXT_I_TRY_NUM)) && for_given(c, f, pos, &k) && FOR_PUT(c, f, DGXT_FOR_SCALAR, k);
}

#define FOR_NAME 64
/* the name met last as a text in to */
static const char *for_met(const dgxt_comp_t *c, const for_t *f, char *to)
{
    const uint32_t len = f->names[f->read].len < FOR_NAME ? f->names[f->read].len : FOR_NAME - 1;
    memcpy(to, c->p.src + f->names[f->read].start, len);
    to[len] = 0;
    return to;
}

static bool for_fail(dgxt_comp_t *c, const for_t *f, uint32_t pos, const char *why)
{
    char name[FOR_NAME];
    return dgxt_comp_fail(c, pos, "\"", for_met(c, f, name), "\" of \"", f->what, "\" ", why, NULL);
}

/* the vector of a name, pushed where it is met first, whose number is *k */
static bool for_vector(dgxt_comp_t *c, for_t *f, uint32_t start, uint32_t len, uint32_t depth, uint8_t *k)
{
    if (for_name(c, f, start, len) >= 0) return for_fail(c, f, start, "is a number, not a vector");
    for (uint32_t i = 0; i < f->vectors.len; i++) {
        const for_vector_t *v = &AT(f->vectors, for_vector_t, i);
        if (v->len == len && !memcmp(c->p.src + v->start, c->p.src + start, len)) {
            *k = v->k;
            return true;
        }
    }
    if (!load_var(c, c->p.src + start, len, start, NONE, 0, depth, DGXT_VAR_LOAD) || !for_given(c, f, start, k)) return false;
    const for_vector_t v = {start, len, *k};
    return PUSH(c, f->vectors, for_vector_t, v);
}

static bool for_range(dgxt_comp_t *c, for_t *f, uint32_t from, uint32_t to, uint32_t depth);
static bool for_element(dgxt_comp_t *c, for_t *f, uint32_t part, uint32_t depth, uint8_t *n);

/* the code of a value in parts from part on, of a word or of an index */
static bool for_parts(dgxt_comp_t *c, for_t *f, uint32_t part, uint32_t count, uint32_t depth)
{
    const dgxt_part_t t = *part_at(c, part);
    uint8_t           k, n;
    if (count == 1 && t.kind == DGXT_PART_EXPR) return for_range(c, f, t.start, t.start + t.len, depth + 1);
    if (!for_reads(c, f, part, count)) {
        index_t ix;
        if (t.kind == DGXT_PART_ELEM && t.count + 1 == count && split_index(c, part + 1, t.count, 0, 0, &ix))
            return elem_else(c, part, depth + 1, DGXT_ELEM_LOAD) && elem_else(c, part, depth + 1, DGXT_ELEM_LOAD_ZERO) &&
                   for_scalar(c, f, t.start, true);
        return push_parts(c, part, count, depth + 1, 0, 0) && for_scalar(c, f, t.start, true);
    }
    if (count == 1 && t.kind == DGXT_PART_VAR) {
        const uint8_t axis = (uint8_t)for_name(c, f, t.start, t.len);
        return axis == ACC ? FOR_PUT(c, f, DGXT_FOR_ACC) : FOR_PUT(c, f, DGXT_FOR_AXIS, axis);
    }
    if (t.kind == DGXT_PART_ELEM && t.count + 1 == count)
        return for_element(c, f, part, depth, &n) && for_vector(c, f, t.start, t.len, depth + 1, &k) && FOR_PUT(c, f, DGXT_FOR_ELEM, k, n);
    return for_fail(c, f, t.start, "is known only to its expression, not to a command or a string in it");
}

/* the code of the integers of the index of the element at part part; *n is their number */
static bool for_element(dgxt_comp_t *c, for_t *f, uint32_t part, uint32_t depth, uint8_t *n)
{
    const dgxt_part_t t = *part_at(c, part);
    index_t           ix;
    if (!split_index(c, part + 1, t.count, 0, 0, &ix)) {
        uint8_t k;
        if (for_name(c, f, t.start, t.len) >= 0) return for_vector(c, f, t.start, t.len, depth, &k);
        return fail_quoting(c, t.start, "bad index of \"", c->p.src + t.start, t.len,
                            "\": must be integer?[+-]integer?, or two of them with a comma between; $(...) takes any expression");
    }
    *n         = ix.shape & DGXT_ELEM_TWO ? 2 : 1;
    uint32_t v = 0, shape = ix.shape;
    for (uint32_t axis = 0; axis < *n; axis++, shape >>= 2) {
        const uint32_t values = shape & DGXT_ELEM_SIGN ? 2 : 1;
        for (uint32_t i = 0; i < values; i++, v++)
            if (!(ix.v[v].part == NONE ? for_number(c, f, DGXT_FOR_INT, ix.v[v].k) : for_parts(c, f, ix.v[v].part, ix.v[v].count, depth)))
                return false;
        if (values == 2 && !FOR_PUT(c, f, DGXT_FOR_BINARY, shape & DGXT_ELEM_MINUS ? DGXT_OP_SUB : DGXT_OP_ADD)) return false;
    }
    return true;
}

/* what an operation of a node on the names is not made for */
static bool for_refused(dgxt_comp_t *c, for_t *f, const dgxt_expr_t *e)
{
    if (e->kind == DGXT_EXPR_CALL && (e->op == DGXT_FN_RAND || e->op == DGXT_FN_SRAND))
        return dgxt_comp_fail(c, e->start, "rand() has no value of its own for each element: use vector fill -random", NULL);
    if (e->kind == DGXT_EXPR_CALL && e->op == DGXT_FN_MULDIV)
        return dgxt_comp_fail(c, e->start, "muldiv() does not work on the elements of a vector", NULL);
    if (e->kind == DGXT_EXPR_CALL && e->op == DGXT_FN_INT64)
        return dgxt_comp_fail(c, e->start, "int64_t() does not work on the elements of a vector", NULL);
    if (e->kind == DGXT_EXPR_CALL && e->nargs > 32) return dgxt_comp_fail(c, e->start, "expression of \"", f->what, "\" is too long", NULL);
    if (e->kind != DGXT_EXPR_BINARY || e->op < DGXT_OP_STR_EQ || e->op > DGXT_OP_NI) return true;
    char name[FOR_NAME], op[4] = {0};
    memcpy(op, c->p.src + e->start, e->len < sizeof op ? e->len : sizeof op - 1);
    for_text(c, f, f->from, f->to);
    return dgxt_comp_fail(c, e->start, "operator \"", op, "\" does not work with \"", for_met(c, f, name), "\" of \"", f->what,
                          "\": it takes strings", NULL);
}

/* the code of node i, whose operands have theirs, and of what of its parent comes between them */
static bool for_node(dgxt_comp_t *c, for_t *f, uint32_t first, uint32_t i, uint32_t depth)
{
    const dgxt_expr_t e    = *node_at(c, i);
    const dgxt_expr_t par  = e.parent == DGXT_PARSE_NONE ? (dgxt_expr_t){.kind = DGXT_EXPR_INT} : *node_at(c, e.parent);
    const bool        read = *mark(c, i, MARK_FLAGS) & MARK_LOOP, left = par.kind == DGXT_EXPR_ELSE && par.a == i;
    uint8_t           k, n;
    int32_t           v;
    bool              ok;
    /* a part of a value that is worked out as a whole */
    if (!read && !left && e.parent != DGXT_PARSE_NONE && !(*mark(c, e.parent, MARK_FLAGS) & MARK_LOOP)) return true;
    if (left) {
        /* the element comes when the value after ?? has its code */
        if (!(*mark(c, e.parent, MARK_FLAGS) & MARK_LOOP)) return true;
        return for_element(c, f, word_at(c, e.word)->part, depth, &n);
    }
    if (!read) {
        if (const_int(c, i, &v)) ok = for_number(c, f, DGXT_FOR_INT, v);
        else if (e.kind == DGXT_EXPR_FLOAT) {
            memcpy(&v, &e.f, sizeof v);
            ok = for_number(c, f, DGXT_FOR_FLOAT, v);
        } else {
            /* its first node, then its nodes as an expression of their own */
            uint32_t from = i, parent = e.parent;
            bool     raw;
            while (from > first && node_at(c, from)->kind != DGXT_EXPR_WORD && node_at(c, from)->kind != DGXT_EXPR_INT &&
                   node_at(c, from)->kind != DGXT_EXPR_FLOAT && node_at(c, from)->a != DGXT_PARSE_NONE)
                from = node_at(c, from)->a;
            AT(c->nodes, dgxt_expr_t, i).parent = DGXT_PARSE_NONE;
            ok                                  = compile_nodes(c, from, i, depth, NONE, false, true, &raw) && for_scalar(c, f, e.start, raw);
            AT(c->nodes, dgxt_expr_t, i).parent = parent;
        }
    } else {
        switch (e.kind) {
        case DGXT_EXPR_WORD: {
            const dgxt_word_t w = *word_at(c, e.word);
            ok                  = w.kind == DGXT_WORD_BARE ? for_parts(c, f, w.part, w.nparts, depth)
                                                           : for_fail(c, f, e.start, "is known only to its expression, not to a command or a string in it");
            break;
        }
        case DGXT_EXPR_UNARY:
            ok = FOR_PUT(c, f, DGXT_FOR_UNARY, e.op);
            break;
        case DGXT_EXPR_BINARY:
            if (!for_refused(c, f, &e)) return false;
            ok = e.op == DGXT_OP_AND ? FOR_PUT(c, f, DGXT_FOR_AND)
               : e.op == DGXT_OP_OR  ? FOR_PUT(c, f, DGXT_FOR_OR)
                                     : FOR_PUT(c, f, DGXT_FOR_BINARY, e.op);
            break;
        case DGXT_EXPR_COND:
            ok = FOR_PUT(c, f, DGXT_FOR_COND);
            break;
        case DGXT_EXPR_ELSE: {
            const uint32_t    part = word_at(c, node_at(c, e.a)->word)->part;
            const dgxt_part_t t    = *part_at(c, part);
            index_t           ix;
            ok = split_index(c, part + 1, t.count, 0, 0, &ix) && for_vector(c, f, t.start, t.len, depth, &k) &&
                 FOR_PUT(c, f, DGXT_FOR_ELEM_ELSE, k, ix.shape & DGXT_ELEM_TWO ? 2 : 1);
            break;
        }
        default:
            ok = for_refused(c, f, &e) && FOR_PUT(c, f, DGXT_FOR_CALL, e.op, (uint8_t)e.nargs);
            break;
        }
    }
    if (!ok) return false;
    if (par.kind == DGXT_EXPR_COND && par.a == i) return FOR_PUT(c, f, DGXT_FOR_THEN);
    if (par.kind == DGXT_EXPR_COND && par.b == i) return FOR_PUT(c, f, DGXT_FOR_SWITCH);
    if (par.kind == DGXT_EXPR_BINARY && par.a == i && par.op == DGXT_OP_AND) return FOR_PUT(c, f, DGXT_FOR_THEN);
    if (par.kind == DGXT_EXPR_BINARY && par.a == i && par.op == DGXT_OP_OR) return FOR_PUT(c, f, DGXT_FOR_OTHER);
    return true;
}

/* the code of the expression in src[from, to) */
static bool for_range(dgxt_comp_t *c, for_t *f, uint32_t from, uint32_t to, uint32_t depth)
{
    uint32_t nn = c->p.nnodes, nw = c->p.nwords, np = c->p.nparts, root;
    if (!parse_expr(c, from, to, depth, &root)) return false;
    for (uint32_t i = nn; i <= root; i++)
        *mark(c, i, MARK_FLAGS) = 0;
    /* a node reads the variables when an operand of it does; the operands come first */
    for (uint32_t i = nn; i <= root; i++) {
        const dgxt_expr_t e = *node_at(c, i);
        if (e.kind == DGXT_EXPR_WORD && for_reads(c, f, word_at(c, e.word)->part, word_at(c, e.word)->nparts)) *mark(c, i, MARK_FLAGS) = MARK_LOOP;
        if (e.kind == DGXT_EXPR_CALL && e.op == DGXT_FN_RAND) return for_refused(c, f, &e);
        if (e.parent != DGXT_PARSE_NONE) *mark(c, e.parent, MARK_FLAGS) |= *mark(c, i, MARK_FLAGS);
    }
    for (uint32_t i = nn; i <= root; i++)
        if (!for_node(c, f, nn, i, depth)) return false;
    c->p.nnodes = nn;
    c->p.nwords = nw;
    c->p.nparts = np;
    return true;
}

/* reads the names in src[from, to), all different: that of the accumulator when there is one, then one or two indices */
static bool for_names(const dgxt_comp_t *c, for_t *f, uint32_t from, uint32_t to, bool reduce)
{
    const char *s     = c->p.src;
    uint32_t    names = 0;
    while (from < to) {
        uint32_t end = from;
        if (s[from] == ' ') {
            from++;
            continue;
        }
        while (end < to && is_name_char(s[end]))
            end++;
        if (end == from || (end < to && s[end] != ' ') || (s[from] >= '0' && s[from] <= '9') || f->axes == 2 || for_name(c, f, from, end - from) >= 0)
            return false;
        const uint32_t i  = reduce && !names++ ? ACC : f->axes++;
        f->names[i].start = from;
        f->names[i].len   = end - from;
        from              = end;
    }
    return f->axes > 0;
}

bool dgxt_comp_vector_for(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, bool reduce)
{
    for_t          f     = {.what = reduce ? "vector reduce" : "vector for"};
    const uint32_t names = first + 1, expression = first + 2 + reduce;
    uint32_t       from, to;
    uint16_t       k;
    if (!source_of(c, cmd->word + names, &from, &to) || !for_names(c, &f, from, to, reduce))
        return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, names), "names of \"", f.what, "\" must be written there: ",
                              reduce ? "the accumulator and an index, or two for a vector of rows" : "one, or two for a vector of rows", NULL);
    if (!source_of(c, cmd->word + expression, &f.from, &f.to))
        return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, expression), "expression of \"", f.what, "\" must be in braces or have no substitution", NULL);
    /* the vector, the values the code reads in the place of the names, the start of a reduction, and the code in that of the expression */
    bool ok = dgxt_comp_push(c, cmd, first, false) && FOR_PUT(c, &f, reduce ? DGXT_REDUCE_CODE : DGXT_FOR_CODE, (uint8_t)f.axes) &&
              for_range(c, &f, f.from, f.to, cmd->depth + 1) &&
              (f.given ? dgxt_comp_emit8(c, DGXT_I_LIST, (uint8_t)f.given) : dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY)) &&
              (!reduce || dgxt_comp_push(c, cmd, first + 2, false)) && text_const(c, f.code.data, f.code.len, &k) &&
              dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, k) && dgxt_comp_invoke_c(c, d, 3u + reduce, NULL);
    vec_free(c, &f.code, 1);
    vec_free(c, &f.vectors, sizeof(for_vector_t));
    return ok;
}

bool dgxt_comp_simple(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i)
{
    uint32_t a, b;
    return source_of(c, cmd->word + i, &a, &b);
}

bool dgxt_comp_all_simple(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from, uint32_t to)
{
    for (uint32_t i = from; i < to; i++)
        if (!dgxt_comp_simple(c, cmd, i)) return false;
    return true;
}

bool dgxt_comp_script_late(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, bool discard)
{
    builder_t *b = c->b;
    b->evals++;
    bool ok = dgxt_comp_script(c, cmd, i, what, discard);
    b->evals--;
    return ok;
}

uint32_t dgxt_comp_commands(const dgxt_comp_t *c)
{
    return c->ncmds;
}

bool dgxt_comp_own(dgxt_comp_t *c, uint32_t *label)
{
    return dgxt_comp_label(c, label) && dgxt_comp_bind(c, *label) && dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY) && dgxt_comp_emit(c, DGXT_I_POP);
}

bool dgxt_comp_script_word(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char *what, bool discard)
{
    if (!compilable(c, cmd->word + i) || dgxt_comp_simple(c, cmd, i) || dgxt_comp_direct(c)) return dgxt_comp_script(c, cmd, i, what, discard);
    uint32_t depth = dgxt_comp_depth(c), start = dgxt_comp_here(c), own;
    if (!dgxt_comp_script_late(c, cmd, i, what, discard)) return false;
    uint32_t end = dgxt_comp_here(c);
    return dgxt_comp_own(c, &own) && dgxt_comp_info_range(c, start, end, own, depth, dgxt_comp_pos(c, cmd, i), DGXT_INFO_LATE);
}

/*
 * The place in the source of byte off of the text of word w, one source_of()
 * takes: its parts are text as written, and in braces backslash-newlines,
 * each one space of the text.
 */
static uint32_t source_at(const dgxt_comp_t *c, uint32_t w, size_t off)
{
    const dgxt_word_t *wd = word_at(c, w);
    uint32_t           at = wd->start + (wd->kind != DGXT_WORD_BARE);
    for (uint32_t i = wd->part; i < wd->part + wd->nparts; i++) {
        const dgxt_part_t *p = part_at(c, i);
        size_t             n = p->kind == DGXT_PART_TEXT ? p->len : 1;
        if (off < n) return p->start + (uint32_t)(p->kind == DGXT_PART_TEXT ? off : 0);
        off -= n;
        at = p->start + p->len;
    }
    return at;
}

bool dgxt_comp_element_script(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint32_t list, uint32_t k, bool discard, uint32_t *pos)
{
    uint32_t    w  = cmd->word + i, a, b;
    as_t        as = discard ? AS_VOID : AS_SCRIPT;
    bool        raw;
    size_t      len;
    const char *text = dgxt_comp_split_item(c, list, k, &len);
    *pos             = word_at(c, w)->start;
    if (source_of(c, w, &a, &b)) {
        /*
         * the element in the source: found again in the text the list was split
         * from, then in the source by the parts of the word, as a
         * backslash-newline in braces is one space of the text
         */
        const str_t *all = &AT(c->strs, str_t, AT(c->lists, lst_t, list).text);
        size_t       at = 0, start = 0, elen = 0;
        bool         literal = true, found = true;
        dgxt_error_t e;
        for (uint32_t n = 0; n <= k && found; n++)
            if (dgxt_list_element(all->bytes, all->len, &at, &start, &elen, &literal, &found, &e) != DGXT_OK) return internal(c, "list element");
        if (!found) return internal(c, "list element");
        *pos = source_at(c, w, start);
        if (literal) {
            c->b->bodies++;
            bool ok = compile_as(c, *pos, source_at(c, w, start + elen), cmd->depth + 1, as, NONE, &raw);
            c->b->bodies--;
            return ok;
        }
    }
    return compile_text(c, text, len, *pos, cmd->depth + 1, as, NONE, &raw);
}

/* ---- Commands ----------------------------------------------------------- */

/*
 * Pushes words from .. of the command as one list, for {*}: runs of words
 * as written made into lists, words after {*} as they are, all joined.
 * whole: the result must be a list even when it is a single word after {*}.
 */
static bool push_word_list(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from, uint8_t lists, bool whole)
{
    uint32_t pieces = 0, run = 0;
    for (uint32_t i = from; i < cmd->nwords; i++) {
        bool expand = word_at(c, cmd->word + i)->expand;
        if ((expand || run == 255) && run) {
            /* the words before, as written, become one list */
            if (!dgxt_comp_emit8(c, DGXT_I_LIST, (uint8_t)run)) return false;
            run = 0;
        }
        /* a word after {*}, or the first word of a run, is a new piece; the pieces below it are whole values */
        if ((expand || !run) && !piece(c, &pieces, DGXT_I_LIST_CONCAT)) return false;
        if (!push_word(c, cmd->word + i, cmd->depth, expand || (i < 8 && (lists >> i & 1)))) return false;
        if (!expand) run++;
    }
    if (run && !dgxt_comp_emit8(c, DGXT_I_LIST, (uint8_t)run)) return false;
    return (pieces == 1 && !whole) || dgxt_comp_emit8(c, DGXT_I_LIST_CONCAT, (uint8_t)pieces);
}

static bool expands(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    for (uint32_t i = 0; i < cmd->nwords; i++)
        if (word_at(c, cmd->word + i)->expand) return true;
    return false;
}

static bool push_words(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from, uint8_t lists)
{
    for (uint32_t i = from; i < cmd->nwords; i++)
        if (!push_word(c, cmd->word + i, cmd->depth, i < 8 && (lists >> i & 1))) return false;
    return true;
}

/* the words from .. go as one list: some after {*}, or more than an instruction counts */
static bool as_list(const dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from)
{
    return expands(c, cmd) || cmd->nwords - from > DGXT_MAX_WORDS;
}

/* the words from first on called as a command by a name known when it runs: what an error of the kind of a family kept goes on with */
static bool call_anyway(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t first)
{
    if (as_list(c, cmd, first)) return push_word_list(c, cmd, first, 0, false) && dgxt_comp_emit(c, DGXT_I_INVOKE_DYN_X);
    return push_words(c, cmd, first, 0) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, (uint8_t)(cmd->nwords - first));
}

/* the subcommands of dict as Tcl 8.6 has them, for the beginnings of their names, and those that take a name of a variable */
static const char *const dict_subs[] = {"append", "create", "exists",  "filter", "for",  "get",   "incr",   "info",   "keys", "lappend", "map",
                                        "merge",  "remove", "replace", "set",    "size", "unset", "update", "values", "with", NULL};
#define DICT_VAR_SUBS (1u << 0 | 1u << 6 | 1u << 9 | 1u << 14 | 1u << 16) /* append incr lappend set unset */

/*
 * The words of a core command that runs as a call and takes names of
 * variables, written as they are: a field of a structure of the program
 * is checked in them, as in those of the commands compiled. After {*} the
 * places of the words are known only when it runs.
 */
static bool check_var_words(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t    first = cmd->nwords, last = cmd->nwords;
    const char *text;
    size_t      len;
    if ((!c->opts.cmds || !c->opts.cmds->nstructs) && c->mdef == NONE && !c->cconsts.len && !c->opts.bodies) return true;
    if (cmd->core == DGXT_CORE_LSET) first = 1, last = 2;
    else if (cmd->core == DGXT_CORE_LASSIGN) first = 2;
    else if (cmd->core == DGXT_CORE_SCAN) first = 3;
    else if (cmd->core == DGXT_CORE_INFO && cmd->nwords == 5 && dgxt_comp_const(c, cmd, 1, &text, &len) &&
             dgxt_lookup_prefix(dgxt_info_subs, text, len) == DGXT_INFO_DEFAULT)
        first = 4, last = 5; /* info default procname arg varname */
    else if (cmd->core == DGXT_CORE_STRING && cmd->nwords > 5 && dgxt_comp_is(c, cmd, 1, "is")) {
        /* string is class ?-strict? ?-failindex varname? string: the option, as any beginning of it, before the string */
        for (uint32_t i = 3; i + 2 < cmd->nwords; i++)
            if (dgxt_comp_const(c, cmd, i, &text, &len) && len >= 2 && len <= 10 && !memcmp(text, "-failindex", len)) {
                first = i + 1, last = i + 2;
                break;
            }
    }
    else if (cmd->core == DGXT_CORE_DICT && cmd->nwords > 2 && dgxt_comp_const(c, cmd, 1, &text, &len)) {
        int sub = dgxt_lookup_prefix(dict_subs, text, len);
        if (sub >= 0 && (DICT_VAR_SUBS >> sub & 1)) first = 2, last = 3;
    }
    for (uint32_t i = 1; i < last && i < cmd->nwords; i++)
        if (dgxt_comp_word(c, cmd, i).expand) {
            dgxt_comp_finds_vars(c);
            return true;
        }
    for (uint32_t i = first; i < last && i < cmd->nwords; i++) {
        if (!dgxt_comp_const(c, cmd, i, &text, &len)) {
            if (dgxt_comp_failed(c)) return false;
            dgxt_comp_finds_vars(c);
            continue;
        }
        if (!dgxt_comp_check_var(c, text, len, false, dgxt_comp_pos(c, cmd, i))) return false;
    }
    return !dgxt_comp_failed(c);
}

/*
 * The number of its own the subcommand of dict or string at word 1 has, for
 * the count of words written, or that of the command: the executor then
 * neither pushes the name nor looks for it. A name shortened, or a wrong
 * count, is left to the command, which gives the error.
 */
static uint32_t core_of_sub(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *sub;
    size_t      len, n = strlen(dgxt_core[cmd->core].name);
    if ((cmd->core != DGXT_CORE_DICT && cmd->core != DGXT_CORE_STRING) || cmd->nwords < 2 || !dgxt_comp_const(c, cmd, 1, &sub, &len))
        return cmd->core;
    for (uint32_t k = DGXT_CORE_DICT_EXISTS; k < DGXT_CORE_COUNT; k++) {
        const dgxt_core_info_t *ci = &dgxt_core[k];
        if (!memcmp(ci->name, dgxt_core[cmd->core].name, n) && strlen(ci->name + n + 1) == len && !memcmp(ci->name + n + 1, sub, len))
            return cmd->nwords - 2 >= ci->min && (ci->max == DGXT_CORE_ANY || cmd->nwords - 2 <= ci->max) ? k : cmd->core;
    }
    return cmd->core;
}

bool dgxt_comp_invoke_core(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint8_t lists = compilers[cmd->core].lists;
    if (!check_var_words(c, cmd)) return false;
    /* list {*}... is the joining of its words itself */
    if (as_list(c, cmd, 1) && cmd->core == DGXT_CORE_LIST) return push_word_list(c, cmd, 1, 0, true);
    if (as_list(c, cmd, 1)) return push_word_list(c, cmd, 1, lists, false) && dgxt_comp_emit8(c, DGXT_I_INVOKE_CORE_X, cmd->core);
    uint32_t core = core_of_sub(c, cmd), first = core == cmd->core ? 1 : 2;
    return !dgxt_comp_failed(c) && push_words(c, cmd, first, lists) &&
           dgxt_comp_emit8_8(c, DGXT_I_INVOKE_CORE, (uint8_t)core, (uint8_t)(cmd->nwords - first));
}

/*
 * A call of a procedure or a command of the program by its name, without a
 * leading ::; the module keeps the name as written, for messages to quote
 * it as Tcl does.
 */
static bool invoke_named(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *name, size_t len, const char *written, size_t wlen)
{
    uint32_t s;
    uint16_t n;
    uint32_t pos = dgxt_comp_pos(c, cmd, 0);
    if (!intern(c, name, len, &s) || !PUSH(c, c->calls, call_t, ((call_t){s, c->file, line_of(c, pos), 0})) ||
        !dgxt_comp_name(c, written, wlen, DGXT_NAME_COMMAND, &n))
        return false;
    if (as_list(c, cmd, 1)) return push_word_list(c, cmd, 1, 0, false) && dgxt_comp_emit16(c, DGXT_I_INVOKE_X, n);
    return push_words(c, cmd, 1, 0) && dgxt_comp_emit16_8(c, DGXT_I_INVOKE, n, (uint8_t)(cmd->nwords - 1));
}

/* ---- Commands in C ------------------------------------------------------ */

/* the commands in C the compiler knows: those of the files of descriptions read, then those of the sets of an interpreter */
static uint32_t c_count(const dgxt_comp_t *c)
{
    uint32_t n = c->opts.cmds ? c->opts.cmds->count : 0;
    for (uint32_t i = 0; i < c->opts.ncsets; i++)
        n += c->opts.csets[i].count;
    return n;
}

static const dgx_tcl_command_t *c_at(const dgxt_comp_t *c, uint32_t i)
{
    if (c->opts.cmds) {
        if (i < c->opts.cmds->count) return &c->opts.cmds->cmds[i].cmd;
        i -= c->opts.cmds->count;
    }
    for (uint32_t k = 0;; k++) {
        if (i < c->opts.csets[k].count) return &c->opts.csets[k].commands[i];
        i -= c->opts.csets[k].count;
    }
}

static bool same_name(const char *a, const char *b, size_t blen)
{
    return a && strlen(a) == blen && !memcmp(a, b, blen);
}

const dgx_tcl_command_t *dgxt_comp_c_find(const dgxt_comp_t *c, const char *name, size_t len, const char *sub, size_t slen)
{
    for (uint32_t i = 0, n = c_count(c); i < n; i++) {
        const dgx_tcl_command_t *d = c_at(c, i);
        if (same_name(d->name, name, len) && (sub ? same_name(d->sub, sub, slen) : !d->sub)) return d;
    }
    return NULL;
}

bool dgxt_comp_c_named(const dgxt_comp_t *c, const char *name, size_t len, bool *subs)
{
    for (uint32_t i = 0, n = c_count(c); i < n; i++) {
        const dgx_tcl_command_t *d = c_at(c, i);
        if (!same_name(d->name, name, len)) continue;
        if (subs) *subs = d->sub != NULL;
        return true;
    }
    return false;
}

/*
 * The subcommands the descriptions give a name, of the group m looks in, in
 * the order of their texts, in memory of the compiler for *room of them;
 * NULL without it.
 */
static const char **sorted_subs(dgxt_comp_t *c, const char *name, size_t len, const dgxt_sub_match_t *m, uint32_t *count, uint32_t *room)
{
    size_t   wlen;
    uint32_t n = 0, all = c_count(c);
    for (uint32_t i = 0; i < all; i++) {
        const dgx_tcl_command_t *d = c_at(c, i);
        n += d->sub && same_name(d->name, name, len);
    }
    *room             = n ? n : 1;
    const char **subs = dgxt_alloc(c->m, *room * sizeof *subs);
    if (!subs) return oom(c), NULL;
    *count = 0;
    for (uint32_t i = 0; i < all; i++) {
        const dgx_tcl_command_t *d = c_at(c, i);
        if (!d->sub || !same_name(d->name, name, len) || !dgxt_cdesc_sub_word(m, d->sub, &wlen)) continue;
        uint32_t at = (*count)++;
        while (at && strcmp(subs[at - 1], d->sub) > 0) {
            subs[at] = subs[at - 1];
            at--;
        }
        subs[at] = d->sub;
    }
    return subs;
}

/*
 * The subcommand of a command in C a text names: the whole word, or any
 * unambiguous prefix, as Tcl takes the subcommand of an ensemble; NULL with
 * the error of Tcl at place pos.
 */
const dgx_tcl_command_t *dgxt_comp_sub(dgxt_comp_t *c, const char *name, size_t len, const char *group, size_t skip, const char *sub, size_t slen,
                                       uint32_t pos)
{
    dgxt_sub_match_t m = {.text = sub, .len = slen, .group = group, .skip = skip};
    uint32_t         count, room, all = c_count(c);
    /* an empty text begins every subcommand: it names the only one, as Tcl takes it */
    for (uint32_t i = 0; i < all; i++) {
        const dgx_tcl_command_t *d = c_at(c, i);
        if (d->sub && same_name(d->name, name, len)) dgxt_cdesc_sub_try(&m, d);
    }
    if (m.matches == 1) return m.found;
    const char **subs = sorted_subs(c, name, len, &m, &count, &room);
    if (!subs) return NULL;
    if (err_begin(c, pos)) dgxt_cdesc_sub_error(subs, count, skip, sub, slen, c->err->text, DGXT_COMPILE_ERROR_MAX);
    dgxt_free(c->m, subs, room * sizeof *subs);
    return NULL;
}

/* the error of a call with no word after its name, or after the word of a group, the first skip bytes of group; false */
static bool no_sub(dgxt_comp_t *c, const char *written, size_t wlen, const char *group, size_t skip, uint32_t pos)
{
    if (!err_begin(c, pos)) return false;
    err_put(c, "wrong # args: should be \"", 25);
    err_put(c, written, wlen);
    err_put(c, " ", 1);
    err_put(c, group, skip);
    err_put(c, "subcommand ?arg ...?\"", 21);
    return false;
}

/*
 * A call of a command in C: laid out by its description when its
 * subcommand is written as it is, else called by its name, the subcommand
 * found when it runs.
 */
static bool compile_c(dgxt_comp_t *c, dgxt_ccmd_t *cmd, const char *name, size_t len, bool subs, const char *written, size_t wlen)
{
    const char *sub, *group = "";
    size_t      slen, skip = 0;
    if (!subs) return dgxt_compile_ccall(c, cmd, dgxt_comp_c_find(c, name, len, NULL, 0), 1);
    /* the word of a subcommand, and after the word of a group one more */
    for (uint32_t at = 1;; at++) {
        if (cmd->nwords <= at) return no_sub(c, written, wlen, group, skip, dgxt_comp_pos(c, cmd, 0));
        if (!dgxt_comp_const(c, cmd, at, &sub, &slen)) {
            if (c->failed) return false;
            dgxt_comp_by_name(c, name, len, NULL, 0, dgxt_comp_pos(c, cmd, at));
            return invoke_named(c, cmd, name, len, written, wlen);
        }
        const dgx_tcl_command_t *d = dgxt_comp_sub(c, name, len, group, skip, sub, slen, dgxt_comp_pos(c, cmd, at));
        if (!d) return false;
        group = d->sub;
        if (!(skip = dgxt_cdesc_sub_group(d->sub, skip))) return dgxt_compile_ccall(c, cmd, d, at + 1);
    }
}

/* ---- Instances ---------------------------------------------------------- */

/* the class of a name, among those of the descriptions and of the sets the compiler knows; NULL when none has it */
static const dgx_tcl_class_t *class_named(const dgxt_comp_t *c, const char *name, size_t len)
{
    const dgxt_tcmd_class_t *t = c->opts.cmds ? dgxt_tcmd_class(c->opts.cmds, name, len) : NULL;
    if (t) return &t->desc;
    for (uint32_t i = 0; i < c->opts.ncsets; i++)
        for (uint32_t k = 0; k < c->opts.csets[i].nclasses; k++)
            if (same_name(c->opts.csets[i].classes[k]->name, name, len)) return c->opts.csets[i].classes[k];
    return NULL;
}

/*
 * A path, or the name of an object, made by the files or by a module given,
 * at the place it is made by them; *own tells which. Of an object of a
 * class of the files, k is the class and cls NULL.
 */
static bool add_decl(dgxt_comp_t *c, uint32_t s, const dgx_tcl_class_t *cls, uint32_t k, uint32_t file, uint32_t line, bool own)
{
    uint32_t at = AT(c->strs, str_t, s).decl;
    if (at == NONE) {
        AT(c->strs, str_t, s).decl = c->decls.len;
        return PUSH(c, c->decls, decl_t, ((decl_t){s, cls, file, line, own, k}));
    }
    /* the files hide a module given, and a later module given an earlier one */
    AT(c->decls, decl_t, at) = (decl_t){s, cls, file, line, own, k};
    return true;
}

static const char *pool_text(const dgxt_comp_t *c, uint32_t s);

/* the name of the class of a declaration */
static const char *decl_class(const dgxt_comp_t *c, const dgx_tcl_class_t *cls, uint32_t k)
{
    return cls ? cls->name : pool_text(c, AT(c->classes, cclass_t, k).name);
}

/* a path or the name of an object the files make, of a class in C, cls, or of class k of the files */
static bool declare(dgxt_comp_t *c, const char *path, size_t len, const dgx_tcl_class_t *cls, uint32_t k, uint32_t pos)
{
    uint32_t s, line = line_of(c, pos);
    char     num[DGXT_NUM_TEXT_MAX];
    if (!intern(c, path, len, &s)) return false;
    uint32_t at = AT(c->strs, str_t, s).decl;
    if (at == NONE || !AT(c->decls, decl_t, at).own) return add_decl(c, s, cls, k, c->file, line, true);
    const decl_t *d = &AT(c->decls, decl_t, at);
    if (d->cls == cls && d->k == k) return true;
    /* a path of two classes in one module: both places, this one first */
    if (!err_begin(c, pos)) return false;
    const char *file = c->files[d->file].name, *was = decl_class(c, d->cls, d->k), *is = decl_class(c, cls, k);
    err_put(c, "\"", 1);
    err_put(c, path, len);
    err_put(c, "\" is made a ", 12);
    err_put(c, is, strlen(is));
    err_put(c, " here, and a ", 13);
    err_put(c, was, strlen(was));
    err_put(c, " at ", 4);
    err_put(c, file, strlen(file));
    err_put(c, ":", 1);
    err_put(c, num, dgxt_num_int_text((int32_t)d->line, num));
    return false;
}

bool dgxt_comp_declare(dgxt_comp_t *c, const char *path, size_t len, const dgx_tcl_class_t *cls, uint32_t pos)
{
    return declare(c, path, len, cls, NONE, pos);
}

/* the class of a path a module given makes, which the files do not; NULL when none does */
static const dgx_tcl_class_t *other_class(const dgxt_comp_t *c, uint32_t s)
{
    const str_t *t = &AT(c->strs, str_t, s);
    return t->decl != NONE ? AT(c->decls, decl_t, t->decl).cls : NULL;
}

/*
 * The class of a path a call names: of the path the files make, wherever.
 * A first compiling knows only the paths made before the call, and
 * remembers a call of any other, which it compiles by its name: the files
 * may make the path later, and their path hides one a module given makes.
 * Those are known to the second compiling, which knows every path the
 * files make from the start. NULL when the class is not known: then the
 * call is by its name, and a text that comes while the scripts run, which
 * may call a path any instance has then, is compiled so for good.
 */
static const dgx_tcl_class_t *path_class(dgxt_comp_t *c, const char *path, size_t len, uint32_t pos)
{
    uint32_t s;
    if (!intern(c, path, len, &s)) return NULL;
    uint32_t at = AT(c->strs, str_t, s).decl;
    if (at != NONE && AT(c->decls, decl_t, at).own) return AT(c->decls, decl_t, at).cls;
    const dgx_tcl_class_t *cls = c->priors ? other_class(c, s) : NULL;
    if (cls || (c->priors && c->opts.dynamic)) return cls;
    PUSH(c, c->pcalls, pcall_t, ((pcall_t){s, c->file, line_of(c, pos)}));
    return NULL;
}

/* tells opts.by_instance of a subcommand of a class called by its name when the module runs, sub NULL for any of them */
static void by_instance(dgxt_comp_t *c, const dgx_tcl_class_t *cls, const char *sub, size_t slen, uint32_t pos)
{
    if (c->opts.by_instance) c->opts.by_instance(c->opts.arg, cls->name, strlen(cls->name), sub, slen, c->file, line_of(c, pos));
}

/* the subcommand of a class a text names, the whole name or any unambiguous prefix; NULL with the error of Tcl at place pos */
static const dgx_tcl_command_t *class_sub(dgxt_comp_t *c, const dgx_tcl_class_t *cls, const char *sub, size_t slen, uint32_t pos)
{
    bool                     ambiguous;
    const dgx_tcl_command_t *d = dgxt_cdesc_class_sub(cls, sub, slen, &ambiguous);
    if (!d && err_begin(c, pos)) dgxt_cdesc_class_sub_error(cls, sub, slen, c->err->text, DGXT_COMPILE_ERROR_MAX);
    return d;
}

/* wrong # args: should be ".p subcommand ?arg ...?" at pos */
static bool path_usage(dgxt_comp_t *c, const char *path, size_t len, uint32_t pos)
{
    if (!err_begin(c, pos)) return false;
    err_put(c, "wrong # args: should be \"", 25);
    err_put(c, path, len);
    err_put(c, " subcommand ?arg ...?\"", 22);
    return false;
}

/* whether a word from first on is -options written as it is */
static bool has_options_word(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t first)
{
    for (uint32_t i = first; i < cmd->nwords; i++)
        if (dgxt_comp_is(c, cmd, i, "-options")) return true;
    return false;
}

bool dgxt_comp_phrase_fixed(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first)
{
    const char *name = NULL;
    for (uint32_t k = 0; k < d->nwords && !name; k++)
        if (d->words[k].kind == DGX_TCL_PHRASE) name = d->words[k].name;
    for (uint32_t i = first; name && i < cmd->nwords; i++) {
        bool spread = word_at(c, cmd->word + i)->expand;
        if (spread || dgxt_comp_is(c, cmd, i, "-options"))
            return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, i), "a call of a command that takes a phrase has no ", spread ? "{*}" : "-options", ": word \"",
                                  name, DGXT_PHRASE_TEXT, NULL);
    }
    return !c->failed;
}

bool dgxt_comp_phrase(dgxt_comp_t *c, const char *text, size_t len, uint32_t pos, int32_t *number)
{
    uint32_t s, cls = c->pclass == NONE ? NONE : AT(c->classes, cclass_t, c->pclass).name;
    *number = -1;
    if (!len) return true;
    /* the program knows the phrases of the modules made on the computer, by the list written with them */
    if (c->opts.dynamic) return dgxt_comp_fail(c, pos, "a text compiled while the scripts run has no phrases, which dgx_tclc lists with a module", NULL);
    if (!intern(c, text, len, &s)) return false;
    c->pwritten++;
    for (uint32_t i = 0; i < c->phrases.len; i++)
        if (AT(c->phrases, cphrase_t, i).text == s && AT(c->phrases, cphrase_t, i).cls == cls) {
            *number = (int32_t)i;
            return true;
        }
    *number = (int32_t)c->phrases.len;
    return PUSH(c, c->phrases, cphrase_t, ((cphrase_t){cls, s, c->file, line_of(c, pos)}));
}

bool dgxt_comp_phrase_calls(const dgxt_comp_t *c)
{
    return c->opts.phrase_calls != NULL;
}

bool dgxt_comp_phrase_call(dgxt_comp_t *c, const dgx_tcl_command_t *d, const char *phrases, const char *words, uint32_t pos)
{
    uint32_t cls = c->pclass == NONE ? NONE : AT(c->classes, cclass_t, c->pclass).name;
    return PUSH(c, c->phcalls, cpcall_t, ((cpcall_t){d, phrases, words, cls, c->file, line_of(c, pos)}));
}

/* the phrases of the module, for opts.phrases, then its calls that have them */
static void tell_phrases(dgxt_comp_t *c)
{
    for (uint32_t i = 0; c->opts.phrases && i < c->phrases.len; i++) {
        const cphrase_t *p = &AT(c->phrases, cphrase_t, i);
        const str_t     *t = &AT(c->strs, str_t, p->text);
        c->opts.phrases(c->opts.phrases_arg, p->cls == NONE ? "" : AT(c->strs, str_t, p->cls).bytes, t->bytes, t->len, p->file, p->line);
    }
    for (uint32_t i = 0; c->opts.phrase_calls && i < c->phcalls.len; i++) {
        const cpcall_t *p = &AT(c->phcalls, cpcall_t, i);
        c->opts.phrase_calls(c->opts.phrases_arg, p->cls == NONE ? "" : AT(c->strs, str_t, p->cls).bytes, p->d, p->file, p->line, p->phrases, p->words);
    }
}

/* a call of a path by its name, its subcommand found when it runs: the words as written, the first the subcommand */
static bool invoke_path(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *path, size_t len)
{
    uint16_t n;
    if (!dgxt_comp_name(c, path, len, DGXT_NAME_COMMAND, &n)) return false;
    if (as_list(c, cmd, 1)) return push_word_list(c, cmd, 1, 0, false) && dgxt_comp_emit16(c, DGXT_I_INVOKE_X, n);
    return push_words(c, cmd, 1, 0) && dgxt_comp_emit16_8(c, DGXT_I_INVOKE, n, (uint8_t)(cmd->nwords - 1));
}

/*
 * A call of the path of an instance, as Tk calls a widget: laid out by the
 * description of the subcommand of its class when the subcommand is
 * written as it is, the path its first word; by its name when it is not.
 * A path no file makes, nor a module given, is an error when all the
 * files are compiled, unless an instance of the interpreter has it; one
 * the files make after the call is compiled again (dgxt_compile()).
 */
static bool compile_path(dgxt_comp_t *c, dgxt_ccmd_t *cmd, const char *path, size_t len)
{
    const char *sub;
    size_t      slen;
    uint32_t    pos = dgxt_comp_pos(c, cmd, 0);
    if (dgxt_path_form(path, len) != DGXT_PATH) return fail_quoting(c, pos, "invalid command name \"", path, len, "\"");
    const dgx_tcl_class_t *cls = path_class(c, path, len, pos);
    if (c->failed) return false;
    /* a call compiled so only when the files make the path later, and compiled again then */
    if (!cls) return invoke_path(c, cmd, path, len);
    if (cmd->nwords < 2) return path_usage(c, path, len, pos);
    if (!dgxt_comp_const(c, cmd, 1, &sub, &slen)) {
        if (c->failed) return false;
        by_instance(c, cls, NULL, 0, dgxt_comp_pos(c, cmd, 1));
        return invoke_path(c, cmd, path, len);
    }
    const dgx_tcl_command_t *d = class_sub(c, cls, sub, slen, dgxt_comp_pos(c, cmd, 1));
    if (!d) return false;
    /* words of {*} and pairs after -options are told apart when the call runs, as those of a call by its name are, as Tk tells them */
    if (expands(c, cmd) || has_options_word(c, cmd, 2)) {
        if (!dgxt_comp_phrase_fixed(c, cmd, d, 2)) return false;
        by_instance(c, cls, d->sub, strlen(d->sub), dgxt_comp_pos(c, cmd, 1));
        return invoke_path(c, cmd, path, len);
    }
    return dgxt_compile_ccall(c, cmd, d, 2);
}

/* a callback whose command is the path of an instance: its subcommand and its words checked as when it runs */
static bool path_callback(dgxt_comp_t *c, const char *path, size_t len, uint32_t list, uint32_t pos, const char **text, size_t *tlen)
{
    size_t slen;
    if (dgxt_path_form(path, len) != DGXT_PATH) return fail_quoting(c, pos, "invalid command name \"", path, len, "\"");
    const dgx_tcl_class_t *cls = path_class(c, path, len, pos);
    if (!cls) return !c->failed;
    if (dgxt_comp_split_count(c, list) < 2) return path_usage(c, path, len, pos);
    const char              *sub = dgxt_comp_split_item(c, list, 1, &slen);
    const dgx_tcl_command_t *d   = class_sub(c, cls, sub, slen, pos);
    if (!d) return false;
    by_instance(c, cls, d->sub, strlen(d->sub), pos);
    return dgxt_comp_callback_words(c, d, list, 2, pos, text, tlen);
}

/*
 * The calls of paths the files had not made before them, of a first
 * compiling: a path made later by the files or by a module given means the
 * files are compiled again, *again set; a path no one makes is the error
 * of Tcl at the first call of it, but in a text that comes while the
 * scripts run, which calls it by its name.
 */
static bool check_paths(dgxt_comp_t *c, bool *again)
{
    *again = false;
    for (uint32_t i = 0; i < c->pcalls.len; i++) {
        pcall_t      call = AT(c->pcalls, pcall_t, i);
        const str_t *s    = &AT(c->strs, str_t, call.str);
        if (!c->priors && ((s->decl != NONE && AT(c->decls, decl_t, s->decl).own) || other_class(c, call.str))) *again = true;
        else if (!c->opts.dynamic) {
            c->failed       = true;
            c->err->file    = call.file;
            c->err->line    = call.line;
            c->err->text[0] = 0;
            err_put(c, "invalid command name \"", 22);
            err_put(c, s->bytes, s->len);
            err_put(c, "\"", 1);
            return false;
        }
    }
    return true;
}

/* the paths of the modules given, after which the paths a first compiling found the files make */
static bool add_paths(dgxt_comp_t *c)
{
    for (uint32_t m = 0; m < c->opts.nunits; m++) {
        const dgxt_unit_t *u = c->opts.units[m];
        for (uint32_t i = 0; i < u->head->ndecls; i++) {
            const dgxt_ustr_t     *path = dgxt_unit_str(u, u->decls[i].path), *name = dgxt_unit_str(u, u->decls[i].cls);
            const dgx_tcl_class_t *cls = class_named(c, dgxt_ustr_bytes(name), name->len);
            uint32_t               s;
            /* a class no description has: its path is unknown, as a call of it would be */
            if (!cls) continue;
            if (!intern(c, dgxt_ustr_bytes(path), path->len, &s) || !add_decl(c, s, cls, NONE, 0, 0, false)) return false;
        }
    }
    for (uint32_t i = 0; c->priors && i < c->priors->count; i++) {
        const prior_t *p = &c->priors->paths[i];
        uint32_t       s;
        if (!intern(c, p->text, p->len, &s) || !add_decl(c, s, p->cls, p->k, p->file, p->line, true)) return false;
    }
    return true;
}

/*
 * The paths the files make, and the names of the objects of the classes in
 * C, for the module: their texts and the names of their classes as
 * constants. An object of a class of the files is no part of it, as a
 * module compiled with this one knows no class of it.
 */
static bool decl_table(dgxt_comp_t *c)
{
    for (uint32_t i = 0; i < c->decls.len; i++) {
        const decl_t *d = &AT(c->decls, decl_t, i);
        uint16_t      path, cls;
        if (!d->own || !d->cls) continue;
        if (!str_const(c, d->str, &path) || !text_const(c, d->cls->name, strlen(d->cls->name), &cls) ||
            !PUSH(c, c->udecls, dgxt_decl_t, ((dgxt_decl_t){path, cls})))
            return false;
    }
    return true;
}

/* ---- tailcall ----------------------------------------------------------- */

/*
 * A command a tailcall calls gets its words when it runs, laid out then: a
 * word of code among them, a script, a body, an expression or a callback,
 * would not be compiled with the module, and the commands it calls would
 * not be known to a build that keeps only those its modules call. So a
 * command that may take code is no command for tailcall, but in a text the
 * compiler on the chip compiles, which may call the commands of the core
 * so, as their words are compiled when they run there. A phrase is numbered
 * when the call is compiled, so a command that takes one is none either.
 */

/* the code a description takes among its words, or a phrase, for a message: "a body", "a script"; NULL when it takes none */
static const char *code_word(const dgx_tcl_command_t *d)
{
    for (uint32_t i = 0; d && i < d->nwords; i++)
        switch (d->words[i].kind) {
        case DGX_TCL_BODY:
            return "a body";
        case DGX_TCL_EXPR:
            return "an expression";
        case DGX_TCL_SCRIPT:
            return "a script";
        case DGX_TCL_CALLBACK:
            return "a callback";
        case DGX_TCL_PHRASE:
            return "a phrase";
        default:
            break;
        }
    return NULL;
}

/* whether word i of a call is written as it is, no {*} before it: its text then */
static bool tail_word(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const char **text, size_t *len)
{
    return i < cmd->nwords && !word_at(c, cmd->word + i)->expand && dgxt_comp_const(c, cmd, i, text, len);
}

/* whether a word from i on comes after {*}, so the places of the words are known only when the call runs */
static bool tail_spread(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i)
{
    for (; i < cmd->nwords; i++)
        if (word_at(c, cmd->word + i)->expand) return true;
    return false;
}

/*
 * Whether core command core, named by word at of a call of tailcall, may
 * take code there: one that runs only compiled, eval, uplevel, after with a
 * script, dict for, map, update or with. A word its form depends on that is known
 * only when the call runs counts as one that would take code.
 */
static bool core_code(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t at, int core, const char **sub_name)
{
    const char *text;
    size_t      len;
    uint32_t    n = cmd->nwords - at - 1;
    if (dgxt_core[core].flags & DGXT_CORE_COMPILED || core == DGXT_CORE_UPLEVEL) return true;
    if (core == DGXT_CORE_AFTER) {
        /* after ms, after next ms, after cancel, after info take none */
        if (tail_spread(c, cmd, at + 1)) return true;
        if (n < 2) return false;
        if (!tail_word(c, cmd, at + 1, &text, &len)) return true;
        int sub = dgxt_lookup_prefix(dgxt_after_subs, text, len);
        return !(sub == DGXT_AFTER_CANCEL || sub == DGXT_AFTER_INFO || (sub == DGXT_AFTER_NEXT && n == 2));
    }
    if (core == DGXT_CORE_DICT && n) {
        if (!tail_word(c, cmd, at + 1, &text, &len)) return true;
        int sub = dgxt_lookup_prefix(dict_subs, text, len);
        if (sub >= 0) *sub_name = dict_subs[sub];
        return sub >= 0 && (!strcmp(dict_subs[sub], "for") || !strcmp(dict_subs[sub], "map") || !strcmp(dict_subs[sub], "update") ||
                            !strcmp(dict_subs[sub], "with"));
    }
    return false;
}

/* the error of a command that takes code, named by word at, called by tailcall: what it takes, and whether by a subcommand of it */
static bool fail_code(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t at, const char *name, size_t len, const char *sub, const char *what, bool some)
{
    const char *texts[] = {some ? "a subcommand of \"" : "\"", "\" takes ", what,
                           some ? ": tailcall cannot call it with a subcommand known only when it runs" : " and cannot be called by tailcall"};
    if (!err_begin(c, dgxt_comp_pos(c, cmd, at))) return false;
    err_put(c, texts[0], strlen(texts[0]));
    err_put(c, name, len);
    if (sub) {
        err_put(c, " ", 1);
        err_put(c, sub, strlen(sub));
    }
    for (uint32_t i = 1; i < 4; i++)
        err_put(c, texts[i], strlen(texts[i]));
    return false;
}

/*
 * The name of a tailcall at word at, written as it is: checked and told of
 * as that of a call is, the executor looking for it by its name when it
 * runs, and refused when the command may take code. *linked: a procedure,
 * or a command the program has, which TAILCALL calls through the link of
 * name, the name as written; any other is called by its name.
 */
static const decl_t            *object_decl(const dgxt_comp_t *c, const char *name, size_t len);
static bool                     unknown_method(dgxt_comp_t *c, uint32_t k, const char *sub, size_t slen, uint32_t pos);
static bool                     method_public(const dgxt_comp_t *c, uint32_t k, uint32_t name);
static const dgx_tcl_command_t *c_method(const dgxt_comp_t *c, uint32_t k, uint32_t name);
static const dgx_tcl_class_t   *family_c(const dgxt_comp_t *c, uint32_t k);

static bool tail_name(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t at, const char *name, size_t len, bool *linked, uint16_t *link)
{
    const char *written = name, *sub;
    size_t      wlen    = len, slen;
    uint32_t    pos     = dgxt_comp_pos(c, cmd, at), s;
    bool        subs, sub_known;
    *linked = false;
    if (len >= 2 && name[0] == ':' && name[1] == ':')
        while (len && *name == ':')
            name++, len--;
    sub_known = tail_word(c, cmd, at + 1, &sub, &slen);
    if (c->failed) return false;
    if (len && name[0] == '.') {
        /* the path of an instance: a subcommand written as it is checked when its class is known, as for a call of it */
        if (dgxt_path_form(name, len) != DGXT_PATH) return fail_quoting(c, pos, "invalid command name \"", name, len, "\"");
        const dgx_tcl_class_t *cls = path_class(c, name, len, pos);
        if (c->failed) return false;
        if (!cls) return true;
        if (cmd->nwords < at + 2) return path_usage(c, name, len, pos);
        const dgx_tcl_command_t *d = NULL;
        if (sub_known && !(d = class_sub(c, cls, sub, slen, dgxt_comp_pos(c, cmd, at + 1)))) return false;
        for (uint32_t i = 0; !d && i < cls->count; i++)
            if (code_word(&cls->subs[i])) return fail_code(c, cmd, at, name, len, NULL, code_word(&cls->subs[i]), true);
        if (code_word(d)) return fail_code(c, cmd, at, name, len, d->sub, code_word(d), false);
        by_instance(c, cls, d ? d->sub : NULL, d ? strlen(d->sub) : 0, pos);
        return true;
    }
    if (has_namespace(name, len)) return dgxt_comp_fail(c, pos, "namespaces are not supported", NULL);
    /* next and self of a method call it when it ends, from its caller, as TclOO calls them: no method runs there */
    if (len == 4 && self_method(c) && (!memcmp(name, "next", 4) || !memcmp(name, "self", 4)) && !c->survey)
        return fail_quoting(c, pos, "", name, len, " may only be called from inside a method");
    int core = dgxt_core_find(name, len);
    if (core >= 0) {
        const char *sub_name = NULL;
        bool        code     = core_code(c, cmd, at, core, &sub_name);
        if (c->failed) return false;
        if (code && !c->opts.dynamic) {
            if (core != DGXT_CORE_EVAL && core != DGXT_CORE_AFTER && core != DGXT_CORE_DICT && core != DGXT_CORE_UPLEVEL)
                return fail_quoting(c, pos, "\"", name, len, "\" runs only compiled and cannot be called by tailcall");
            return fail_code(c, cmd, at, name, len, sub_name, "a script", false);
        }
        dgxt_comp_by_name(c, dgxt_core[core].name, strlen(dgxt_core[core].name), NULL, 0, pos);
        /* text compiled on the chip runs a command that takes code by eval */
        if (code) dgxt_comp_by_name(c, "eval", 4, NULL, 0, pos);
        /* tailcall tailcall: the command of the inner one is checked as that of a call of tailcall */
        if (core == DGXT_CORE_TAILCALL && at + 1 < cmd->nwords) {
            bool     inner_linked;
            uint16_t inner;
            if (sub_known) return tail_name(c, cmd, at + 1, sub, slen, &inner_linked, &inner);
            dgxt_comp_by_name(c, NULL, 0, NULL, 0, dgxt_comp_pos(c, cmd, at + 1));
        }
        return true;
    }
    if (dgxt_comp_c_named(c, name, len, &subs)) {
        /* a command in C, its words laid out when it runs; a subcommand written as it is checked now */
        const dgx_tcl_command_t *d = NULL;
        const char *group = "";
        size_t      skip  = 0;
        for (uint32_t i = at + 1; subs; i++) {
            if (cmd->nwords <= i) return no_sub(c, written, wlen, group, skip, pos);
            d = NULL;
            if (!sub_known) break;
            if (!(d = dgxt_comp_sub(c, name, len, group, skip, sub, slen, dgxt_comp_pos(c, cmd, i)))) return false;
            group = d->sub;
            if (!(skip = dgxt_cdesc_sub_group(d->sub, skip))) break;
            /* the word after that of a group */
            sub_known = tail_word(c, cmd, i + 1, &sub, &slen);
            if (c->failed) return false;
        }
        if (!subs) d = dgxt_comp_c_find(c, name, len, NULL, 0);
        /* a subcommand known only when it runs may be any of the command */
        for (uint32_t i = 0, all = c_count(c); !d && i < all; i++) {
            const dgx_tcl_command_t *e = c_at(c, i);
            if (strlen(e->name) == len && !memcmp(e->name, name, len) && code_word(e))
                return fail_code(c, cmd, at, name, len, NULL, code_word(e), true);
        }
        if (code_word(d)) return fail_code(c, cmd, at, name, len, d->sub, code_word(d), false);
        dgxt_comp_by_name(c, name, len, d && subs ? d->sub : NULL, d && subs ? strlen(d->sub) : 0, pos);
        return true;
    }
    /*
     * an object the files make, or a module given, which the call finds by its name when it runs: its method written as
     * it is checked now, as for a call of it
     */
    const decl_t *od = object_decl(c, name, len);
    if (od) {
        if (cmd->nwords < at + 2) return fail_quoting(c, pos, "wrong # args: should be \"", name, len, " method ?arg ...?\"");
        if (!sub_known || (slen == 7 && !memcmp(sub, "destroy", 7))) return true;
        if (od->cls) {
            const dgx_tcl_command_t *m = dgxt_cdesc_class_method(od->cls, sub, slen);
            if (!m && err_begin(c, dgxt_comp_pos(c, cmd, at + 1)))
                dgxt_cdesc_class_method_error(od->cls, sub, slen, c->err->text, DGXT_COMPILE_ERROR_MAX);
            if (!m) return false;
            if (code_word(m)) return fail_code(c, cmd, at, name, len, m->sub, code_word(m), false);
            by_instance(c, od->cls, m->sub, strlen(m->sub), pos);
            return true;
        }
        if (!intern(c, sub, slen, &s)) return false;
        if (!method_public(c, od->k, s)) return unknown_method(c, od->k, sub, slen, dgxt_comp_pos(c, cmd, at + 1));
        const dgx_tcl_command_t *m = c_method(c, od->k, s);
        if (m) by_instance(c, family_c(c, od->k), m->sub, strlen(m->sub), pos);
        return true;
    }
    /* a procedure, of the files or of a library, or a command the program has: checked when all the files are compiled */
    *linked = true;
    return intern(c, name, len, &s) && PUSH(c, c->calls, call_t, ((call_t){s, c->file, line_of(c, pos), 0})) &&
           dgxt_comp_name(c, written, wlen, DGXT_NAME_COMMAND, link);
}

/*
 * tailcall ?command? ?arg ...?: in the block of a procedure, outside any
 * catch, the procedure ends there and the command is called in its place,
 * TAILCALL through the link of a name written as it is, TAILCALL_X by its
 * name when it runs. Anywhere else, and with no command, it is a call of
 * the core command, which leaves the command for the procedure to call
 * when it ends (code.h). A name from a substitution is known only when it
 * runs.
 */
bool dgxt_compile_tailcall(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *name;
    size_t      len;
    bool        linked = false;
    uint16_t    link   = 0;
    uint32_t    d      = c->b->depth;
    /* the frame of a constructor or a destructor makes or destroys its object as it ends, which nothing else ends in its place */
    if (c->mdef != NONE && AT(c->cdefs, cdef_t, c->mdef).kind != CDEF_METHOD && !c->survey)
        return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0), "tailcall stands in no constructor and no destructor", NULL);
    /* a method of the class of the object in place of the method that ends */
    if (cmd->nwords > 1 && dgxt_comp_is(c, cmd, 1, "my")) {
        if (c->mdef != NONE && (c->b->kind != DGXT_BLOCK_PROC || c->b->catches))
            return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0),
                                  "tailcall my stands where the method ends: not inside catch or try, nor in a body a command runs", NULL);
        return dgxt_comp_my(c, cmd, 1, true);
    }
    if (cmd->nwords > 1) {
        if (!word_at(c, cmd->word + 1)->expand && dgxt_comp_const(c, cmd, 1, &name, &len)) {
            if (!tail_name(c, cmd, 1, name, len, &linked, &link)) return false;
        } else if (c->failed) return false;
        else dgxt_comp_by_name(c, NULL, 0, NULL, 0, dgxt_comp_pos(c, cmd, 1));
    }
    if (cmd->nwords < 2 || c->b->kind != DGXT_BLOCK_PROC || c->b->catches) return dgxt_comp_invoke_core(c, cmd);
    bool ok = linked && !as_list(c, cmd, 2) ? push_words(c, cmd, 2, 0) && dgxt_comp_emit16_8(c, DGXT_I_TAILCALL, link, (uint8_t)(cmd->nwords - 2))
                                            : push_word_list(c, cmd, 1, 0, false) && dgxt_comp_emit(c, DGXT_I_TAILCALL_X);
    if (!ok) return false;
    as_result(c, d);
    return true;
}

bool dgxt_comp_invoke_dyn(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    dgxt_comp_finds_vars(c);
    const char *name = dgxt_core[cmd->core].name;
    if (!dgxt_comp_push_string(c, name, strlen(name))) return false;
    if (as_list(c, cmd, 0))
        return dgxt_comp_emit8(c, DGXT_I_LIST, 1) && push_word_list(c, cmd, 1, 0, true) && dgxt_comp_emit8(c, DGXT_I_LIST_CONCAT, 2) &&
               dgxt_comp_emit(c, DGXT_I_INVOKE_DYN_X);
    return push_words(c, cmd, 1, 0) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, (uint8_t)cmd->nwords);
}

uint64_t dgxt_comp_body_enter(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, uint8_t info)
{
    uint64_t saved = (uint64_t)c->body_pos << 8 | c->body_info;
    if (c->line_fixed == NONE) {
        c->body_pos  = word_at(c, cmd->word + i)->start;
        c->body_info = info;
    }
    return saved;
}

void dgxt_comp_body_leave(dgxt_comp_t *c, uint64_t saved)
{
    c->body_pos  = (uint32_t)(saved >> 8);
    c->body_info = (uint8_t)saved;
}

bool dgxt_comp_eval_value(dgxt_comp_t *c, uint32_t pos, bool discard)
{
    return dgxt_comp_push_string(c, "eval", 4) && dgxt_comp_emit8(c, DGXT_I_PICK, (uint8_t)(pos + 1)) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, 2) &&
           (!discard || dgxt_comp_pop(c));
}

/*
 * Whether a command that takes scripts or expressions has one, or a word
 * that tells them apart, from a substitution, with opts.dynamic: it is then
 * compiled when it runs, its words substituted once, as Tcl does. The
 * lists of foreach and lmap, the names of the variables of catch and the
 * string of switch are values; a body of foreach or lmap from a
 * substitution runs as eval runs it, turn by turn (dgxt_comp_foreach()).
 */
static bool dynamic_words(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    uint32_t from = 1, to = cmd->nwords;
    switch (cmd->core) {
    case DGXT_CORE_FOREACH:
    case DGXT_CORE_LMAP:
        /* the varLists, and room for the body under the lists */
        if (to > 400 && !compilable(c, cmd->word + to - 1)) return true;
        for (uint32_t i = 1; i + 1 < to; i += 2)
            if (!compilable(c, cmd->word + i)) return true;
        return false;
    case DGXT_CORE_CATCH:
        to = 2;
        break;
    case DGXT_CORE_SWITCH:
        /* the options written as they are, then the string */
        for (; from < to; from++) {
            const char *text;
            size_t      len;
            if (!compilable(c, cmd->word + from) || !dgxt_comp_const(c, cmd, from, &text, &len) || !len || text[0] != '-') break;
            if (len == 2 && text[1] == '-') {
                from++;
                break;
            }
        }
        /* a word from a substitution that the words after it say is no string, as an odd count of patterns and bodies, is an option */
        if (from < to && !compilable(c, cmd->word + from) && (to - from - 1) % 2 && to - from - 1 > 1) return true;
        from++;
        break;
    default:
        break;
    }
    for (uint32_t i = from; i < to; i++)
        if (!compilable(c, cmd->word + i)) return true;
    return false;
}

static bool          compile_oo(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *name, size_t len);
static bool          compile_declaration(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgxt_tcmd_decl_t *d);
static uint32_t      class_of_text(const dgxt_comp_t *c, const char *name, size_t len);
static bool          compile_new(dgxt_comp_t *c, dgxt_ccmd_t *cmd, uint32_t k, const dgx_tcl_class_t *cls, const char *written, size_t wlen);
static const decl_t *object_decl(const dgxt_comp_t *c, const char *name, size_t len);
static bool          compile_object(dgxt_comp_t *c, dgxt_ccmd_t *cmd, const decl_t *d, const char *name, size_t len);
static bool          object_callback(dgxt_comp_t *c, const decl_t *d, const char *name, size_t len, uint32_t list, uint32_t pos,
                                     const char **text, size_t *tlen);
static uint32_t      class_special(const dgxt_comp_t *c, uint32_t k, uint8_t kind);
static bool          compile_next(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);
static bool          compile_self(dgxt_comp_t *c, const dgxt_ccmd_t *cmd);

static bool compile_command(dgxt_comp_t *c, dgxt_ccmd_t *cmd)
{
    const char *name;
    size_t      len;
    uint32_t    pos    = dgxt_comp_pos(c, cmd, 0);
    bool        expand = expands(c, cmd);
    if (!dgxt_comp_const(c, cmd, 0, &name, &len)) {
        if (c->failed) return false;
        /* a name known when it runs; the name counts as a word of INVOKE_DYN */
        dgxt_comp_by_name(c, NULL, 0, NULL, 0, pos);
        if (as_list(c, cmd, 0)) return push_word_list(c, cmd, 0, 0, false) && dgxt_comp_emit(c, DGXT_I_INVOKE_DYN_X);
        return push_words(c, cmd, 0, 0) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, (uint8_t)cmd->nwords);
    }
    const char *written = name;
    size_t      wlen    = len;
    if (len >= 2 && name[0] == ':' && name[1] == ':')
        while (len && *name == ':')
            name++, len--;
    /* the path of an instance, as Tk calls a widget */
    if (len && name[0] == '.') return compile_path(c, cmd, name, len);
    /* the classes, read before the files, are defined now: their methods compiled, nothing left to run */
    if (len > 4 && !memcmp(name, "oo::", 4)) return compile_oo(c, cmd, written, wlen);
    if (has_namespace(name, len)) return dgxt_comp_fail(c, pos, "namespaces are not supported", NULL);
    if (c->mdef != NONE || (len == 2 && !memcmp(name, "my", 2))) {
        if (len == 2 && !memcmp(name, "my", 2)) return dgxt_comp_my(c, cmd, 0, false);
        /* those of a class of objects, as in TclOO; a class of owners calls its methods by my alone */
        if (len == 4 && self_method(c) && !memcmp(name, "next", 4)) return compile_next(c, cmd);
        if (len == 4 && self_method(c) && !memcmp(name, "self", 4)) return compile_self(c, cmd);
        if ((len == 4 && (!memcmp(name, "next", 4) || !memcmp(name, "self", 4)))) {
            bool guessing = kind_guessing(c);
            fail_quoting(c, pos, "", name, len, " is not taken: a method of a class of a module calls its methods by my, and no method of a base");
            return kind_end(c, guessing) && call_anyway(c, cmd, 0);
        }
    }
    const dgxt_tcmd_decl_t *decl = c->opts.cmds ? dgxt_tcmd_decl(c->opts.cmds, name, len) : NULL;
    if (decl) return compile_declaration(c, cmd, decl);
    uint32_t k = class_of_text(c, name, len);
    /* the objects a script makes, of a class of the files or of a class in C with a constructor; or a class of owners */
    if (k != NONE) return compile_new(c, cmd, k, NULL, written, wlen);
    const dgx_tcl_class_t *oc = class_named(c, name, len);
    if (oc && oc->ctor) return compile_new(c, cmd, NONE, oc, written, wlen);
    /* an object the files make, or a module given, a command of its own */
    const decl_t *od = object_decl(c, name, len);
    if (od) return compile_object(c, cmd, od, name, len);
    int  core = dgxt_core_find(name, len);
    bool subs;
    if (core < 0 && dgxt_comp_c_named(c, name, len, &subs)) return compile_c(c, cmd, name, len, subs, written, wlen);
    if (core < 0) return invoke_named(c, cmd, name, len, written, wlen);
    cmd->core     = (uint8_t)core;
    bool compiled = dgxt_core[core].flags & DGXT_CORE_COMPILED;
    if (expand && core != DGXT_CORE_EVAL && core != DGXT_CORE_TAILCALL && core != DGXT_CORE_UPLEVEL) {
        /* the words of a command that takes scripts are known only when it runs: it is compiled then, or it cannot be */
        if ((compiled || core == DGXT_CORE_DICT) && c->opts.dynamic) return dgxt_comp_invoke_dyn(c, cmd);
        if (compiled) return dgxt_comp_fail(c, pos, "{*} cannot be used with \"", dgxt_core[core].name, "\"", NULL);
        /* rename of names known only when it runs may take any procedure */
        if (core == DGXT_CORE_RENAME) dgxt_comp_all_names(c);
        return dgxt_comp_invoke_core(c, cmd);
    }
    uint32_t args = cmd->nwords - 1;
    if (!expand && (args < dgxt_core[core].min || (dgxt_core[core].max != DGXT_CORE_ANY && args > dgxt_core[core].max)))
        return dgxt_comp_wrong_args(c, cmd);
    if (compiled && c->opts.dynamic && core != DGXT_CORE_EVAL && dynamic_words(c, cmd)) return dgxt_comp_invoke_dyn(c, cmd);
    if (compilers[core].fn) return compilers[core].fn(c, cmd);
    return dgxt_comp_invoke_core(c, cmd);
}

/*
 * With the text kept, the command at cmd begins here: its text runs to the
 * ; or newline that ends it, or to the end of the script, as Tcl quotes it.
 * Its number in the table of the block, or NONE.
 */
static uint32_t cmd_text_end(const dgxt_comp_t *c, const dgxt_cmd_t *cmd)
{
    const char *s  = c->p.src;
    uint32_t    to = cmd->next;
    if (to > cmd->end && (s[to - 1] == ';' || s[to - 1] == '\n') && !(s[to - 1] == '\n' && to - 2 >= cmd->end && s[to - 2] == '\\')) to--;
    return to;
}

static bool cmd_begin(dgxt_comp_t *c, const dgxt_cmd_t *cmd, uint32_t *index)
{
    builder_t *b = c->b;
    *index       = NONE;
    c->ncmds++;
    if (c->source == NONE) return true;
    uint32_t to  = cmd_text_end(c, cmd);
    uint32_t len = to - cmd->start;
    if (len > UINT16_MAX) len = UINT16_MAX;
    uint32_t text  = cmd->start;
    uint8_t  flags = (uint8_t)(dgxt_comp_direct(c) ? DGXT_CMD_DIRECT : 0);
    if (c->line_fixed != NONE) {
        /* a text that is no part of the source: the text of the command is kept as a string of its own */
        uint16_t k;
        if (!text_const(c, c->p.src + cmd->start, len, &k)) return false;
        text  = k;
        flags = DGXT_CMD_TEXT;
    }
    *index = b->cmds.len;
    return PUSH(c, b->cmds, dgxt_cmdmap_t, ((dgxt_cmdmap_t){(uint16_t)b->code.len, (uint16_t)b->code.len, text, (uint16_t)len, flags, 0}));
}

/* the command of number index ends here */
static bool cmd_end(dgxt_comp_t *c, uint32_t index)
{
    builder_t *b = c->b;
    if (index == NONE) return true;
    AT(b->cmds, dgxt_cmdmap_t, index).end = (uint16_t)b->code.len;
    return PUSH(c, b->done, uint32_t, index);
}

/*
 * Whether a command follows in src[pos, end). One that does not parse
 * counts: its error is reported when it is compiled, after those of the
 * commands before it.
 */
static bool followed(dgxt_comp_t *c, uint32_t pos, uint32_t end, uint32_t depth, bool *more)
{
    uint32_t            nw = c->p.nwords, np = c->p.nparts;
    dgxt_cmd_t          cmd;
    dgxt_parse_status_t st;
    while ((st = dgxt_parse_command(&c->p, pos, end, depth, &cmd)) == DGXT_PARSE_FULL)
        if (!parse_room(c)) return false;
    *more       = st == DGXT_PARSE_ERROR || cmd.nwords;
    c->p.nwords = nw;
    c->p.nparts = np;
    return true;
}

/*
 * Compiles the commands of src[pos, end), leaving the result of the last,
 * or the empty string; with discard, leaving nothing. A command whose
 * result is not used, any but the last, is compiled to leave nothing when
 * it can, and its result is popped when it cannot.
 */
static bool compile_script(dgxt_comp_t *c, uint32_t pos, uint32_t end, uint32_t depth, bool discard)
{
    builder_t *b     = c->b;
    uint32_t   outer = b->cmd_pos, stop = b->cmd_stop, count = 0;
    for (;;) {
        uint32_t   nw = c->p.nwords, np = c->p.nparts, index, d = b->depth;
        dgxt_cmd_t cmd;
        bool       more = true;
        if (!parse_command(c, pos, end, depth, &cmd)) return false;
        if (!cmd.nwords) break;
        if (!discard && !followed(c, cmd.next, end, depth, &more)) return false;
        b->cmd_pos  = cmd.start;
        b->cmd_stop = cmd_text_end(c, &cmd);
        if (!depth && c->line_fixed == NONE) c->top_pos = cmd.start, c->top_stop = b->cmd_stop;
        if (!mark_line(c, cmd.start)) return false;
        dgxt_ccmd_t cc = {cmd.word, cmd.nwords, depth, 0, discard || more};
        if (!cmd_begin(c, &cmd, &index) || !compile_command(c, &cc) || !cmd_end(c, index)) return false;
        if (cc.discard && b->depth != d) {
            if (b->depth != d + 1) return internal(c, "a command left more than its result");
            /* a command that ended the path, as break does, has nothing to pop */
            if (!b->reachable) set_depth(b, d);
            else if (!dgxt_comp_pop(c)) return false;
        }
        c->p.nwords = nw;
        c->p.nparts = np;
        pos         = cmd.next;
        count++;
    }
    if (!count && !discard && !dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY)) return false;
    b->cmd_pos  = outer;
    b->cmd_stop = stop;
    return outer == NONE || mark_line(c, outer);
}

/* ---- Procedures and structs of other modules ---------------------------- */

/*
 * The procedure of a module given that a name calls, or NULL: none of the
 * files defines the name, and it is no command in C, either of which hides
 * the procedure.
 */
static const ext_t *ext_proc(const dgxt_comp_t *c, uint32_t s)
{
    const str_t *t = &AT(c->strs, str_t, s);
    if (t->proc || t->strct || t->ext == NONE || AT(c->exts, ext_t, t->ext).proc == NONE) return NULL;
    return dgxt_comp_c_named(c, t->bytes, t->len, NULL) ? NULL : &AT(c->exts, ext_t, t->ext);
}

/* whether the name is that of a procedure of a module given, or of a struct */
static bool ext_is(const dgxt_comp_t *c, uint32_t s, bool proc)
{
    uint32_t e = AT(c->strs, str_t, s).ext;
    return e != NONE && (AT(c->exts, ext_t, e).proc != NONE) == proc;
}

/* a name of a module given, which hides the name of a module given before it */
static bool add_ext(dgxt_comp_t *c, const dgxt_ustr_t *name, const dgxt_unit_t *u, uint32_t proc)
{
    uint32_t s, e = c->exts.len;
    if (!intern(c, dgxt_ustr_bytes(name), name->len, &s) || !PUSH(c, c->exts, ext_t, ((ext_t){u, proc}))) return false;
    AT(c->strs, str_t, s).ext = e;
    return true;
}

/* the procedures and the structs of the modules given; a struct is found by the instruction that declares it */
static bool add_units(dgxt_comp_t *c)
{
    for (uint32_t m = 0; m < c->opts.nunits; m++) {
        const dgxt_unit_t *u = c->opts.units[m];
        /* a procedure without a name is one no other module calls, and so is a method */
        for (uint32_t i = 0; i < u->head->nprocs; i++)
            if (dgxt_unit_proc(u, i)->name != DGXT_NONE16 && !dgxt_unit_method(u, i) &&
                !add_ext(c, dgxt_unit_str(u, dgxt_unit_proc(u, i)->name), u, i))
                return false;
        for (uint32_t bi = 0; bi < u->head->nblocks; bi++) {
            const uint8_t *code = dgxt_unit_code(u, bi);
            uint32_t       size = u->blocks[bi].size;
            dgxt_insn_t    in;
            for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len)
                if (in.op == DGXT_I_STRUCT && !add_ext(c, dgxt_ulist_item(dgxt_unit_list(u, in.a), 0), u, NONE)) return false;
        }
    }
    return true;
}

/* ---- Procedures --------------------------------------------------------- */

/* a parameter's name: one Tcl takes as a simple name */
static bool check_param(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos)
{
    if (has_namespace(name, len)) return fail_quoting(c, pos, "formal parameter \"", name, len, "\" is not a simple name");
    if (field_at(name, len)) return fail_quoting(c, pos, "formal parameter \"", name, len, "\" is an array element");
    if (self_method(c) && !c->survey) {
        const cclass_t *k = &AT(c->classes, cclass_t, AT(c->cdefs, cdef_t, c->mdef).cls);
        for (uint32_t i = 0; i < k->nvars; i++) {
            const str_t *t = &AT(c->strs, str_t, AT(c->cvars, cvar_t, k->vars + i).name);
            if (t->len == len && !memcmp(t->bytes, name, len))
                return fail_quoting(c, pos, "formal parameter \"", name, len, "\" is a variable of the class");
        }
    }
    uint32_t number;
    uint8_t  form = var_form(c, name, len, false, &number);
    /* a parameter takes the place of a member of an enum of the descriptions */
    if (form == DGXT_CFORM_CONST && AT(c->cconsts, cconst_t, number).member) return true;
    return !form || member_refuse(c, pos, "formal parameter ", name, len, form, "");
}

/*
 * Whether code writes one of the first nparams locals, a parameter, by
 * its slot: then a call keeps copies of the parameters for info level
 * (DGXT_PROC_KEEP). A write by a name known only when the code runs is
 * seen by the executor, which keeps them then.
 */
static bool writes_params(const uint8_t *code, uint32_t size, uint32_t nparams)
{
    dgxt_insn_t in;
    for (uint32_t pc = 0; pc < size && dgxt_insn_decode(code, size, pc, &in); pc += in.len) {
        uint32_t op = in.op;
        if (op == DGXT_I_STORE_L_VOID || op == DGXT_I_INCR_L_VOID || op == DGXT_I_INCR_L_K || op == DGXT_I_LSET_L) {
            if (code[pc + 1] < nparams) return true;
            continue;
        }
        if (op < DGXT_I_VAR || op >= DGXT_I_VAR_END) continue;
        uint32_t vop = (op - DGXT_I_VAR) / DGXT_FORMS, form = (op - DGXT_I_VAR) % DGXT_FORMS;
        bool     write = vop == DGXT_VAR_STORE || vop == DGXT_VAR_INCR || vop == DGXT_VAR_APPEND || vop == DGXT_VAR_LAPPEND || vop == DGXT_VAR_UNSET;
        if (write && (form == DGXT_FORM_L || form == DGXT_FORM_LE) && in.a < nparams) return true;
    }
    return false;
}

/*
 * The procedure of command cmd, its parameters params, words 1 and 2 the
 * name and the parameters, word body its body: of name s, a text of the
 * pool; a method of definition mdef, or NONE for a procedure. Its number
 * in *index.
 */
static bool proc_body(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t s, const char *params, size_t plen, uint32_t body, uint32_t mdef,
                      uint32_t *index)
{
    uint32_t pos = dgxt_comp_pos(c, cmd, body > 1 ? 1 : 0), ppos = dgxt_comp_pos(c, cmd, body - 1), list, block, from, to;
    if (!compilable(c, cmd->word + body)) return not_braced(c, cmd, body, "body");
    if (!source_of(c, cmd->word + body, &from, &to)) from = dgxt_comp_pos(c, cmd, body);
    if (!dgxt_comp_split(c, params, plen, ppos, &list)) return false;
    /* a method of a class of objects takes its object first, a parameter without a name */
    uint32_t self    = mdef != NONE && AT(c->classes, cclass_t, AT(c->cdefs, cdef_t, mdef).cls).objects;
    uint32_t nparams = dgxt_comp_split_count(c, list) + self;
    if (nparams > DGXT_MAX_LOCALS) return dgxt_comp_fail(c, ppos, "too many local variables in a procedure (more than 255)", NULL);
    if (c->procs.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, pos, "too many procedures in a module (more than 65535)", NULL);

    /* parameters: name, or {name default} */
    uint32_t first = c->defaults.len;
    uint8_t  flags = 0;
    if (!vec_room(c, &c->defaults, sizeof(uint16_t), nparams)) return false;
    c->defaults.len += nparams;
    if (self) AT(c->defaults, uint16_t, first) = DGXT_NONE16;
    for (uint32_t i = self; i < nparams; i++) {
        size_t      slen, nlen;
        const char *spec = dgxt_comp_split_item(c, list, i - self, &slen);
        uint32_t    one;
        if (!dgxt_comp_split(c, spec, slen, ppos, &one)) return false;
        uint32_t    fields = dgxt_comp_split_count(c, one);
        const char *pname  = fields ? dgxt_comp_split_item(c, one, 0, &nlen) : NULL;
        if (!fields || !nlen) return dgxt_comp_fail(c, ppos, "argument with no name", NULL);
        if (fields > 2) return fail_quoting(c, ppos, "too many fields in argument specifier \"", spec, slen, "\"");
        if (!check_param(c, pname, nlen, ppos)) return false;
        uint16_t k    = DGXT_NONE16;
        bool     args = i == nparams - 1 && nlen == 4 && !memcmp(pname, "args", 4);
        if (args) flags = DGXT_PROC_ARGS;
        /* args takes the words left over, none being the empty list: a default value of it is never used, as in Tcl */
        if (fields == 2 && !args) {
            size_t      dlen;
            const char *def = dgxt_comp_split_item(c, one, 1, &dlen);
            if (!text_const(c, def, dlen, &k)) return false;
        }
        AT(c->defaults, uint16_t, first + i) = k;
    }

    if (!new_block(c, &block) || !builder_begin(c, block, DGXT_BLOCK_PROC, from)) return false;
    c->b->nparams = (uint8_t)nparams;
    if (self && !PUSH(c, c->b->locals, uint32_t, NONE)) return false;
    for (uint32_t i = self; i < nparams; i++) {
        size_t      slen, nlen;
        const char *spec = dgxt_comp_split_item(c, list, i - self, &slen);
        uint32_t    one, p;
        if (!dgxt_comp_split(c, spec, slen, ppos, &one)) return false;
        const char *pname = dgxt_comp_split_item(c, one, 0, &nlen);
        /* a parameter is a local of its own even when another has its name, as in Tcl */
        if (!intern(c, pname, nlen, &p) || !PUSH(c, c->b->locals, uint32_t, p)) return false;
    }
    /* the variables its class declares, locals that stand for those of the object */
    for (uint32_t i = 0; self && i < AT(c->classes, cclass_t, AT(c->cdefs, cdef_t, mdef).cls).nvars; i++) {
        const cvar_t *v    = &AT(c->cvars, cvar_t, AT(c->classes, cclass_t, AT(c->cdefs, cdef_t, mdef).cls).vars + i);
        uint32_t      slot = c->b->locals.len, number = v->number;
        if (slot >= DGXT_MAX_LOCALS) return dgxt_comp_fail(c, ppos, "too many local variables in a procedure (more than 255)", NULL);
        if (!PUSH(c, c->b->locals, uint32_t, v->name) || !dgxt_comp_emit8_8(c, DGXT_I_OBJVAR, (uint8_t)slot, (uint8_t)number)) return false;
    }
    bool raw;
    if (!compile_word_as(c, cmd->word + body, cmd->depth + 1, AS_SCRIPT, NONE, &raw) || !dgxt_comp_emit(c, DGXT_I_DONE)) return false;
    if (nparams && (c->b->writes || writes_params(c->b->code.data, c->b->code.len, nparams))) flags |= DGXT_PROC_KEEP;
    if (c->opts.bodies && c->line_fixed == NONE && source_of(c, cmd->word + body, &from, &to))
        c->opts.bodies(c->opts.bodies_arg, block, c->file, from, to, c->b->finds);
    if (!builder_end(c, s)) return false;

    *index = c->procs.len;
    return PUSH(c, c->procs, cproc_t, ((cproc_t){s, block, first, (uint8_t)nparams, flags, false, mdef}));
}

bool dgxt_comp_proc(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *name, size_t len, const char *params, size_t plen, uint32_t body)
{
    uint32_t pos = dgxt_comp_pos(c, cmd, 1), s, index;
    if (len >= 2 && name[0] == ':' && name[1] == ':')
        while (len && *name == ':')
            name++, len--;
    if (has_namespace(name, len)) return dgxt_comp_fail(c, pos, "namespaces are not supported", NULL);
    if (len && *name == '&') return fail_quoting(c, pos, "\"", name, len, DGXT_REF_NAME_TEXT);
    if (len && *name == '.') return fail_quoting(c, pos, "\"", name, len, DGXT_PATH_NAME_TEXT);
    if (dgxt_core_find(name, len) >= 0) return fail_quoting(c, pos, "\"", name, len, "\" is a core command and cannot be redefined");
    if (dgxt_comp_c_named(c, name, len, NULL)) return fail_quoting(c, pos, "\"", name, len, "\" is a command in C and cannot be redefined");
    if (c->opts.cmds && dgxt_tcmd_decl(c->opts.cmds, name, len))
        return fail_quoting(c, pos, "\"", name, len, "\" is a declaration and cannot be redefined as a procedure");
    if (class_of_text(c, name, len) != NONE) return fail_quoting(c, pos, "\"", name, len, "\" is a class and cannot be redefined as a procedure");
    const dgx_tcl_class_t *oc = class_named(c, name, len);
    if (oc && oc->ctor) return fail_quoting(c, pos, "\"", name, len, "\" is a class and cannot be redefined as a procedure");
    if (object_decl(c, name, len)) return fail_quoting(c, pos, "\"", name, len, "\" is an object and cannot be redefined as a procedure");
    if (!intern(c, name, len, &s)) return false;
    if (AT(c->strs, str_t, s).strct || ext_is(c, s, false))
        return fail_quoting(c, pos, "\"", name, len, "\" is a struct and cannot be redefined as a procedure");
    /* a procedure defined in a method is no method: the variables of the class are no variables of it */
    uint32_t mdef = c->mdef, sight = c->sight;
    c->mdef = c->sight = NONE;
    bool ok            = proc_body(c, cmd, s, params, plen, body, NONE, &index);
    c->mdef            = mdef;
    c->sight           = sight;
    if (!ok) return false;
    AT(c->strs, str_t, s).proc = true;
    return dgxt_comp_emit16(c, DGXT_I_PROC, (uint16_t)index) && dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
}

/*
 * rename oldName newName, a call of the core command: an old name written
 * as it is that names a command of the core, in C, a struct, a class or the
 * path of an instance is no procedure, and stops the build; a new name
 * written as it is is checked as that of proc, and is a command of the
 * module, which a call may name. An old name known only when it runs may
 * be that of any procedure: every procedure keeps its name.
 */
bool dgxt_compile_rename(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *name, *written;
    size_t      len, wlen;
    uint32_t    pos = dgxt_comp_pos(c, cmd, 1), s;
    if (!dgxt_comp_const(c, cmd, 1, &written, &wlen)) {
        if (c->failed) return false;
        dgxt_comp_all_names(c);
    } else {
        name = written, len = wlen;
        if (len >= 2 && name[0] == ':' && name[1] == ':')
            while (len && *name == ':')
                name++, len--;
        if (has_namespace(name, len)) return dgxt_comp_fail(c, pos, "namespaces are not supported", NULL);
        if (!intern(c, name, len, &s)) return false;
        if ((len && *name == '.') || dgxt_core_find(name, len) >= 0 || dgxt_comp_c_named(c, name, len, NULL) || class_named(c, name, len) ||
            AT(c->strs, str_t, s).strct || ext_is(c, s, false))
            return fail_quoting(c, pos, "can't rename \"", written, wlen, "\": only procedures can be renamed");
    }
    pos = dgxt_comp_pos(c, cmd, 2);
    if (!dgxt_comp_const(c, cmd, 2, &name, &len)) {
        if (c->failed) return false;
    } else if (len) {
        if (len >= 2 && name[0] == ':' && name[1] == ':')
            while (len && *name == ':')
                name++, len--;
        if (has_namespace(name, len)) return dgxt_comp_fail(c, pos, "namespaces are not supported", NULL);
        if (len && *name == '&') return fail_quoting(c, pos, "\"", name, len, DGXT_REF_NAME_TEXT);
        if (len && *name == '.') return fail_quoting(c, pos, "\"", name, len, DGXT_PATH_NAME_TEXT);
        if (!intern(c, name, len, &s)) return false;
        AT(c->strs, str_t, s).renamed = true;
    }
    return dgxt_comp_invoke_core(c, cmd);
}

/* ---- Scripts run later -------------------------------------------------- */

/* white space, as concat trims it */
static bool concat_space(char ch)
{
    return ch == ' ' || (ch >= '\t' && ch <= '\r');
}

/* a word trimmed as concat trims it: white space at both ends, but for one a backslash before it keeps; its start and *len */
static const char *concat_trimmed(const char *text, size_t *len)
{
    size_t n = *len, end;
    while (n && concat_space(*text))
        text++, n--;
    for (end = n; end && concat_space(text[end - 1]); end--) {
    }
    if (end && end < n && text[end - 1] == '\\') end++;
    *len = end;
    return text;
}

bool dgxt_comp_script_block(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t from, uint32_t to)
{
    const char *text;
    size_t      len;
    uint32_t    s, block, a, b, pos = dgxt_comp_pos(c, cmd, from);
    uint16_t    t;
    bool        one = to - from == 1, raw;
    if (one) {
        if (!dgxt_comp_const(c, cmd, from, &text, &len)) return c->failed ? false : internal(c, "script not constant");
    } else {
        /* the values of the words joined as concat joins them, the text after runs */
        size_t total = 0;
        for (uint32_t i = from; i < to; i++) {
            if (!dgxt_comp_const(c, cmd, i, &text, &len)) return c->failed ? false : internal(c, "script not constant");
            concat_trimmed(text, &len);
            total += len + 1;
        }
        /* kept with the texts of the compiler, as reading a word takes the scratch space */
        char *out = keep(c, total + 1);
        if (!out) return false;
        size_t at = 0;
        for (uint32_t i = from; i < to; i++) {
            dgxt_comp_const(c, cmd, i, &text, &len);
            const char *word = concat_trimmed(text, &len);
            if (!len) continue;
            if (at) out[at++] = ' ';
            memcpy(out + at, word, len);
            at += len;
        }
        text = out;
        len  = at;
    }
    if (!intern(c, text, len, &s)) return false;
    uint32_t k = AT(c->strs, str_t, s).script;
    if (k == NONE) {
        /* a block of its own, at the global level, whose lines are those of the words; in a method no code of it, as in TclOO */
        uint32_t start = one && source_of(c, cmd->word + from, &a, &b) ? a : pos, mdef = c->mdef, sight = c->sight;
        if (!new_block(c, &block) || !builder_begin(c, block, DGXT_BLOCK_SCRIPT, start)) return false;
        c->mdef = c->sight = NONE;
        uint32_t phrases   = c->pwritten;
        bool     ok        = one ? compile_word_as(c, cmd->word + from, cmd->depth + 1, AS_SCRIPT, NONE, &raw)
                                 : compile_text(c, AT(c->strs, str_t, s).bytes, len, pos, cmd->depth + 1, AS_SCRIPT, NONE, &raw);
        c->mdef            = mdef;
        c->sight           = sight;
        if (!ok || !dgxt_comp_emit(c, DGXT_I_DONE) || !builder_end(c, NONE) || !new_const(c, DGXT_CONST_CODE, block, &k)) return false;
        /* a script with phrases is that of its class alone: the same text elsewhere is compiled again */
        if (c->pwritten == phrases) AT(c->strs, str_t, s).script = k;
    }
    return dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, (uint16_t)k) && str_const(c, s, &t) && dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, t);
}

/*
 * eval arg ?arg ...?: words with no substitution are compiled in place, one
 * word as a script in braces is, several joined as concat joins them; Tcl
 * compiles them when eval runs, so a syntax error in them is an error of
 * the module here, of eval there. A word from a substitution makes it a
 * call, whose text is compiled when it runs, unless it is a list with no
 * text of its own, which runs as one command (code.h, INVOKE_DYN).
 */
bool dgxt_compile_eval(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *text;
    size_t      len, total = 0, at = 0;
    bool        raw;
    for (uint32_t i = 1; i < cmd->nwords; i++)
        if (!compilable(c, cmd->word + i)) {
            /* eval runs then, by its function in a build that keeps only what is called; the commands of its text are known only then */
            dgxt_comp_by_name(c, "eval", 4, NULL, 0, dgxt_comp_pos(c, cmd, 0));
            dgxt_comp_by_name(c, NULL, 0, NULL, 0, dgxt_comp_pos(c, cmd, i));
            if (cmd->nwords == 2 && !word_at(c, cmd->word + 1)->expand) return dgxt_comp_invoke_dyn(c, cmd);
            dgxt_comp_finds_vars(c);
            /* several words joined by concat first, which a build that keeps only the commands its modules call keeps so */
            dgxt_ccmd_t words = *cmd;
            words.core        = DGXT_CORE_CONCAT;
            words.discard     = false;
            return dgxt_comp_push_string(c, "eval", 4) && dgxt_comp_invoke_core(c, &words) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, 2);
        }
    /*
     * An error in the script tells of the body of eval, as Tcl tells of it;
     * with the text kept it is then said to be at an instruction of eval
     * itself, after the script, which the chain quotes.
     */
    bool     own = c->source != NONE, discard = cmd->discard && !own, ok;
    uint32_t depth = dgxt_comp_depth(c), start = dgxt_comp_here(c), at_eval = DGXT_COMP_NO_LABEL, end;
    builder_t *b = c->b;
    if (cmd->nwords == 2) {
        b->evals++;
        ok = dgxt_comp_script(c, cmd, 1, "script", discard);
    } else {
        for (uint32_t i = 1; i < cmd->nwords; i++) {
            if (!dgxt_comp_const(c, cmd, i, &text, &len)) return false;
            concat_trimmed(text, &len);
            total += len + 1;
        }
        /* kept with the texts of the compiler, as reading a word takes the scratch space */
        char *out = keep(c, total + 1);
        if (!out) return false;
        for (uint32_t i = 1; i < cmd->nwords; i++) {
            dgxt_comp_const(c, cmd, i, &text, &len);
            const char *word = concat_trimmed(text, &len);
            if (!len) continue;
            if (at) out[at++] = ' ';
            memcpy(out + at, word, len);
            at += len;
        }
        b->evals++;
        ok = compile_text(c, out, at, dgxt_comp_pos(c, cmd, 1), cmd->depth + 1, discard ? AS_VOID : AS_SCRIPT, NONE, &raw);
    }
    b->evals--;
    end = dgxt_comp_here(c);
    if (ok && own) {
        ok = dgxt_comp_label(c, &at_eval) && dgxt_comp_bind(c, at_eval) &&
             (cmd->discard ? dgxt_comp_emit(c, DGXT_I_POP) : dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY) && dgxt_comp_emit(c, DGXT_I_POP));
    }
    return ok && dgxt_comp_info_range(c, start, end, at_eval, depth, dgxt_comp_pos(c, cmd, 1), DGXT_INFO_EVAL);
}

/*
 * uplevel ?level? arg ?arg ...?: a call of the command by its name, whose
 * function finds the frame of the level and runs the script in it (code.h,
 * INVOKE_DYN). With the first word written as it is, the level is known
 * here, read as Tcl reads it: the call is then given the level, 1 when the
 * word is none, and one word of a script. Words of a script with no
 * substitution become that word as a body of their own, one word as a
 * script in braces is, several joined as concat joins them, compiled to
 * find its variables by their names in whatever frame the level turns out
 * to be (DGXT_BLOCK_NAMED): Tcl compiles them when uplevel runs, so a
 * syntax error in them is an error of the module here. A word of the
 * script from a substitution leaves the script to the call, which runs a
 * list with no text of its own as one command and compiles any other text
 * then. A first word from a substitution, or a word after {*}, leaves the
 * level to the call too.
 */
bool dgxt_compile_uplevel(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const char *text;
    size_t      len, total = 0, at = 0;
    uint32_t    pos = dgxt_comp_pos(c, cmd, 0), n = cmd->nwords, from = 1, block, k, a, b;
    int32_t     up;
    bool        raw;
    /* by its function, which a build that keeps only the commands its scripts call keeps so */
    dgxt_comp_by_name(c, "uplevel", 7, NULL, 0, pos);
    bool known = !expands(c, cmd) && dgxt_comp_const(c, cmd, 1, &text, &len);
    if (c->failed) return false;
    dgxt_level_t level = known ? dgxt_level_read(text, len, &up) : DGXT_LEVEL_BAD;
    if (level == DGXT_LEVEL_UP || level == DGXT_LEVEL_ABSOLUTE) from = 2;
    if (level == DGXT_LEVEL_BAD || from == n) {
        /* the level and the script when it runs, or the error of a level that is none, or of a level with no script */
        if (!known) dgxt_comp_by_name(c, NULL, 0, NULL, 0, dgxt_comp_pos(c, cmd, 1));
        /* several words of a script are joined by concat then, and a word after {*} may be several */
        if (!known && (n > 2 || expands(c, cmd))) dgxt_comp_by_name(c, "concat", 6, NULL, 0, pos);
        return dgxt_comp_invoke_dyn(c, cmd);
    }
    bool written = true;
    for (uint32_t i = from; i < n; i++)
        if (!compilable(c, cmd->word + i)) {
            /* the commands of the script are known only when it runs */
            if (written) dgxt_comp_by_name(c, NULL, 0, NULL, 0, dgxt_comp_pos(c, cmd, i));
            written = false;
        }
    if (written) {
        /* the body, before the words of the call: its lines are those of its words */
        uint32_t start = n - from == 1 && source_of(c, cmd->word + from, &a, &b) ? a : dgxt_comp_pos(c, cmd, from);
        bool     ok;
        if (n - from > 1) {
            for (uint32_t i = from; i < n; i++) {
                if (!dgxt_comp_const(c, cmd, i, &text, &len)) return false;
                concat_trimmed(text, &len);
                total += len + 1;
            }
        }
        /* kept with the texts of the compiler, as reading a word takes the scratch space */
        char *out = total ? keep(c, total + 1) : NULL;
        if (total && !out) return false;
        for (uint32_t i = from; out && i < n; i++) {
            dgxt_comp_const(c, cmd, i, &text, &len);
            const char *word = concat_trimmed(text, &len);
            if (!len) continue;
            if (at) out[at++] = ' ';
            memcpy(out + at, word, len);
            at += len;
        }
        if (!new_block(c, &block) || !builder_begin(c, block, DGXT_BLOCK_BODY, start)) return false;
        c->b->named = true;
        if (out) ok = compile_text(c, out, at, dgxt_comp_pos(c, cmd, from), cmd->depth + 1, AS_SCRIPT, NONE, &raw);
        else ok = compile_word_as(c, cmd->word + from, cmd->depth + 1, AS_SCRIPT, NONE, &raw);
        if (!ok || !dgxt_comp_emit(c, DGXT_I_DONE) || !builder_end(c, NONE) || !new_const(c, DGXT_CONST_CODE, block, &k)) return false;
    }
    /* the name, the level, 1 for a first word that is none, and the script as one word */
    if (!dgxt_comp_push_string(c, "uplevel", 7)) return false;
    if (from == 2 ? !push_word(c, cmd->word + 1, cmd->depth, false) : !dgxt_comp_push_text(c, "1", 1)) return false;
    if (written) return dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, (uint16_t)k) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, 3);
    if (n - from == 1) return push_word(c, cmd->word + from, cmd->depth, false) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, 3);
    /* several words joined by concat, which a build that keeps only the commands its modules call keeps so */
    dgxt_ccmd_t words = {cmd->word + from - 1, n - from + 1, cmd->depth, DGXT_CORE_CONCAT, false};
    return dgxt_comp_invoke_core(c, &words) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, 3);
}

/* ---- Commands in C ------------------------------------------------------ */

dgxt_mem_t *dgxt_comp_mem(const dgxt_comp_t *c)
{
    return c->m;
}

uint32_t dgxt_comp_here_pos(const dgxt_comp_t *c)
{
    return here_pos(c);
}

bool dgxt_comp_code_block(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, dgxt_block_kind_t kind, const char *what)
{
    uint32_t a, b, block, k;
    bool     raw = false;
    if (!compilable(c, cmd->word + i)) {
        const char *name;
        dgxt_comp_quote(c, cmd, 0, &name);
        return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, i), what, " of \"", name ? name : "", "\" must be in braces or have no substitution", NULL);
    }
    /* a script runs later at the global level, a block of its own as that of after is; its text is not wanted */
    if (kind == DGXT_BLOCK_SCRIPT) return dgxt_comp_script_block(c, cmd, i, i + 1) && dgxt_comp_pop(c);
    builder_t *owner = frame_builder(c);
    uint32_t   start = source_of(c, cmd->word + i, &a, &b) ? a : dgxt_comp_pos(c, cmd, i);
    if (!new_block(c, &block) || !builder_begin(c, block, kind, start)) return false;
    bool ok = compile_word_as(c, cmd->word + i, cmd->depth + 1, kind == DGXT_BLOCK_BODY ? AS_SCRIPT : AS_EXPR, NONE, &raw) &&
              (!raw || dgxt_comp_emit(c, DGXT_I_TRY_NUM)) && dgxt_comp_emit(c, DGXT_I_DONE);
    /* a body that writes a parameter of its procedure by its slot makes the calls of it keep their words, as the procedure's own code does */
    if (ok && owner->kind == DGXT_BLOCK_PROC && owner->nparams && writes_params(c->b->code.data, c->b->code.len, owner->nparams)) owner->writes = true;
    if (!ok || !builder_end(c, NONE)) return false;
    AT(c->blocks, cblock_t, block).parent = owner->kind == DGXT_BLOCK_PROC ? owner->block : NONE;
    return new_const(c, DGXT_CONST_CODE, block, &k) && dgxt_comp_emit16(c, DGXT_I_PUSH_CONST, (uint16_t)k);
}

/*
 * The name of a command in C, its name and its subcommand, which the
 * module keeps with the signature of the description; of a subcommand of
 * a class, the class and the subcommand, a name of its own kind, and of
 * the constructor of a class, the class alone.
 */
static bool c_name(dgxt_comp_t *c, const dgx_tcl_command_t *d, uint16_t *name)
{
    size_t nl = strlen(d->name), sl = d->sub ? strlen(d->sub) : 0;
    c->scratch.len = 0;
    if (!vec_room(c, &c->scratch, 1, nl + sl + 2)) return false;
    char *text = c->scratch.data;
    memcpy(text, d->name, nl);
    if (sl) {
        text[nl] = ' ';
        memcpy(text + nl + 1, d->sub, sl);
    }
    /* the constructor of a class of objects is a member of the class named by the class alone */
    bool method = d->nwords && (d->words[0].kind == DGX_TCL_SELF || (d->words[0].kind == DGX_TCL_NEW && d->words[0].cls->ctor == d));
    if (!dgxt_comp_name(c, text, nl + (sl ? sl + 1 : 0), method ? DGXT_NAME_METHOD : DGXT_NAME_COMMAND, name)) return false;
    AT(c->names, cname_t, *name).sig = d->sig;
    return true;
}

/* room on the stack for more values above it, which a call of a command in C takes without pushing them */
static bool stack_room(dgxt_comp_t *c, uint32_t more)
{
    builder_t *b = c->b;
    if (b->depth + more > b->max) b->max = b->depth + more;
    return b->max <= DGXT_MAX_STACK || dgxt_comp_fail(c, here_pos(c), "stack of a block deeper than 65520 values", NULL);
}

bool dgxt_comp_invoke_c(dgxt_comp_t *c, const dgx_tcl_command_t *d, uint8_t n, const char *shape)
{
    uint16_t name, k = 0;
    if (!c_name(c, d, &name)) return false;
    /* room above the words for the frame the command gets when it asks for something; a name numbered below 256 in a byte */
    if (!shape && name < 256) {
        uint8_t bytes[] = {DGXT_I_INVOKE_C8, (uint8_t)name, n};
        return stack_room(c, DGXT_NATIVE_CELLS) && put(c, bytes, sizeof bytes, NONE);
    }
    if (!shape) return stack_room(c, DGXT_NATIVE_CELLS) && dgxt_comp_emit16_8(c, DGXT_I_INVOKE_C, name, n);
    if (!text_const(c, shape, n, &k)) return false;
    uint8_t bytes[] = {DGXT_I_INVOKE_C_X, (uint8_t)name, (uint8_t)(name >> 8), n, (uint8_t)k, (uint8_t)(k >> 8)};
    return put(c, bytes, sizeof bytes, NONE);
}

bool dgxt_comp_invoke_c_k(dgxt_comp_t *c, const dgx_tcl_command_t *d, uint8_t n, const dgxt_ucell_t *cells, uint32_t count)
{
    uint16_t name, k;
    if (!c_name(c, d, &name) || !cells_const(c, cells, count, &k)) return false;
    /* the cells lie on the stack above the words when the command asks for something, and on a computer always, the frame above them */
    if (!stack_room(c, count + DGXT_NATIVE_CELLS)) return false;
    if (name < 256) {
        uint8_t bytes[] = {DGXT_I_INVOKE_C_K8, (uint8_t)name, n, (uint8_t)k, (uint8_t)(k >> 8)};
        return put(c, bytes, sizeof bytes, NONE);
    }
    uint8_t bytes[] = {DGXT_I_INVOKE_C_K, (uint8_t)name, (uint8_t)(name >> 8), n, (uint8_t)k, (uint8_t)(k >> 8)};
    return put(c, bytes, sizeof bytes, NONE);
}

/* the words a procedure takes, as compiled: at least *min, at most *max, UINT32_MAX for any number */
static void proc_words(const dgxt_comp_t *c, const cproc_t *p, uint32_t *min, uint32_t *max)
{
    bool args = p->flags & DGXT_PROC_ARGS;
    *min      = 0;
    for (uint32_t i = 0; i + args < p->nparams; i++)
        if (AT(c->defaults, uint16_t, p->defaults + i) == DGXT_NONE16) *min = i + 1;
    *max = args ? UINT32_MAX : p->nparams;
}

/* a parameter in the error wrong # args: " a", " ?b?", or " ?arg ...?" for args */
static void param_usage(dgxt_comp_t *c, const char *name, size_t len, bool opt, bool rest)
{
    err_put(c, rest ? " ?arg ...?" : opt ? " ?" : " ", rest ? 10 : opt ? 2 : 1);
    if (rest) return;
    err_put(c, name, len);
    if (opt) err_put(c, "?", 1);
}

/* wrong # args: should be "f a ?b? ?arg ...?" of a procedure compiled, as the executor gives it */
static void proc_usage(dgxt_comp_t *c, const cproc_t *p, const str_t *name)
{
    const cblock_t *b    = &AT(c->blocks, cblock_t, p->block);
    bool            args = p->flags & DGXT_PROC_ARGS;
    err_put(c, "wrong # args: should be \"", 25);
    err_put(c, name->bytes, name->len);
    for (uint32_t i = 0; i < p->nparams; i++) {
        uint32_t     k  = AT(b->locals, uint16_t, i);
        const str_t *pn = &AT(c->strs, str_t, AT(c->consts, konst_t, k).ref);
        param_usage(c, pn->bytes, pn->len, AT(c->defaults, uint16_t, p->defaults + i) != DGXT_NONE16, args && i + 1 == p->nparams);
    }
    err_put(c, "\"", 1);
}

/* the same of a procedure of a module given */
static void ext_usage(dgxt_comp_t *c, const ext_t *e, const str_t *name)
{
    const dgxt_block_t *p        = dgxt_unit_proc(e->u, e->proc);
    const uint16_t     *names    = dgxt_block_locals(e->u, p);
    const uint16_t     *defaults = dgxt_block_defaults(e->u, p);
    err_put(c, "wrong # args: should be \"", 25);
    err_put(c, name->bytes, name->len);
    for (uint32_t i = 0; i < p->nparams; i++) {
        const dgxt_ustr_t *pn = dgxt_unit_str(e->u, names[i]);
        param_usage(c, dgxt_ustr_bytes(pn), pn->len, defaults[i] != DGXT_NONE16, (p->flags & DGXT_PROC_ARGS) && i + 1 == p->nparams);
    }
    err_put(c, "\"", 1);
}

void dgxt_comp_by_name(dgxt_comp_t *c, const char *name, size_t len, const char *sub, size_t slen, uint32_t pos)
{
    /* a name made when the module runs may be that of any procedure */
    if (!name) c->all_names = true;
    if (c->opts.by_name) c->opts.by_name(c->opts.arg, name, len, sub, slen, c->file, line_of(c, pos));
}

void dgxt_comp_all_names(dgxt_comp_t *c)
{
    c->all_names = true;
}

/*
 * A callback written as it is: a core command by its number of words, a
 * command in C by its description, as the executor lays out the words when
 * the event comes; a procedure or a command the program knows is looked at
 * when all the files are compiled.
 */
bool dgxt_comp_list_join(dgxt_comp_t *c, const char *const *items, const size_t *lens, uint32_t n, const char **text, size_t *len)
{
    size_t size = 0;
    for (uint32_t i = 0; i < n; i++)
        size += dgxt_quote_write(items[i], lens[i], dgxt_quote_scan(items[i], lens[i], !i), !i, NULL) + (i != 0);
    char *buf = dgxt_alloc(c->m, size + 1), *at = buf;
    if (!buf) return oom(c);
    for (uint32_t i = 0; i < n; i++) {
        if (i) *at++ = ' ';
        at += dgxt_quote_write(items[i], lens[i], dgxt_quote_scan(items[i], lens[i], !i), !i, at);
    }
    uint32_t s;
    bool     ok = intern(c, buf, size, &s);
    dgxt_free(c->m, buf, size + 1);
    if (!ok) return false;
    *text = AT(c->strs, str_t, s).bytes;
    *len  = size;
    return true;
}

bool dgxt_comp_callback(dgxt_comp_t *c, const char **text, size_t *len, uint32_t pos)
{
    uint32_t list, s;
    size_t   nlen;
    if (!dgxt_comp_split(c, *text, *len, pos, &list)) return false;
    uint32_t count = dgxt_comp_split_count(c, list);
    if (!count) return true;
    const char *name = dgxt_comp_split_item(c, list, 0, &nlen);
    if (nlen >= 2 && name[0] == ':' && name[1] == ':')
        while (nlen && *name == ':')
            name++, nlen--;
    if (nlen && name[0] == '.') return path_callback(c, name, nlen, list, pos, text, len);
    const decl_t *od = object_decl(c, name, nlen);
    if (od) return object_callback(c, od, name, nlen, list, pos, text, len);
    /* the words the command gets: those of the list after the name, and the value added */
    uint32_t n    = count;
    int      core = dgxt_core_find(name, nlen);
    if (core >= 0) {
        if (dgxt_core[core].flags & DGXT_CORE_COMPILED)
            return fail_quoting(c, pos, "\"", name, nlen, "\" runs only compiled and cannot be a callback");
        if (n < dgxt_core[core].min || (dgxt_core[core].max != DGXT_CORE_ANY && n > dgxt_core[core].max)) {
            char usage[DGXT_USAGE_MAX];
            dgxt_core_usage((dgxt_core_t)core, usage);
            return dgxt_comp_fail(c, pos, usage, NULL);
        }
        dgxt_comp_by_name(c, name, nlen, NULL, 0, pos);
        return true;
    }
    bool subs;
    if (dgxt_comp_c_named(c, name, nlen, &subs)) {
        const dgx_tcl_command_t *d     = NULL;
        uint32_t                 first = 1;
        size_t                   slen;
        if (!subs) d = dgxt_comp_c_find(c, name, nlen, NULL, 0);
        else {
            const char *group = "";
            size_t      skip  = 0;
            do {
                if (count <= first) return no_sub(c, name, nlen, group, skip, pos);
                const char *sub = dgxt_comp_split_item(c, list, first++, &slen);
                if (!(d = dgxt_comp_sub(c, name, nlen, group, skip, sub, slen, pos))) return false;
                group = d->sub;
            } while ((skip = dgxt_cdesc_sub_group(d->sub, skip)));
        }
        if (d) dgxt_comp_by_name(c, d->name, strlen(d->name), d->sub, d->sub ? strlen(d->sub) : 0, pos);
        return dgxt_comp_callback_words(c, d, list, first, pos, text, len);
    }
    /* a procedure, perhaps of a file compiled later, or a command the program knows: looked at when all are compiled */
    return intern(c, name, nlen, &s) && PUSH(c, c->calls, call_t, ((call_t){s, c->file, line_of(c, pos), n}));
}

/* ---- Structures --------------------------------------------------------- */

/* adds an element to the text of a list being written in the scratch space */
static bool put_element(dgxt_comp_t *c, const char *text, size_t len)
{
    bool         first = c->scratch.len == 0;
    dgxt_quote_t q     = dgxt_quote_scan(text, len, first);
    size_t       n     = dgxt_quote_write(text, len, q, first, NULL) + !first;
    if (!vec_room(c, &c->scratch, 1, n)) return false;
    char *at = (char *)c->scratch.data + c->scratch.len;
    if (!first) *at++ = ' ';
    dgxt_quote_write(text, len, q, first, at);
    c->scratch.len += (uint32_t)n;
    return true;
}

/*
 * struct name fields: the type is a list constant of the name, then the
 * name and the default value of each field, the empty string when none is
 * given; the command of the name is known to every call the files make, as
 * a procedure is.
 */
bool dgxt_comp_struct(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *name, size_t len, const char *fields, size_t flen)
{
    uint32_t pos = dgxt_comp_pos(c, cmd, 1), fpos = dgxt_comp_pos(c, cmd, 2), list, s, k;
    if (len >= 2 && name[0] == ':' && name[1] == ':')
        while (len && *name == ':')
            name++, len--;
    if (has_namespace(name, len)) return dgxt_comp_fail(c, pos, "namespaces are not supported", NULL);
    if (len && *name == '&') return fail_quoting(c, pos, "\"", name, len, DGXT_REF_NAME_TEXT);
    if (len && *name == '.') return fail_quoting(c, pos, "\"", name, len, DGXT_PATH_NAME_TEXT);
    if (dgxt_core_find(name, len) >= 0) return fail_quoting(c, pos, "\"", name, len, "\" is a core command and cannot be redefined");
    if (dgxt_comp_c_named(c, name, len, NULL)) return fail_quoting(c, pos, "\"", name, len, "\" is a command in C and cannot be redefined");
    if (!intern(c, name, len, &s)) return false;
    if (AT(c->strs, str_t, s).proc || ext_is(c, s, true))
        return fail_quoting(c, pos, "\"", name, len, "\" is a procedure and cannot be redefined as a struct");
    const dgx_tcl_class_t *oc = class_named(c, name, len);
    if (class_of_text(c, name, len) != NONE || (oc && oc->ctor))
        return fail_quoting(c, pos, "\"", name, len, "\" is a class and cannot be redefined as a struct");
    if (object_decl(c, name, len)) return fail_quoting(c, pos, "\"", name, len, "\" is an object and cannot be redefined as a struct");
    if (!dgxt_comp_split(c, fields, flen, fpos, &list)) return false;
    uint32_t n = dgxt_comp_split_count(c, list);
    if (!n) return fail_quoting(c, fpos, "struct \"", name, len, "\" has no fields");
    if (n > DGXT_MAX_FIELDS) return fail_quoting(c, fpos, "too many fields in struct \"", name, len, "\" (more than 255)");

    /* each field: name, or {name default}; the names are told apart by their texts in the pool */
    c->scratch.len = 0;
    if (!put_element(c, name, len)) return false;
    for (uint32_t i = 0; i < n; i++) {
        size_t      slen, nlen, dlen = 0;
        const char *spec = dgxt_comp_split_item(c, list, i, &slen), *def = "";
        uint32_t    one;
        if (!dgxt_comp_split(c, spec, slen, fpos, &one)) return false;
        uint32_t    words = dgxt_comp_split_count(c, one);
        const char *fname = words ? dgxt_comp_split_item(c, one, 0, &nlen) : NULL;
        if (!words || !nlen) return dgxt_comp_fail(c, fpos, "field with no name", NULL);
        if (words > 2) return fail_quoting(c, fpos, "too many words in field specifier \"", spec, slen, "\"");
        if (words == 2) def = dgxt_comp_split_item(c, one, 1, &dlen);
        for (uint32_t j = 0; j < i; j++) {
            size_t      olen;
            const char *other = dgxt_comp_split_item(c, list, j, &olen);
            uint32_t    prev;
            if (!dgxt_comp_split(c, other, olen, fpos, &prev)) return false;
            other = dgxt_comp_split_item(c, prev, 0, &olen);
            if (olen == nlen && !memcmp(other, fname, nlen)) {
                if (!err_begin(c, fpos)) return false;
                err_put(c, "duplicate field \"", 17);
                err_put(c, fname, nlen);
                err_put(c, "\" in struct \"", 14);
                err_put(c, name, len);
                err_put(c, "\"", 1);
                return false;
            }
        }
        if (!put_element(c, fname, nlen) || !put_element(c, def, dlen)) return false;
    }
    uint32_t type;
    if (!intern(c, c->scratch.data, c->scratch.len, &type) || !list_const(c, type, &k)) return false;
    if (k == NONE) return internal(c, "the type of a struct is no list");
    AT(c->strs, str_t, s).strct = true;
    return dgxt_comp_emit16(c, DGXT_I_STRUCT, (uint16_t)k) && dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY);
}

static uint32_t align(uint64_t *off, uint32_t to);
static void     at_file(dgxt_comp_t *c, uint32_t f);

/* ---- Classes ------------------------------------------------------------ */

/*
 * oo::class create and oo::define at the top level of a file define the
 * classes of TclOO 8.6 with the module: nothing of them runs. The files are
 * read for them before any is compiled, as a call of a method is compiled
 * knowing every class of the module: each class, where its base is named,
 * and its definitions in the order written. Once all are read, each class
 * gets its base, its number, its variables and its places (code.h,
 * dgxt_class_t); the methods are compiled where they are written, as
 * procedures no name defines.
 */

/* the definitions a class takes, and the error of any other */
static const char class_words[] = "superclass, variable, constructor, destructor, method, export and unexport";

/* whether a text names the command kw of TclOO, with or without the :: before it */
static bool names_oo(const char *text, size_t len, const char *kw)
{
    size_t n = strlen(kw);
    if (len >= 2 && text[0] == ':' && text[1] == ':') text += 2, len -= 2;
    return len == n && !memcmp(text, kw, n);
}

/* the class of a name, NONE for none */
static uint32_t class_find(const dgxt_comp_t *c, uint32_t name)
{
    for (uint32_t i = 0; i < c->classes.len; i++)
        if (AT(c->classes, cclass_t, i).name == name) return i;
    return NONE;
}

/* the class of a text, ::name too, NONE for none */
static uint32_t class_of_text(const dgxt_comp_t *c, const char *name, size_t len)
{
    if (len >= 2 && name[0] == ':' && name[1] == ':')
        while (len && *name == ':')
            name++, len--;
    uint32_t s = find_str(c, name, len);
    return s == NONE ? NONE : class_find(c, s);
}

static const char *pool_text(const dgxt_comp_t *c, uint32_t s)
{
    return AT(c->strs, str_t, s).bytes;
}

/* the text of word w written as it is, into the pool; false with the error "what is written as it is" when it is not */
static bool literal_word(dgxt_comp_t *c, uint32_t w, const char *what, uint32_t *s)
{
    const char *text;
    size_t      len;
    if (word_at(c, w)->expand || const_len(c, w) == DGXT_PARSE_SUBST)
        return dgxt_comp_fail(c, word_at(c, w)->start, what, " is written as it is, with no substitution", NULL);
    return const_text(c, w, &text, &len) && intern(c, text, len, s);
}

/* a simple name of a class, a method or a variable: no namespace, no element, not empty; with dash, none that begins with - */
static bool class_simple(dgxt_comp_t *c, uint32_t s, uint32_t pos, const char *what, bool dash)
{
    const str_t *t = &AT(c->strs, str_t, s);
    if (!t->len || has_namespace(t->bytes, t->len) || field_at(t->bytes, t->len) || (dash && t->bytes[0] == '-'))
        return fail_quoting(c, pos, what, t->bytes, t->len, "\" is no simple name");
    return true;
}

/* the definition of a method of a class and name, NONE for none: of the class itself */
static uint32_t own_method(const dgxt_comp_t *c, uint32_t k, uint32_t name)
{
    const cclass_t *cl = &AT(c->classes, cclass_t, k);
    for (uint32_t i = 0; i < cl->ndefs; i++) {
        const cdef_t *d = &AT(c->cdefs, cdef_t, AT(c->corder, uint32_t, cl->defs + i));
        if (d->kind == CDEF_METHOD && d->name == name) return AT(c->corder, uint32_t, cl->defs + i);
    }
    return NONE;
}

/* the method a name leads to in class k, its own or one of a base, as TclOO finds it: its definition, NONE for none */
static uint32_t class_method(const dgxt_comp_t *c, uint32_t k, uint32_t name)
{
    for (uint32_t n = 0; k != NONE && n <= c->classes.len; k = AT(c->classes, cclass_t, k).base, n++) {
        uint32_t d = own_method(c, k, name);
        if (d != NONE) return d;
    }
    return NONE;
}

/* the class in C at the top of the family of class k, which makes the objects of the family in C; NULL for none */
static const dgx_tcl_class_t *family_c(const dgxt_comp_t *c, uint32_t k)
{
    return k == NONE ? NULL : AT(c->classes, cclass_t, AT(c->classes, cclass_t, k).root).cbase;
}

/* the method in C a name leads to in class k: one of the class in C above its family, which no class from k up defines; NULL for none */
static const dgx_tcl_command_t *c_method(const dgxt_comp_t *c, uint32_t k, uint32_t name)
{
    const dgx_tcl_class_t *cb = family_c(c, k);
    if (!cb || class_method(c, k, name) != NONE) return NULL;
    const str_t *t = &AT(c->strs, str_t, name);
    return dgxt_cdesc_class_method(cb, t->bytes, t->len);
}

/* whether a name of a method is lower case, which TclOO exports */
static bool lower_case(const dgxt_comp_t *c, uint32_t name)
{
    const str_t *t = &AT(c->strs, str_t, name);
    return t->len && t->bytes[0] >= 'a' && t->bytes[0] <= 'z';
}

/*
 * Whether class k exports the method of a name, as TclOO 8.6 decides it:
 * by the last word of the nearest class, k itself or a base, that says
 * anything of the name, a method defined (exported when its name begins
 * with a lower case letter), export or unexport.
 */
static bool class_exports(const dgxt_comp_t *c, uint32_t k, uint32_t name)
{
    uint32_t from = k;
    for (uint32_t n = 0; k != NONE && n <= c->classes.len; k = AT(c->classes, cclass_t, k).base, n++) {
        const cclass_t *cl  = &AT(c->classes, cclass_t, k);
        int             say = -1;
        for (uint32_t i = 0; i < cl->ndefs; i++) {
            const cdef_t *d = &AT(c->cdefs, cdef_t, AT(c->corder, uint32_t, cl->defs + i));
            if (d->name != name || (d->kind != CDEF_METHOD && d->kind != CDEF_EXPORT && d->kind != CDEF_UNEXPORT)) continue;
            say = d->kind == CDEF_METHOD ? lower_case(c, name) : d->kind == CDEF_EXPORT;
        }
        if (say >= 0) return say;
    }
    /* a method in C is exported, as every subcommand of its class is called */
    return c_method(c, from, name) != NULL;
}

/* whether an object of class k has a method of a name that a call by its name reaches: one of the files it exports, or one in C */
static bool method_public(const dgxt_comp_t *c, uint32_t k, uint32_t name)
{
    return (class_method(c, k, name) != NONE || c_method(c, k, name)) && class_exports(c, k, name);
}

/* whether class a is class k or a class above it */
static bool class_above(const dgxt_comp_t *c, uint32_t a, uint32_t k)
{
    for (uint32_t n = 0; k != NONE && n <= c->classes.len; k = AT(c->classes, cclass_t, k).base, n++)
        if (k == a) return true;
    return false;
}

/* the place of a name of a method in the tables of the family of root, NONE for none */
static uint32_t family_slot(const dgxt_comp_t *c, uint32_t root, uint32_t name)
{
    for (uint32_t i = 0, n = 0; i < c->cslots.len; i++) {
        const cslot_t *s = &AT(c->cslots, cslot_t, i);
        if (s->root != root) continue;
        if (s->name == name) return n;
        n++;
    }
    return NONE;
}

/* the places of the family of root */
static uint32_t family_slots(const dgxt_comp_t *c, uint32_t root)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < c->cslots.len; i++)
        n += AT(c->cslots, cslot_t, i).root == root;
    return n;
}

/* a definition of class k at word w of the command at cmd, in the order written */
static bool class_def(dgxt_comp_t *c, uint32_t k, uint8_t kind, uint32_t name, uint32_t pos)
{
    return PUSH(c, c->cdefs, cdef_t, ((cdef_t){k, kind, name, c->file, pos, NONE, NONE, NONE}));
}

static bool class_compile_method(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k);
static bool class_constructor(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k);
static bool class_destructor(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k);

/* whether word w, the body of a constructor or a destructor, is the empty string written as it is */
static bool empty_body(const dgxt_comp_t *c, uint32_t w)
{
    return !word_at(c, w)->expand && const_len(c, w) == 0;
}

/*
 * One definition of class k, the command dc: read with the files, or, with
 * compile, compiled, a method and the constructor; the rest was taken when
 * the files were read.
 */
static bool class_definition(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k, bool compile)
{
    uint32_t    pos = dgxt_comp_pos(c, dc, 0), s;
    const char *kw;
    size_t      klen;
    if (word_at(c, dc->word)->expand || const_len(c, dc->word) == DGXT_PARSE_SUBST)
        return dgxt_comp_fail(c, pos, "a definition of a class is written as it is, with no substitution", NULL);
    if (!const_text(c, dc->word, &kw, &klen) || !intern(c, kw, klen, &s)) return false;
    kw = pool_text(c, s);
    if (names_oo(kw, klen, "method")) {
        if (compile) return class_compile_method(c, dc, k);
        uint32_t name;
        if (dc->nwords != 4) return dgxt_comp_fail(c, pos, "wrong # args: should be \"method name args body\"", NULL);
        if (!literal_word(c, dc->word + 1, "the name of a method", &name) || !class_simple(c, name, dgxt_comp_pos(c, dc, 1), "method: \"", false))
            return false;
        for (uint32_t i = 0; i < c->cdefs.len; i++) {
            const cdef_t *d = &AT(c->cdefs, cdef_t, i);
            if (d->cls == k && d->kind == CDEF_METHOD && d->name == name)
                return dgxt_comp_fail(c, pos, "method: class \"", pool_text(c, AT(c->classes, cclass_t, k).name), "\" defines \"", pool_text(c, name),
                                      "\" twice", NULL);
        }
        return class_def(c, k, CDEF_METHOD, name, pos);
    }
    if (names_oo(kw, klen, "constructor")) {
        /* an empty body, as TclOO takes it, deletes the constructor: the class takes that of its base */
        bool none = dc->nwords == 3 && empty_body(c, dc->word + 2);
        if (compile) return none || class_constructor(c, dc, k);
        cclass_t *cl = &AT(c->classes, cclass_t, k);
        if (dc->nwords != 3) return dgxt_comp_fail(c, pos, "wrong # args: should be \"constructor args body\"", NULL);
        if (cl->ctor_file != NONE)
            return dgxt_comp_fail(c, pos, "constructor: class \"", pool_text(c, cl->name), "\" has one constructor, defined once", NULL);
        if (none) return true;
        cl->ctor_file = c->file;
        cl->ctor_pos  = pos;
        /* arguments, which only a class of objects takes, told once the families are known */
        cl->ctor_args = word_at(c, dc->word + 1)->expand || const_len(c, dc->word + 1) ? dgxt_comp_pos(c, dc, 1) : NONE;
        uint32_t s;
        if (!intern(c, "constructor", 11, &s)) return false;
        cl->ctor_def = c->cdefs.len;
        return class_def(c, k, CDEF_CTOR, s, pos);
    }
    if (names_oo(kw, klen, "destructor")) {
        /* and of the destructor */
        bool none = dc->nwords == 2 && empty_body(c, dc->word + 1);
        if (compile) return none || class_destructor(c, dc, k);
        cclass_t *cl = &AT(c->classes, cclass_t, k);
        if (dc->nwords != 2) return dgxt_comp_fail(c, pos, "wrong # args: should be \"destructor body\"", NULL);
        if (cl->dtor_file != NONE)
            return dgxt_comp_fail(c, pos, "destructor: class \"", pool_text(c, cl->name), "\" has one destructor, defined once", NULL);
        if (none) return true;
        cl->dtor_file = c->file;
        cl->dtor_pos  = pos;
        uint32_t s;
        if (!intern(c, "destructor", 10, &s)) return false;
        cl->dtor_def = c->cdefs.len;
        return class_def(c, k, CDEF_DTOR, s, pos);
    }
    if (compile) return true;
    if (names_oo(kw, klen, "superclass")) {
        cclass_t *cl = &AT(c->classes, cclass_t, k);
        uint32_t  base;
        if (dc->nwords != 2) return dgxt_comp_fail(c, pos, "superclass: a class has one base: superclass name", NULL);
        if (!literal_word(c, dc->word + 1, "the name of a base", &base)) return false;
        const str_t *t = &AT(c->strs, str_t, base);
        if (t->len && t->bytes[0] == '-')
            return dgxt_comp_fail(c, dgxt_comp_pos(c, dc, 1), "superclass: a class has one base: superclass name", NULL);
        if (t->len >= 2 && t->bytes[0] == ':' && t->bytes[1] == ':') {
            const char *b = t->bytes;
            size_t      n = t->len;
            while (n && *b == ':')
                b++, n--;
            if (!intern(c, b, n, &base)) return false;
        }
        cl = &AT(c->classes, cclass_t, k);
        if (cl->base_name != NONE)
            return dgxt_comp_fail(c, pos, "superclass: the base of class \"", pool_text(c, cl->name), "\" is named once", NULL);
        cl->base_name = base;
        cl->base_file = c->file;
        cl->base_pos  = dgxt_comp_pos(c, dc, 1);
        return true;
    }
    bool export = names_oo(kw, klen, "export"), unexport = names_oo(kw, klen, "unexport"), variable = names_oo(kw, klen, "variable");
    if (export || unexport || variable) {
        for (uint32_t i = 1; i < dc->nwords; i++) {
            uint32_t name, at = dgxt_comp_pos(c, dc, i);
            if (!literal_word(c, dc->word + i, variable ? "the name of a variable" : "the name of a method", &name) ||
                !class_simple(c, name, at,
                              variable ? "variable: \""
                              : export ? "export: \""
                                       : "unexport: \"",
                              variable))
                return false;
            if (!class_def(c, k, variable ? CDEF_VARIABLE : export ? CDEF_EXPORT : CDEF_UNEXPORT, name, at)) return false;
        }
        return true;
    }
    static const char *const others[] = {"mixin", "filter",  "forward",     "deletemethod", "renamemethod",
                                         "self",  "private", "classmethod", "initialise",   "definitionnamespace"};
    for (size_t i = 0; i < sizeof others / sizeof *others; i++)
        if (names_oo(kw, klen, others[i]))
            return dgxt_comp_fail(c, pos, others[i], " is not taken: a class of a module is defined by ", class_words, NULL);
    if (err_begin(c, pos)) {
        err_put(c, "invalid definition \"", 20);
        err_put(c, kw, klen);
        err_put(c, "\": a class of a module is defined by ", 37);
        err_put(c, class_words, sizeof class_words - 1);
    }
    return false;
}

/*
 * The definitions of class k: the script of word w, each of its commands
 * one, or, with single, the words of cmd from w on, one definition.
 */
static bool class_definitions(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t w, uint32_t k, bool single, bool compile)
{
    if (single) {
        dgxt_ccmd_t dc = {cmd->word + w, cmd->nwords - w, cmd->depth, 0, true};
        return class_definition(c, &dc, k, compile);
    }
    uint32_t from, to;
    if (!source_of(c, cmd->word + w, &from, &to))
        return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, w), "the definition of a class is written as it is, with no substitution", NULL);
    for (uint32_t pos = from;;) {
        uint32_t   nw = c->p.nwords, np = c->p.nparts;
        dgxt_cmd_t dcmd;
        if (c->b) {
            if (!parse_command(c, pos, to, cmd->depth + 1, &dcmd)) return false;
        } else {
            dgxt_parse_status_t st;
            while ((st = dgxt_parse_command(&c->p, pos, to, cmd->depth + 1, &dcmd)) == DGXT_PARSE_FULL)
                if (!parse_room(c)) return false;
            /* a definition that does not parse is told when the file is compiled */
            if (st != DGXT_PARSE_OK) return true;
        }
        if (!dcmd.nwords) break;
        dgxt_ccmd_t dc = {dcmd.word, dcmd.nwords, cmd->depth + 1, 0, true};
        if (!class_definition(c, &dc, k, compile)) return false;
        c->p.nwords = nw;
        c->p.nparts = np;
        pos         = dcmd.next;
    }
    return true;
}

/*
 * oo::class create name ?definition? or oo::define name definition, or
 * oo::define name word ?arg ...?, at the top level of a file: read with the
 * files, or with compile compiled, its methods and its constructor. Any
 * other command of TclOO is the error that it is not taken.
 */
static bool class_command(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *name, size_t len, bool compile)
{
    uint32_t pos    = dgxt_comp_pos(c, cmd, 0), s;
    bool     create = names_oo(name, len, "oo::class"), define = names_oo(name, len, "oo::define");
    if (!create && !define) {
        if (names_oo(name, len, "oo::objdefine") || names_oo(name, len, "oo::copy") || names_oo(name, len, "oo::object"))
            return fail_quoting(c, pos, "", name, len, " is not taken: an object has the methods of its class alone");
        return fail_quoting(c, pos, "", name, len, " is not taken: a module defines its classes by oo::class create and oo::define");
    }
    if (create && (cmd->nwords < 2 || !dgxt_comp_is(c, cmd, 1, "create"))) {
        const char *sub;
        size_t      slen;
        if (cmd->nwords >= 2 && dgxt_comp_const(c, cmd, 1, &sub, &slen) && slen == 3 && !memcmp(sub, "new", 3))
            return dgxt_comp_fail(c, pos, "oo::class new is not taken: a class of a module has a name, oo::class create name", NULL);
        return dgxt_comp_fail(c, pos, "oo::class: a class of a module is made by oo::class create name ?definition?", NULL);
    }
    if ((create && cmd->nwords != 3 && cmd->nwords != 4) || (define && cmd->nwords < 3))
        return dgxt_comp_fail(c, pos,
                              create ? "wrong # args: should be \"oo::class create name ?definition?\""
                                     : "wrong # args: should be \"oo::define name definition\" or \"oo::define name word ?arg ...?\"",
                              NULL);
    uint32_t w = create ? 2 : 1;
    if (!literal_word(c, cmd->word + w, "the name of a class", &s)) return false;
    const str_t *t  = &AT(c->strs, str_t, s);
    const char  *n  = t->bytes;
    size_t       nl = t->len;
    if (nl >= 2 && n[0] == ':' && n[1] == ':')
        while (nl && *n == ':')
            n++, nl--;
    if (has_namespace(n, nl)) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, w), "namespaces are not supported", NULL);
    if (!intern(c, n, nl, &s) || !class_simple(c, s, dgxt_comp_pos(c, cmd, w), "oo::class create: \"", false)) return false;
    uint32_t k = class_find(c, s);
    if (create && !compile) {
        if (k != NONE) return fail_quoting(c, pos, "can't create object \"", n, nl, "\": command already exists with that name");
        if (dgxt_core_find(n, nl) >= 0 || dgxt_comp_c_named(c, n, nl, NULL) || class_named(c, n, nl))
            return fail_quoting(c, pos, "can't create object \"", n, nl, "\": command already exists with that name");
        if (c->classes.len >= DGXT_MAX_CLASSES) return dgxt_comp_fail(c, pos, "too many classes in a module (more than 16383)", NULL);
        k = c->classes.len;
        if (!PUSH(c, c->classes, cclass_t,
                  ((cclass_t){.name       = s,
                              .file       = c->file,
                              .pos        = pos,
                              .base_name  = NONE,
                              .base       = NONE,
                              .number     = NONE,
                              .root       = NONE,
                              .ctor_file  = NONE,
                              .ctor_pos   = NONE,
                              .ctor_args  = NONE,
                              .dtor_file  = NONE,
                              .dtor_pos   = NONE,
                              .ctor_def   = NONE,
                              .dtor_def   = NONE,
                              .cbase      = NULL,
                              .cbase_link = NONE})))
            return false;
    } else if (k == NONE || (!compile && (AT(c->classes, cclass_t, k).file > c->file ||
                                          (AT(c->classes, cclass_t, k).file == c->file && AT(c->classes, cclass_t, k).pos > pos))))
        /* oo::define of a class created later is one Tcl would not find yet */
        return fail_quoting(c, dgxt_comp_pos(c, cmd, w), "", n, nl, " does not refer to an object");
    if (compile && create) c->last_class = k;
    if (create && cmd->nwords == 3) return true;
    return class_definitions(c, cmd, w + 1, k, define && cmd->nwords > 3, compile);
}

/*
 * oo::class create or oo::define in a text made while the scripts run
 * (dgxt_compile_opts_t::made): a class there would go with the text.
 */
static bool class_refused(dgxt_comp_t *c, uint32_t pos, const char *name, size_t len)
{
    return fail_quoting(c, pos, "", name, len,
                        c->opts.line ? " is not taken in a line: a class is defined in a file, which is compiled whole"
                                     : " is not taken in text compiled while the scripts run: a class is defined in a file, which is compiled whole");
}

/* oo::class create and oo::define at the top level of a file, read before: their methods compiled now; any other command of TclOO refused */
static bool compile_oo(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const char *name, size_t len)
{
    uint32_t   pos = dgxt_comp_pos(c, cmd, 0);
    builder_t *b   = c->b;
    if (names_oo(name, len, "oo::class") || names_oo(name, len, "oo::define")) {
        if (c->opts.made) return class_refused(c, pos, name, len);
        if (cmd->depth || b->outer || b->kind != DGXT_BLOCK_SCRIPT || c->opts.root != DGXT_BLOCK_SCRIPT || c->opts.uncompiled ||
            c->line_fixed != NONE)
            return fail_quoting(c, pos, "", name, len, " stands only at the top level of a file");
    }
    return class_command(c, cmd, name, len, true) && (cmd->discard || dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY));
}

/* ---- Objects ---- */

/* an object of a class in C with a constructor, or of a class of the files, the files make or a module given; NULL for none */
static const decl_t *object_decl(const dgxt_comp_t *c, const char *name, size_t len)
{
    uint32_t s = find_str(c, name, len);
    uint32_t d = s == NONE ? NONE : AT(c->strs, str_t, s).decl;
    if (d == NONE) return NULL;
    const decl_t *o = &AT(c->decls, decl_t, d);
    return o->k != NONE || (o->cls && o->cls->ctor) ? o : NULL;
}

bool dgxt_comp_object(const dgxt_comp_t *c, const char *name, size_t len)
{
    return object_decl(c, name, len) != NULL;
}

/* the names of the methods an object of class k has, those it exports and destroy, in their order: at most max, their count */
static uint32_t object_methods(dgxt_comp_t *c, uint32_t k, const char **names, uint32_t max)
{
    uint32_t               n  = 0;
    const dgx_tcl_class_t *cb = family_c(c, k);
    names[n++]                = "destroy";
    /* the methods of the files, then those of the class in C above the family, which a method of the files may hide */
    for (uint32_t i = 0; i < c->cdefs.len + (cb ? cb->count : 0) && n < max; i++) {
        const cdef_t *d = i < c->cdefs.len ? &AT(c->cdefs, cdef_t, i) : NULL;
        uint32_t      s;
        if (!d && !intern(c, cb->subs[i - c->cdefs.len].sub, strlen(cb->subs[i - c->cdefs.len].sub), &s)) continue;
        if (d && (d->kind != CDEF_METHOD || class_method(c, k, d->name) == NONE || !class_exports(c, k, d->name))) continue;
        if (!d && !class_exports(c, k, s)) continue;
        const char *t   = pool_text(c, d ? d->name : s);
        bool        dup = false;
        for (uint32_t j = 0; j < n && !dup; j++)
            dup = !strcmp(names[j], t);
        if (dup) continue;
        uint32_t at = n++;
        for (; at && strcmp(names[at - 1], t) > 0; at--)
            names[at] = names[at - 1];
        names[at] = t;
    }
    if (strcmp(names[0], "destroy")) return n;
    /* destroy in its place */
    for (uint32_t i = 0; i + 1 < n && strcmp(names[i], names[i + 1]) > 0; i++) {
        const char *t = names[i];
        names[i]      = names[i + 1];
        names[i + 1]  = t;
    }
    return n;
}

/* unknown method "x": must be ... of an object of class k, of the files, at pos */
static bool unknown_method(dgxt_comp_t *c, uint32_t k, const char *sub, size_t slen, uint32_t pos)
{
    const char *names[64];
    uint32_t    n = object_methods(c, k, names, 64);
    if (err_begin(c, pos)) dgxt_cdesc_method_error(names, n, sub, slen, c->err->text, DGXT_COMPILE_ERROR_MAX);
    return false;
}

/*
 * A call of an object by its name written as it is, of an object the files
 * make or a module given: of a class in C, laid out by the description of
 * its method, its whole name, as TclOO takes it; of a class of the files,
 * the method checked, an exported one, and called by the name of the
 * object when it runs. destroy, a call whose method or words are known
 * only when it runs, and one of options in pairs, by the name.
 */
static bool compile_object(dgxt_comp_t *c, dgxt_ccmd_t *cmd, const decl_t *d, const char *name, size_t len)
{
    const char *sub;
    size_t      slen;
    uint32_t    pos = dgxt_comp_pos(c, cmd, 0), s;
    if (cmd->nwords < 2 && !expands(c, cmd)) return fail_quoting(c, pos, "wrong # args: should be \"", name, len, " method ?arg ...?\"");
    if (cmd->nwords < 2 || !dgxt_comp_const(c, cmd, 1, &sub, &slen)) {
        if (c->failed) return false;
        if (d->cls) by_instance(c, d->cls, NULL, 0, pos);
        return invoke_path(c, cmd, name, len);
    }
    if (slen == 7 && !memcmp(sub, "destroy", 7)) {
        if (cmd->nwords > 2 && !expands(c, cmd)) return fail_quoting(c, pos, "wrong # args: should be \"", name, len, " destroy\"");
        return invoke_path(c, cmd, name, len);
    }
    if (d->cls) {
        const dgx_tcl_command_t *m = dgxt_cdesc_class_method(d->cls, sub, slen);
        if (!m) {
            if (err_begin(c, dgxt_comp_pos(c, cmd, 1))) dgxt_cdesc_class_method_error(d->cls, sub, slen, c->err->text, DGXT_COMPILE_ERROR_MAX);
            return false;
        }
        if (expands(c, cmd) || has_options_word(c, cmd, 2)) {
            if (!dgxt_comp_phrase_fixed(c, cmd, m, 2)) return false;
            by_instance(c, d->cls, m->sub, strlen(m->sub), dgxt_comp_pos(c, cmd, 1));
            return invoke_path(c, cmd, name, len);
        }
        return dgxt_compile_ccall(c, cmd, m, 2);
    }
    if (!intern(c, sub, slen, &s)) return false;
    if (!method_public(c, d->k, s)) return unknown_method(c, d->k, sub, slen, dgxt_comp_pos(c, cmd, 1));
    /* a method in C of the class above the family, which no class of the files hides: laid out by its description, as of an object of the class */
    const dgx_tcl_command_t *m = c_method(c, d->k, s);
    if (m && !expands(c, cmd) && !has_options_word(c, cmd, 2)) return dgxt_compile_ccall(c, cmd, m, 2);
    if (m && !dgxt_comp_phrase_fixed(c, cmd, m, 2)) return false;
    if (m) by_instance(c, family_c(c, d->k), m->sub, strlen(m->sub), dgxt_comp_pos(c, cmd, 1));
    return invoke_path(c, cmd, name, len);
}

/* a callback whose command is an object the files make: its method checked, and its words of a class in C */
static bool object_callback(dgxt_comp_t *c, const decl_t *d, const char *name, size_t len, uint32_t list, uint32_t pos, const char **text,
                            size_t *tlen)
{
    size_t   slen;
    uint32_t s;
    if (dgxt_comp_split_count(c, list) < 2) return fail_quoting(c, pos, "wrong # args: should be \"", name, len, " method ?arg ...?\"");
    const char *sub = dgxt_comp_split_item(c, list, 1, &slen);
    if (slen == 7 && !memcmp(sub, "destroy", 7)) return true;
    if (!d->cls) {
        if (!intern(c, sub, slen, &s)) return false;
        if (!method_public(c, d->k, s)) return unknown_method(c, d->k, sub, slen, pos);
        const dgx_tcl_command_t *m = c_method(c, d->k, s);
        if (!m) return true;
        by_instance(c, family_c(c, d->k), m->sub, strlen(m->sub), pos);
        return dgxt_comp_callback_words(c, m, list, 2, pos, text, tlen);
    }
    const dgx_tcl_command_t *m = dgxt_cdesc_class_method(d->cls, sub, slen);
    if (!m) {
        if (err_begin(c, pos)) dgxt_cdesc_class_method_error(d->cls, sub, slen, c->err->text, DGXT_COMPILE_ERROR_MAX);
        return false;
    }
    by_instance(c, d->cls, m->sub, strlen(m->sub), pos);
    return dgxt_comp_callback_words(c, m, list, 2, pos, text, tlen);
}

/* whether a name is that of a command the module has or knows, which an object cannot take: a procedure, a struct, a class */
static bool command_taken(dgxt_comp_t *c, const char *name, size_t len)
{
    uint32_t s = find_str(c, name, len);
    if (s != NONE && (AT(c->strs, str_t, s).proc || AT(c->strs, str_t, s).strct || ext_is(c, s, false) || ext_proc(c, s))) return true;
    return dgxt_core_find(name, len) >= 0 || dgxt_comp_c_named(c, name, len, NULL) || class_named(c, name, len) ||
           class_of_text(c, name, len) != NONE || (c->opts.cmds && dgxt_tcmd_decl(c->opts.cmds, name, len));
}

/*
 * class new ?arg ...? and class create name ?arg ...?: an object of a
 * class of the files, by OBJ_NEW and OBJ_CREATE, the words of a class
 * without a constructor checked; of a class in C, by its constructor laid
 * out by its description. A name written as it is is checked as TclOO
 * checks it, and as an object of the module, which the files may call; any
 * other subcommand is the error of TclOO. A call whose subcommand, name or
 * words are known only when it runs is by the name of the class, which
 * finds it then.
 */
static bool compile_new(dgxt_comp_t *c, dgxt_ccmd_t *cmd, uint32_t k, const dgx_tcl_class_t *cls, const char *written, size_t wlen)
{
    const char *sub, *obj;
    size_t      slen, olen;
    uint32_t    pos  = dgxt_comp_pos(c, cmd, 0);
    const char *name = k != NONE ? pool_text(c, AT(c->classes, cclass_t, k).name) : cls->name;
    size_t      len  = strlen(name);
    uint16_t    link;
    /* a constructor in C a call by its name reaches when it runs, which the module keeps so */
    if (cls && !c_name(c, cls->ctor, &link)) return false;
    /*
     * new and create make the family one of objects. A first compiling that takes every family for one of objects
     * compiles any other call by the name of the class, as what it is to the second compiling is not known yet; one
     * that takes the families for ones of owners compiles the call as one of objects, which it compiles again, and
     * keeps the error of any other. To a compiling that knows the families another call is the error of a class of
     * owners, and new and create of one a call it compiles again from the start.
     */
    if (k != NONE && (c->survey || !AT(c->classes, cclass_t, k).objects)) {
        bool made = cmd->nwords >= 2 && dgxt_comp_const(c, cmd, 1, &sub, &slen) &&
                    ((slen == 6 && !memcmp(sub, "create", 6)) || (slen == 3 && !memcmp(sub, "new", 3)));
        if (c->failed) return false;
        if (!made && c->survey) return invoke_path(c, cmd, written, wlen);
        if (!made) {
            bool guessing = kind_guessing(c);
            fail_quoting(c, pos, "", name, len,
                         " is a class: the objects of the classes of a module are the owners the program gives, which no script makes");
            return kind_end(c, guessing) && invoke_path(c, cmd, written, wlen);
        }
        if (!c->survey && !c->guess) {
            c->missed = true;
            return internal(c, "new or create of a family the first compiling took for one of owners");
        }
        AT(c->classes, cclass_t, AT(c->classes, cclass_t, k).root).created = true;
        c->made                                                            = c->made || c->guess;
    }
    if (cmd->nwords < 2 && !expands(c, cmd)) return fail_quoting(c, pos, "wrong # args: should be \"", name, len, " method ?arg ...?\"");
    if (cmd->nwords < 2 || !dgxt_comp_const(c, cmd, 1, &sub, &slen)) return !c->failed && invoke_path(c, cmd, written, wlen);
    bool create = slen == 6 && !memcmp(sub, "create", 6);
    if (!create && !(slen == 3 && !memcmp(sub, "new", 3))) {
        static const char *const subs[] = {"create", "new"};
        if (err_begin(c, dgxt_comp_pos(c, cmd, 1))) dgxt_cdesc_method_error(subs, 2, sub, slen, c->err->text, DGXT_COMPILE_ERROR_MAX);
        return false;
    }
    if (create && cmd->nwords < 3 && !expands(c, cmd))
        return fail_quoting(c, pos, "wrong # args: should be \"", name, len, " create objectName ?arg ...?\"");
    if (expands(c, cmd)) return invoke_path(c, cmd, written, wlen);
    if (create) {
        if (!dgxt_comp_const(c, cmd, 2, &obj, &olen)) return !c->failed && invoke_path(c, cmd, written, wlen);
        const char *bad = dgxt_object_bad_name(obj, olen);
        if (bad) return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 2), "can't create object \"", obj, "\": ", bad, NULL);
        if (command_taken(c, obj, olen))
            return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 2), "can't create object \"", obj, "\": command already exists with that name", NULL);
        if (!declare(c, obj, olen, cls, k, dgxt_comp_pos(c, cmd, 2))) return false;
    }
    if (cls) return dgxt_compile_cnew(c, cmd, cls->ctor, create);
    uint32_t n = cmd->nwords - 2;
    /* a family below a class in C has the constructor in C at least, whose words the executor lays out */
    if (class_special(c, k, CDEF_CTOR) == NONE && !family_c(c, k) && n > create) {
        if (!err_begin(c, pos)) return false;
        err_put(c, "wrong # args: should be \"", 25);
        err_put(c, name, len);
        err_put(c, create ? " create objectName\"" : " new\"", create ? 19 : 5);
        return false;
    }
    if (n > DGXT_MAX_WORDS) return invoke_path(c, cmd, written, wlen);
    return push_words(c, cmd, 2, 0) &&
           dgxt_comp_emit16_8(c, create ? DGXT_I_OBJ_CREATE : DGXT_I_OBJ_NEW, (uint16_t)AT(c->classes, cclass_t, k).number, (uint8_t)n);
}

/* each command oo::class create and oo::define at the top level of file f, read before any file is compiled */
static bool class_scan(dgxt_comp_t *c, uint32_t f)
{
    uint32_t pos = 0, nw = c->p.nwords, np = c->p.nparts;
    (void)f;
    if (c->opts.root != DGXT_BLOCK_SCRIPT || c->opts.uncompiled) return true;
    /* most files have no class */
    if (!has_text(c->p.src, c->p.len, "oo::", 4)) return true;
    bool ok = true;
    while (ok) {
        dgxt_cmd_t          cmd;
        dgxt_parse_status_t st = dgxt_parse_command(&c->p, pos, c->p.len, 0, &cmd);
        if (st == DGXT_PARSE_FULL) {
            ok = parse_room(c);
            continue;
        }
        if (st != DGXT_PARSE_OK || !cmd.nwords) break;
        const char *text;
        size_t      len;
        uint32_t    w = cmd.word;
        if (!word_at(c, w)->expand && const_len(c, w) != DGXT_PARSE_SUBST) {
            ok = const_text(c, w, &text, &len);
            uint32_t s;
            ok = ok && intern(c, text, len, &s);
            if (ok && (names_oo(pool_text(c, s), len, "oo::class") || names_oo(pool_text(c, s), len, "oo::define"))) {
                dgxt_ccmd_t cc = {cmd.word, cmd.nwords, 0, 0, true};
                /* a text made while the scripts run, a line or a script of after, keeps no class: it goes once it has run */
                ok = c->opts.made ? class_refused(c, dgxt_comp_pos(c, &cc, 0), pool_text(c, s), len)
                                  : class_command(c, &cc, pool_text(c, s), len, false);
            }
        }
        c->p.nwords = nw;
        c->p.nparts = np;
        pos         = cmd.next;
    }
    c->p.nwords = nw;
    c->p.nparts = np;
    return ok;
}

/*
 * The objects the files make are known as the paths of instances are: a
 * call class create name, of a class of the files or of a class in C with
 * a constructor, compiled anywhere, makes the name that of an object of
 * the class, which the module may call anywhere, and a first compiling
 * that met the name before the call compiles the files again. A call
 * class new or class create of a class of the files makes its family one
 * of objects: the first compiling of files with classes takes every family
 * below no class in C for one of owners (dgxt_comp_t::guess), and keeps
 * the errors such a family gives that one of objects would not; when it
 * met such a call, the second knows the families whose objects the code
 * makes. One that failed otherwise is followed by a first compiling that
 * takes every family for one of objects (dgxt_comp_t::survey), and a second
 * that knows them. What the compiler compiles is all that counts: a script,
 * a body, a quoted script it compiles, a substitution in brackets; a word
 * in braces that is data is none.
 */

/* whether the descriptions or the sets have a class with a constructor */
static bool c_objects(const dgxt_comp_t *c)
{
    for (uint32_t i = 0; c->opts.cmds && i < c->opts.cmds->nclasses; i++)
        if (c->opts.cmds->classes[i]->desc.ctor) return true;
    for (uint32_t i = 0; i < c->opts.ncsets; i++)
        for (uint32_t k = 0; k < c->opts.csets[i].nclasses; k++)
            if (c->opts.csets[i].classes[k]->ctor) return true;
    return false;
}

bool dgxt_comp_later(dgxt_comp_t *c)
{
    if (c->priors || (!c->classes.len && !c_objects(c))) return false;
    c->later = true;
    return true;
}

/* whether a first compiling called a name that is that of an object the files make, before they made it */
static bool objects_called(const dgxt_comp_t *c)
{
    for (uint32_t i = 0; i < c->calls.len; i++) {
        const str_t *s = &AT(c->strs, str_t, AT(c->calls, call_t, i).str);
        if (s->decl != NONE && AT(c->decls, decl_t, s->decl).own) return true;
    }
    return false;
}

/* the files whose constants and enums a method of class k sees besides its own: those that create the classes above it */
static bool sees_file(const dgxt_comp_t *c, uint32_t k, uint32_t file)
{
    for (uint32_t n = 0; k != NONE && n <= c->classes.len; k = AT(c->classes, cclass_t, k).base, n++)
        if (AT(c->classes, cclass_t, k).file == file) return true;
    return false;
}

/* gives class k its number, after its base */
static void class_number(dgxt_comp_t *c, uint32_t k, uint32_t *next)
{
    cclass_t *cl = &AT(c->classes, cclass_t, k);
    if (cl->number != NONE) return;
    if (cl->base != NONE) class_number(c, cl->base, next);
    AT(c->classes, cclass_t, k).number = (*next)++;
}

/* whether file f, where a method or the constructor of class k is written, gives a constant or an enum a file of a base gives: an error */
static bool class_clash(dgxt_comp_t *c, uint32_t k, uint32_t f)
{
    for (uint32_t i = 0; i < c->cconsts.len; i++) {
        const cconst_t *a = &AT(c->cconsts, cconst_t, i);
        if (a->file != f) continue;
        for (uint32_t j = 0; j < c->cconsts.len; j++) {
            const cconst_t *b = &AT(c->cconsts, cconst_t, j);
            if (b->name != a->name || b->file == f || b->file == NONE || !sees_file(c, k, b->file)) continue;
            at_file(c, f);
            return dgxt_comp_fail(c, a->pos, "const: \"", pool_text(c, a->name), "\" is a constant of ", c->files[b->file].name,
                                  ", whose class is a base of class \"", pool_text(c, AT(c->classes, cclass_t, k).name), "\"", NULL);
        }
    }
    for (uint32_t i = 0; i < c->fenums.len; i++) {
        const fenum_t *a = &AT(c->fenums, fenum_t, i);
        if (a->file != f) continue;
        for (uint32_t j = 0; j < c->fenums.len; j++) {
            const fenum_t *b = &AT(c->fenums, fenum_t, j);
            if (b->e != a->e || b->file == f || !sees_file(c, k, b->file)) continue;
            at_file(c, f);
            return dgxt_comp_fail(c, a->pos, "enum: the members of enum \"", c->opts.cmds->enums[a->e].name, "\" are given by ",
                                  c->files[b->file].name, ", whose class is a base of class \"", pool_text(c, AT(c->classes, cclass_t, k).name), "\"",
                                  NULL);
        }
    }
    return true;
}

/* the constant of a name a method of class k written in file f sees: of f, of a file of a base, or a line const of the descriptions; NULL for none */
static const cconst_t *class_const(const dgxt_comp_t *c, uint32_t k, uint32_t f, uint32_t name)
{
    for (uint32_t i = AT(c->strs, str_t, name).cnst; i != NONE; i = AT(c->cconsts, cconst_t, i).next) {
        const cconst_t *q = &AT(c->cconsts, cconst_t, i);
        if (q->file == NONE ? !q->member : q->file == f || sees_file(c, k, q->file)) return q;
    }
    return NULL;
}

/* errors are told in file f from now on: its text is parsed for the lines */
static void at_file(dgxt_comp_t *c, uint32_t f)
{
    c->file = f;
    dgxt_parse_init(&c->p, c->files[f].text, c->files[f].len);
    if (c->opts.depth_max) c->p.depth_max = c->opts.depth_max;
    c->p.words     = c->words.data;
    c->p.parts     = c->parts.data;
    c->p.nodes     = c->nodes.data;
    c->p.words_cap = c->words.cap;
    c->p.parts_cap = c->parts.cap;
    c->p.nodes_cap = c->nodes.cap;
    c->line_pos    = 0;
    c->line_no     = 1;
}

/* the constructor, CDEF_CTOR, or the destructor, CDEF_DTOR, of class k: its own, or that of the nearest base that has one; NONE for none */
static uint32_t class_special(const dgxt_comp_t *c, uint32_t k, uint8_t kind)
{
    for (uint32_t n = 0; k != NONE && n <= c->classes.len; k = AT(c->classes, cclass_t, k).base, n++) {
        uint32_t d = kind == CDEF_CTOR ? AT(c->classes, cclass_t, k).ctor_def : AT(c->classes, cclass_t, k).dtor_def;
        if (d != NONE) return d;
    }
    return NONE;
}

/* whether an object of class k runs the code of definition d: the method its name leads to there, or its constructor or destructor */
static bool runs_def(const dgxt_comp_t *c, uint32_t k, uint32_t d)
{
    const cdef_t *m = &AT(c->cdefs, cdef_t, d);
    return m->kind == CDEF_METHOD ? class_method(c, k, m->name) == d : class_special(c, k, m->kind) == d;
}

/* whether the method being compiled, of definition c->mdef, is of a class of objects: its object is its first parameter */
static bool self_method(const dgxt_comp_t *c)
{
    return c->mdef != NONE && AT(c->classes, cclass_t, AT(c->cdefs, cdef_t, c->mdef).cls).objects;
}

/*
 * The classes whose objects the program gives have no destructor, and a
 * constructor of no arguments, which gives their variables numbers: the
 * error of one written.
 */
static bool class_objects(dgxt_comp_t *c)
{
    for (uint32_t i = 0; i < c->classes.len; i++) {
        const cclass_t *cl = &AT(c->classes, cclass_t, i);
        /* destroy is the method of every object a script makes */
        for (uint32_t j = 0; cl->objects && !c->survey && j < cl->ndefs; j++) {
            const cdef_t *d = &AT(c->cdefs, cdef_t, AT(c->corder, uint32_t, cl->defs + j));
            if (d->kind != CDEF_METHOD || strcmp(pool_text(c, d->name), "destroy")) continue;
            at_file(c, d->file);
            return dgxt_comp_fail(c, d->pos, "method: destroy is the method every object a script makes has, which no class defines", NULL);
        }
        if (cl->objects) continue;
        bool guessing = kind_guessing(c);
        if (cl->dtor_file != NONE) {
            at_file(c, cl->dtor_file);
            dgxt_comp_fail(c, cl->dtor_pos, "destructor: no script makes an object of class \"", pool_text(c, cl->name),
                           "\" by new or create, and the owners the program gives are never destroyed", NULL);
        } else if (cl->ctor_args != NONE) {
            at_file(c, cl->ctor_file);
            dgxt_comp_fail(c, cl->ctor_args, "constructor: no script makes an object of class \"", pool_text(c, cl->name),
                           "\" by new or create, and the constructor of a class of owners takes no arguments: constructor {} {...}", NULL);
        } else continue;
        if (!kind_end(c, guessing)) return false;
    }
    return true;
}

/*
 * The classes once all files are read: each its base, then its number
 * after its base, the class at the top of its family; the families whose
 * objects the scripts make; its definitions in order; its variables, those
 * of its base first; the names its export and unexport give, each a method
 * it has; the places of each family; and no constant or enum of a file of
 * a method seen twice.
 */
static bool class_resolve(dgxt_comp_t *c)
{
    uint32_t n = c->classes.len;
    /* a first compiling of files without classes guesses nothing */
    if (!n) c->guess = false;
    if (!n) return true;
    for (uint32_t i = 0; i < n; i++) {
        cclass_t *cl = &AT(c->classes, cclass_t, i);
        if (cl->base_name == NONE) continue;
        uint32_t b = class_find(c, cl->base_name);
        if (b == NONE) {
            /* a class in C with a constructor, which makes the objects of the family in C */
            const str_t           *t  = &AT(c->strs, str_t, cl->base_name);
            const dgx_tcl_class_t *cb = class_named(c, t->bytes, t->len);
            if (cb && cb->ctor) {
                AT(c->classes, cclass_t, i).cbase = cb;
                continue;
            }
            at_file(c, cl->base_file);
            if (cb)
                return dgxt_comp_fail(c, cl->base_pos, "superclass: class \"", t->bytes,
                                      "\" in C makes no objects: a class of the module is below one with a line constructor", NULL);
            return dgxt_comp_fail(c, cl->base_pos, "superclass: \"", pool_text(c, cl->base_name), "\" is no class of the module", NULL);
        }
        AT(c->classes, cclass_t, i).base = b;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = AT(c->classes, cclass_t, i).base, steps = 0;
        for (; k != NONE && k != i && steps <= n; k = AT(c->classes, cclass_t, k).base)
            steps++;
        if (k == i) {
            const cclass_t *cl = &AT(c->classes, cclass_t, i);
            at_file(c, cl->base_file);
            return dgxt_comp_fail(c, cl->base_pos, "superclass: class \"", pool_text(c, cl->name), "\" would be a base of itself", NULL);
        }
    }
    uint32_t next = 0;
    for (uint32_t i = 0; i < n; i++) {
        class_number(c, i, &next);
        uint32_t r = i;
        while (AT(c->classes, cclass_t, r).base != NONE)
            r = AT(c->classes, cclass_t, r).base;
        AT(c->classes, cclass_t, i).root = r;
    }
    /*
     * the families whose objects the scripts make: those below a class in C, which makes objects; for a first compiling
     * that guesses, no other; for a first compiling that does not, all of them; then those a first compiling found the
     * code makes
     */
    c->survey  = !c->priors && !c->guess;
    bool owned = false;
    for (uint32_t i = 0; i < n; i++) {
        cclass_t *cl = &AT(c->classes, cclass_t, i);
        cl->objects =
            c->survey || (c->priors && cl->root < c->priors->nclasses && c->priors->created[cl->root]) || AT(c->classes, cclass_t, cl->root).cbase;
        owned = owned || !cl->objects;
    }
    /* with every family below a class in C a first compiling knows them all */
    c->guess = c->guess && owned;
    /* the definitions in order by class: the methods were counted as they came, the rest is added now */
    c->corder.len = 0;
    if (!vec_room(c, &c->corder, sizeof(uint32_t), c->cdefs.len)) return false;
    for (uint32_t i = 0; i < n; i++) {
        cclass_t *cl = &AT(c->classes, cclass_t, i);
        cl->defs     = c->corder.len;
        for (uint32_t d = 0; d < c->cdefs.len; d++)
            if (AT(c->cdefs, cdef_t, d).cls == i) AT(c->corder, uint32_t, c->corder.len++) = d;
        cl->ndefs = c->corder.len - cl->defs;
    }
    /* the variables, class by class after its base */
    for (uint32_t num = 0; num < n; num++) {
        uint32_t i = 0;
        while (AT(c->classes, cclass_t, i).number != num)
            i++;
        cclass_t *cl     = &AT(c->classes, cclass_t, i);
        uint32_t  params = c->cparams.len, vars = c->cvars.len, nparams = 0;
        if (cl->base != NONE) {
            const cclass_t *b = &AT(c->classes, cclass_t, cl->base);
            if (!vec_room(c, &c->cparams, sizeof(cparam_t), b->nparams)) return false;
            for (uint32_t j = 0; j < b->nparams; j++)
                AT(c->cparams, cparam_t, c->cparams.len++) = AT(c->cparams, cparam_t, b->params + j);
            nparams = b->nparams;
        }
        for (uint32_t j = 0; j < cl->ndefs; j++) {
            const cdef_t *d = &AT(c->cdefs, cdef_t, AT(c->corder, uint32_t, AT(c->classes, cclass_t, i).defs + j));
            if (d->kind != CDEF_VARIABLE) continue;
            uint32_t name = d->name, number = NONE, file = d->file, at = d->pos;
            uint8_t  form  = DGXT_CFORM_PARAM;
            bool     twice = false;
            for (uint32_t v = vars; v < c->cvars.len; v++)
                twice = twice || AT(c->cvars, cvar_t, v).name == name;
            if (twice) continue;
            const str_t *t = &AT(c->strs, str_t, name);
            if (class_const(c, i, file, name)) {
                at_file(c, file);
                return dgxt_comp_fail(c, at, "variable: \"", t->bytes, "\" is a constant", NULL);
            }
            bool objects = AT(c->classes, cclass_t, i).objects;
            for (uint32_t f = 0; f < c->nofields && number == NONE; f++)
                if (field_named(c->ofields[f], t->bytes, t->len)) number = f, form = DGXT_CFORM_FIELD;
            /* the fields are those of the owner, which an object a script makes is not; to a first compiling the variable is the object's */
            if (objects && number != NONE && c->survey) number = NONE, form = DGXT_CFORM_PARAM;
            if (objects && number != NONE) {
                at_file(c, file);
                return dgxt_comp_fail(c, at, "variable: \"", t->bytes, "\" is a field of the owner, and the scripts make the objects of class \"",
                                      pool_text(c, AT(c->classes, cclass_t, i).name), "\"", NULL);
            }
            for (uint32_t p = 0; p < nparams && number == NONE; p++)
                if (AT(c->cparams, cparam_t, params + p).name == name) number = p;
            if (number == NONE) {
                if (nparams >= DGXT_MAX_FIELDS || (c->owned && !objects && nparams >= c->onparams)) at_file(c, file);
                if (nparams >= DGXT_MAX_FIELDS) return dgxt_comp_fail(c, at, "variable: too many variables of a class (more than 255)", NULL);
                if (c->owned && !objects && nparams >= c->onparams) {
                    char has[DGXT_NUM_TEXT_MAX];
                    bool guessing                                     = kind_guessing(c);
                    has[dgxt_num_int_text((int32_t)c->onparams, has)] = 0;
                    dgxt_comp_fail(c, at, "variable: class \"", pool_text(c, AT(c->classes, cclass_t, i).name), "\" has more variables than the ",
                                   has, " the owner holds", NULL);
                    if (!kind_end(c, guessing)) return false;
                }
                if (!PUSH(c, c->cparams, cparam_t, ((cparam_t){name}))) return false;
                number = nparams++;
            }
            if (!PUSH(c, c->cvars, cvar_t, ((cvar_t){name, form, number}))) return false;
        }
        cl          = &AT(c->classes, cclass_t, i);
        cl->params  = params;
        cl->nparams = nparams;
        cl->vars    = vars;
        cl->nvars   = c->cvars.len - vars;
    }
    for (uint32_t i = 0; i < n; i++) {
        const cclass_t *cl = &AT(c->classes, cclass_t, i);
        for (uint32_t j = 0; j < cl->ndefs; j++) {
            const cdef_t *d = &AT(c->cdefs, cdef_t, AT(c->corder, uint32_t, cl->defs + j));
            if ((d->kind == CDEF_EXPORT || d->kind == CDEF_UNEXPORT) && class_method(c, i, d->name) == NONE && !c_method(c, i, d->name)) {
                at_file(c, d->file);
                return dgxt_comp_fail(c, d->pos, d->kind == CDEF_EXPORT ? "export: class \"" : "unexport: class \"", pool_text(c, cl->name),
                                      "\" has no method \"", pool_text(c, d->name), "\"", NULL);
            }
            if (d->kind == CDEF_METHOD && !class_clash(c, i, d->file)) return false;
        }
        if (cl->ctor_file != NONE && !class_clash(c, i, cl->ctor_file)) return false;
    }
    /* a place for each name of a method that two classes of a family take otherwise: to another method, or exported otherwise */
    for (uint32_t d = 0; d < c->cdefs.len; d++) {
        const cdef_t *m = &AT(c->cdefs, cdef_t, d);
        /* and below a class in C, a name export or unexport gives, which may be one of a method in C */
        bool told = (m->kind == CDEF_EXPORT || m->kind == CDEF_UNEXPORT) && family_c(c, m->cls);
        if (m->kind != CDEF_METHOD && !told) continue;
        uint32_t root = AT(c->classes, cclass_t, m->cls).root, name = m->name, first = NONE;
        bool     differ = false, exported = false;
        if (family_slot(c, root, name) != NONE) continue;
        for (uint32_t k = 0; k < n && !differ; k++) {
            if (AT(c->classes, cclass_t, k).root != root) continue;
            uint32_t to = class_method(c, k, name);
            if (to == NONE) continue;
            bool e = class_exports(c, k, name);
            if (first == NONE) first = to, exported = e;
            else differ = to != first || e != exported;
        }
        /* a family of objects has a place for every name, by which a call that names a method when it runs finds it */
        if ((differ || AT(c->classes, cclass_t, root).objects) && !PUSH(c, c->cslots, cslot_t, ((cslot_t){root, name, NONE, NONE}))) return false;
    }
    /*
     * a family below a class in C: the constructor in C, by its name, and the method in C of a place, which a class that
     * defines no method of its name has there
     */
    for (uint32_t i = 0; i < n; i++) {
        cclass_t *cl = &AT(c->classes, cclass_t, i);
        uint16_t  link;
        if (!cl->cbase) continue;
        if (!c_name(c, cl->cbase->ctor, &link)) return false;
        AT(c->classes, cclass_t, i).cbase_link = link;
    }
    for (uint32_t i = 0; i < c->cslots.len; i++) {
        const cslot_t           *sl = &AT(c->cslots, cslot_t, i);
        const dgx_tcl_class_t   *cb = AT(c->classes, cclass_t, sl->root).cbase;
        const str_t             *t  = &AT(c->strs, str_t, sl->name);
        const dgx_tcl_command_t *m  = cb ? dgxt_cdesc_class_method(cb, t->bytes, t->len) : NULL;
        uint16_t                 link;
        if (!m) continue;
        if (!c_name(c, m, &link)) return false;
        AT(c->cslots, cslot_t, i).cname = link;
    }
    return class_objects(c);
}

/* ---- Methods ---- */

/*
 * A method of class k, definition d, that the class in C above its family
 * calls, by a line callback of the same name: its parameters take as many
 * words as the line gives, those with defaults and args counted. The
 * error that names the line.
 */
static bool callback_fits(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k, uint32_t d, const char *params, size_t plen)
{
    const dgx_tcl_class_t         *cb   = c->survey ? NULL : family_c(c, k);
    const dgx_tcl_callback_line_t *line = NULL;
    const char                    *name = pool_text(c, AT(c->cdefs, cdef_t, d).name);
    uint32_t                       pos = dgxt_comp_pos(c, dc, 2), list, required = 0, most = 0;
    bool                           args = false;
    for (uint32_t i = 0; cb && i < cb->ncallbacks && !line; i++)
        if (!strcmp(cb->callbacks[i].name, name)) line = &cb->callbacks[i];
    if (!line) return true;
    if (!dgxt_comp_split(c, params, plen, pos, &list)) return false;
    for (uint32_t i = 0, n = dgxt_comp_split_count(c, list); i < n; i++) {
        size_t      slen, nlen;
        uint32_t    one;
        const char *spec = dgxt_comp_split_item(c, list, i, &slen);
        if (!dgxt_comp_split(c, spec, slen, pos, &one)) return false;
        const char *pname = dgxt_comp_split_count(c, one) ? dgxt_comp_split_item(c, one, 0, &nlen) : "";
        if (i + 1 == n && dgxt_comp_split_count(c, one) && nlen == 4 && !memcmp(pname, "args", 4)) args = true;
        else {
            most++;
            required += dgxt_comp_split_count(c, one) < 2;
        }
    }
    if (line->nwords >= required && (args || line->nwords <= most)) return true;
    char num[DGXT_NUM_TEXT_MAX];
    num[dgxt_num_int_text((int32_t)line->nwords, num)] = 0;
    if (!err_begin(c, pos)) return false;
    err_put(c, "method \"", 8);
    err_put(c, name, strlen(name));
    err_put(c, "\" cannot take the ", 18);
    err_put(c, num, strlen(num));
    err_put(c, " words class ", 13);
    err_put(c, cb->name, strlen(cb->name));
    err_put(c, " calls it with: ", 16);
    err_put(c, name, strlen(name));
    for (uint32_t i = 0; i < line->nwords; i++) {
        err_put(c, " ", 1);
        err_put(c, line->words[i], strlen(line->words[i]));
    }
    return false;
}

/* the procedure of a method of class k, the command method name args body dc, compiled where it is written */
static bool class_compile_method(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k)
{
    uint32_t pos = dgxt_comp_pos(c, dc, 0), d = NONE;
    for (uint32_t i = 0; i < c->cdefs.len && d == NONE; i++) {
        const cdef_t *m = &AT(c->cdefs, cdef_t, i);
        if (m->kind == CDEF_METHOD && m->cls == k && m->file == c->file && m->pos == pos) d = i;
    }
    if (d == NONE) return internal(c, "a method not read before");
    const char *params;
    size_t      plen;
    if (!dgxt_comp_const(c, dc, 2, &params, &plen)) return c->failed ? false : not_braced(c, dc, 2, "argument list");
    if (!callback_fits(c, dc, k, d, params, plen)) return false;
    uint32_t mdef = c->mdef, sight = c->sight, pclass = c->pclass, index;
    c->mdef  = d;
    c->sight = c->pclass = k;
    bool ok  = proc_body(c, dc, AT(c->cdefs, cdef_t, d).name, params, plen, 3, d, &index);
    c->mdef  = mdef;
    c->sight = sight;
    c->pclass = pclass;
    if (ok) AT(c->cdefs, cdef_t, d).proc = index;
    return ok;
}

/*
 * constructor {} {body}: each command of the body set of a variable of
 * the class to an integer written as it is, a constant or [expr {...}] of
 * numbers and constants, which the compiler folds; the first values of
 * the variables, which no code keeps.
 */
/*
 * The constructor or the destructor of a class of objects, compiled where
 * it is written as a method is, the procedure of its definition d: words
 * args and body of dc, or body alone.
 */
static bool class_special_proc(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k, uint32_t d, bool ctor)
{
    const char *params = "";
    size_t      plen   = 0;
    uint32_t    index;
    if (ctor && !dgxt_comp_const(c, dc, 1, &params, &plen)) return c->failed ? false : not_braced(c, dc, 1, "argument list");
    uint32_t mdef = c->mdef, sight = c->sight, pclass = c->pclass;
    c->mdef  = d;
    c->sight = c->pclass = k;
    bool ok  = proc_body(c, dc, AT(c->cdefs, cdef_t, d).name, params, plen, ctor ? 2 : 1, d, &index);
    c->mdef  = mdef;
    c->sight = sight;
    c->pclass = pclass;
    if (ok) AT(c->cdefs, cdef_t, d).proc = index;
    return ok;
}

static bool class_destructor(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k)
{
    return class_special_proc(c, dc, k, AT(c->classes, cclass_t, k).dtor_def, false);
}

static bool class_constructor(dgxt_comp_t *c, const dgxt_ccmd_t *dc, uint32_t k)
{
    if (AT(c->classes, cclass_t, k).objects) return class_special_proc(c, dc, k, AT(c->classes, cclass_t, k).ctor_def, true);
    bool              guessing = kind_guessing(c);
    static const char form[] = "constructor: its body sets variables of the class to numbers, set name value, each value an integer written as "
                               "it is, a constant, or [expr {...}] of numbers and constants";
    uint32_t          from, to, sight = c->sight, nw0 = c->p.nwords, np0 = c->p.nparts;
    if (!source_of(c, dc->word + 2, &from, &to)) return dgxt_comp_fail(c, dgxt_comp_pos(c, dc, 2), form, NULL);
    c->sight = k;
    bool ok  = true;
    for (uint32_t pos = from; ok;) {
        uint32_t   nw = c->p.nwords, np = c->p.nparts;
        dgxt_cmd_t cmd;
        if (!parse_command(c, pos, to, dc->depth + 1, &cmd)) {
            ok = false;
            break;
        }
        if (!cmd.nwords) break;
        const char *name;
        size_t      nlen;
        uint32_t    s = NONE, vtext, number = NONE;
        uint8_t     vform = 0;
        dgxt_ccmd_t cc    = {cmd.word, cmd.nwords, dc->depth + 1, 0, true};
        if (cmd.nwords != 3 || !dgxt_comp_is(c, &cc, 0, "set") || word_at(c, cmd.word + 1)->expand || const_len(c, cmd.word + 1) == DGXT_PARSE_SUBST)
            ok = dgxt_comp_fail(c, cmd.start, form, NULL);
        if (ok) ok = const_text(c, cmd.word + 1, &name, &nlen) && intern(c, name, nlen, &s);
        if (ok) {
            const cclass_t *cl = &AT(c->classes, cclass_t, k);
            for (uint32_t v = 0; v < cl->nvars && number == NONE; v++)
                if (AT(c->cvars, cvar_t, cl->vars + v).name == s) {
                    number = AT(c->cvars, cvar_t, cl->vars + v).number;
                    vform  = AT(c->cvars, cvar_t, cl->vars + v).form;
                }
            if (number == NONE)
                ok = dgxt_comp_fail(c, dgxt_comp_pos(c, &cc, 1), "constructor: \"", pool_text(c, s), "\" is no variable of class \"",
                                    pool_text(c, cl->name), "\"", NULL);
            else if (vform == DGXT_CFORM_FIELD)
                ok = dgxt_comp_fail(c, dgxt_comp_pos(c, &cc, 1), "can't set \"", pool_text(c, s), "\": variable is read-only", NULL);
        }
        /* a value const_value() refuses: why, after the name it gives */
        c->const_why = NONE;
        if (ok && !const_value(c, cmd.word + 2, pool_text(c, s), &vtext)) {
            const char *why  = c->const_why != NONE ? pool_text(c, c->const_why) : NULL;
            const char *tail = why ? strstr(why, "\": ") : NULL;
            ok               = c->failed ? false
                             : tail      ? dgxt_comp_fail(c, dgxt_comp_pos(c, &cc, 2), "constructor: the value of \"", pool_text(c, s), tail, NULL)
                                         : dgxt_comp_fail(c, dgxt_comp_pos(c, &cc, 2), form, NULL);
        }
        dgxt_num_t num = {DGXT_NUM_NONE, {0}};
        if (ok && dgxt_num_parse(pool_text(c, vtext), AT(c->strs, str_t, vtext).len, &num) != DGXT_NUM_INT)
            ok = dgxt_comp_fail(c, dgxt_comp_pos(c, &cc, 2), "constructor: the value \"", pool_text(c, vtext), "\" of \"", pool_text(c, s),
                                "\" is no integer of 32 bits", NULL);
        if (ok) ok = PUSH(c, c->csets, cset_t, ((cset_t){k, number, num.i}));
        c->p.nwords = nw;
        c->p.nparts = np;
        pos         = cmd.next;
    }
    c->sight = sight;
    /* an error of a constructor of owners kept: the body compiled as one of objects, for the calls new and create in it */
    if (ok || !kind_end(c, guessing)) return ok;
    c->p.nwords = nw0;
    c->p.nparts = np0;
    return class_special_proc(c, dc, k, AT(c->classes, cclass_t, k).ctor_def, true);
}

/* the name of kind DGXT_NAME_OWN that calls the method of definition d, made at its first use; its procedure is put in when the module is laid out */
static bool own_name(dgxt_comp_t *c, uint32_t d, uint16_t *index)
{
    if (AT(c->cdefs, cdef_t, d).own == NONE) {
        if (c->names.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, here_pos(c), "too many names in a module (more than 65535)", NULL);
        if (!PUSH(c, c->names, cname_t, ((cname_t){NONE, NONE, DGXT_NAME_OWN, d}))) return false;
        AT(c->cdefs, cdef_t, d).own = c->names.len - 1;
    }
    *index = (uint16_t)AT(c->cdefs, cdef_t, d).own;
    return true;
}

/* the name of kind DGXT_NAME_SLOT of place slot of the family of root, made at its first use */
static bool slot_name(dgxt_comp_t *c, uint32_t root, uint32_t slot, uint16_t *index)
{
    uint32_t i = 0;
    for (uint32_t n = 0;; i++)
        if (AT(c->cslots, cslot_t, i).root == root && n++ == slot) break;
    if (AT(c->cslots, cslot_t, i).link == NONE) {
        if (c->names.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, here_pos(c), "too many names in a module (more than 65535)", NULL);
        if (!PUSH(c, c->names, cname_t, ((cname_t){NONE, NONE, DGXT_NAME_SLOT, slot}))) return false;
        AT(c->cslots, cslot_t, i).link = c->names.len - 1;
    }
    *index = (uint16_t)AT(c->cslots, cslot_t, i).link;
    return true;
}

/*
 * The name a call of method name from the method being compiled links to:
 * the method itself, when every class whose objects may run this code,
 * its own class and those below it that take the method being compiled
 * from it, takes the name to one method; else the place of the name in the
 * tables of the family. The error of a name its class has no method of.
 */
static bool method_link(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, const char *what, uint16_t *index)
{
    const cdef_t *self = &AT(c->cdefs, cdef_t, c->mdef);
    uint32_t      home = self->cls, s;
    if (!intern(c, name, len, &s)) return false;
    uint32_t to = class_method(c, home, s);
    /* a method in C that a class below defines again: through the place, which holds the method in C for the others */
    if (to == NONE && !c_method(c, home, s)) return fail_quoting(c, pos, what, name, len, "\" is no method of its class");
    bool one = to != NONE;
    for (uint32_t k = 0; k < c->classes.len && one; k++)
        if (class_above(c, home, k) && runs_def(c, k, c->mdef)) one = class_method(c, k, s) == to;
    if (one) return own_name(c, to, index);
    uint32_t root = AT(c->classes, cclass_t, home).root;
    return slot_name(c, root, family_slot(c, root, s), index);
}

bool dgxt_comp_method_word(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos, uint16_t *index)
{
    if (c->mdef == NONE) return dgxt_comp_fail(c, pos, "a word of the kind method stands only in a method of a class", NULL);
    if (self_method(c) && !c->survey)
        return dgxt_comp_fail(c, pos, "a word of the kind method stands only in a method of a class whose objects the program gives", NULL);
    return method_link(c, name, len, pos, "\"", index);
}

/*
 * A method in C, or the constructor of its class, called by my or next for
 * the object of the method being compiled: laid out by its description, or,
 * with words of {*} or -options, when the call runs, the object first and
 * the options told as they come, through the name of the method in C.
 */
static bool compile_cself(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgx_tcl_command_t *d, uint32_t first, bool next)
{
    uint16_t link;
    if (!expands(c, cmd) && !has_options_word(c, cmd, first)) return dgxt_compile_cself(c, cmd, d, first, next);
    if (!dgxt_comp_phrase_fixed(c, cmd, d, first)) return false;
    return c_name(c, d, &link) && dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0) && dgxt_comp_emit8(c, DGXT_I_LIST, 1) &&
           push_word_list(c, cmd, first, 0, false) && dgxt_comp_emit8(c, DGXT_I_LIST_CONCAT, 2) && dgxt_comp_emit16(c, DGXT_I_INVOKE_X, link);
}

/*
 * The method in C my calls from the method being compiled, of a class below
 * a class in C: the method of the class in C of the name when no class whose
 * object may run this code defines one; NULL for none, my then calling the
 * method of the files, or the method in C, through the place of the name.
 */
static const dgx_tcl_command_t *my_c_method(dgxt_comp_t *c, const char *name, size_t len)
{
    const cdef_t *self = &AT(c->cdefs, cdef_t, c->mdef);
    uint32_t      home = self->cls, s;
    if (!intern(c, name, len, &s)) return NULL;
    const dgx_tcl_command_t *m = c_method(c, home, s);
    for (uint32_t k = 0; m && k < c->classes.len; k++)
        if (class_above(c, home, k) && runs_def(c, k, c->mdef) && class_method(c, k, s) != NONE) return NULL;
    return m;
}

/*
 * Whether my of a name, in the method being compiled, of a class below a
 * class in C, may call a method in C: the name leads to one for its class
 * or a class below it whose objects run the method, which defines no
 * method of the name.
 */
static bool my_reaches_c(dgxt_comp_t *c, const char *name, size_t len)
{
    uint32_t home = AT(c->cdefs, cdef_t, c->mdef).cls, s;
    if (!family_c(c, home) || !intern(c, name, len, &s)) return false;
    for (uint32_t k = 0; k < c->classes.len; k++)
        if (class_above(c, home, k) && runs_def(c, k, c->mdef) && c_method(c, k, s)) return true;
    return false;
}

/* the name of kind DGXT_NAME_NEXT that next calls the method, the constructor or the destructor of definition d by, made at its first use */
static bool next_name(dgxt_comp_t *c, uint32_t d, uint16_t *index)
{
    if (AT(c->cdefs, cdef_t, d).next == NONE) {
        if (c->names.len >= DGXT_MAX_CONSTS) return dgxt_comp_fail(c, here_pos(c), "too many names in a module (more than 65535)", NULL);
        if (!PUSH(c, c->names, cname_t, ((cname_t){NONE, NONE, DGXT_NAME_NEXT, d}))) return false;
        AT(c->cdefs, cdef_t, d).next = c->names.len - 1;
    }
    *index = (uint16_t)AT(c->cdefs, cdef_t, d).next;
    return true;
}

/*
 * next ?arg ...?, in a method, a constructor or a destructor of a class of
 * objects, as in TclOO: the method of the name, the constructor or the
 * destructor of the nearest class above the class of the definition being
 * compiled that has one, with the object, by its number; or, above them
 * all, the method or the constructor of the class in C, laid out by its
 * description. Which one is known when the module is built, as a class has
 * one base and no mixin: none is the error of TclOO then.
 */
static bool compile_next(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    const cdef_t            *m   = &AT(c->cdefs, cdef_t, c->mdef);
    uint32_t                 pos = dgxt_comp_pos(c, cmd, 0), base = AT(c->classes, cclass_t, m->cls).base, to = NONE, n = cmd->nwords - 1;
    const dgx_tcl_command_t *cd   = NULL;
    const char              *none = "no next method implementation";
    uint16_t                 link = 0; /* set before it is used; GCC 13 at -O2 does not see that */
    if (dgxt_comp_named_frame(c) && !c->survey)
        return dgxt_comp_fail(c, pos, "next stands in a method of a class whose objects a script makes, not in a script of uplevel there", NULL);
    if (m->kind == CDEF_METHOD) {
        to = class_method(c, base, m->name);
        if (to == NONE && family_c(c, m->cls)) {
            const str_t *t = &AT(c->strs, str_t, m->name);
            cd             = dgxt_cdesc_class_method(family_c(c, m->cls), t->bytes, t->len);
        }
    } else if (m->kind == CDEF_CTOR) {
        none = "no next constructor implementation";
        to   = class_special(c, base, CDEF_CTOR);
        if (to == NONE && family_c(c, m->cls)) cd = family_c(c, m->cls)->ctor;
    } else {
        none = "no next destructor implementation";
        to   = class_special(c, base, CDEF_DTOR);
    }
    if (to == NONE && !cd) return c->survey ? dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY) : dgxt_comp_fail(c, pos, none, NULL);
    if (cd) return compile_cself(c, cmd, cd, 1, true);
    if (!next_name(c, to, &link)) return false;
    if (as_list(c, cmd, 1) || n + 1 > DGXT_MAX_WORDS)
        return dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0) && dgxt_comp_emit8(c, DGXT_I_LIST, 1) && push_word_list(c, cmd, 1, 0, false) &&
               dgxt_comp_emit8(c, DGXT_I_LIST_CONCAT, 2) && dgxt_comp_emit16(c, DGXT_I_INVOKE_X, link);
    return dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0) && push_words(c, cmd, 1, 0) && dgxt_comp_emit16_8(c, DGXT_I_INVOKE, link, (uint8_t)(n + 1));
}

/*
 * What self next gives in the method, the constructor or the destructor of
 * definition m, as a list in the scratch space: the class, its name after
 * ::, and the method next calls, <constructor> or <destructor> for those;
 * nothing when next calls none.
 */
static bool self_next(dgxt_comp_t *c, const cdef_t *m)
{
    uint32_t               base = AT(c->classes, cclass_t, m->cls).base, to = NONE;
    const dgx_tcl_class_t *cb   = family_c(c, m->cls);
    const char            *what = m->kind == CDEF_CTOR ? "<constructor>" : "<destructor>", *cls = NULL;
    c->scratch.len = 0;
    if (m->kind == CDEF_METHOD) {
        const str_t *t = &AT(c->strs, str_t, m->name);
        to             = class_method(c, base, m->name);
        what           = t->bytes;
        if (to == NONE && cb && dgxt_cdesc_class_method(cb, t->bytes, t->len)) cls = cb->name;
    } else {
        to = class_special(c, base, m->kind);
        if (to == NONE && cb && m->kind == CDEF_CTOR) cls = cb->name;
    }
    if (to != NONE) cls = pool_text(c, AT(c->classes, cclass_t, AT(c->cdefs, cdef_t, to).cls).name);
    if (!cls) return true;
    if (!vec_room(c, &c->scratch, 1, strlen(cls) + 2)) return false;
    memcpy(c->scratch.data, "::", 2);
    memcpy((char *)c->scratch.data + 2, cls, strlen(cls));
    c->scratch.len = (uint32_t)strlen(cls) + 2;
    return put_element(c, what, m->kind == CDEF_METHOD ? AT(c->strs, str_t, m->name).len : strlen(what));
}

/*
 * self ?word?, in a method, a constructor or a destructor of a class of
 * objects, as in TclOO: alone or with object, the object, by the name new
 * or create gave it; with class, the class that defines the code, its name
 * after ::; with method, the name of the method, or <constructor> or
 * <destructor>; with next, what next calls there, the class and the
 * method, or the empty string for nothing. All but the object are known
 * when the module is built, constants. The other words of TclOO, of
 * filters, of chains of calls and of namespaces, are build errors.
 */
static bool compile_self(dgxt_comp_t *c, const dgxt_ccmd_t *cmd)
{
    static const char *const words[] = {"call", "caller", "class", "filter", "method", "namespace", "next", "object", "target"};
    uint32_t                 pos     = dgxt_comp_pos(c, cmd, 0);
    const cdef_t            *m       = &AT(c->cdefs, cdef_t, c->mdef);
    const char              *word;
    size_t                   len;
    if (dgxt_comp_named_frame(c) && !c->survey)
        return dgxt_comp_fail(c, pos, "self stands in a method of a class whose objects a script makes, not in a script of uplevel there", NULL);
    if (cmd->nwords == 1 || c->survey) return dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0);
    if (cmd->nwords > 2 && !expands(c, cmd)) return dgxt_comp_fail(c, pos, "wrong # args: should be \"self subcommand\"", NULL);
    if (expands(c, cmd) || !dgxt_comp_const(c, cmd, 1, &word, &len))
        return c->failed ? false : dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 1), "self: its word is written as it is", NULL);
    uint32_t i = 0;
    while (i < sizeof words / sizeof *words && strcmp(words[i], word))
        i++;
    switch (i) {
    case 2: {
        const char *cls = pool_text(c, AT(c->classes, cclass_t, m->cls).name);
        c->scratch.len  = 0;
        if (!vec_room(c, &c->scratch, 1, strlen(cls) + 2)) return false;
        memcpy(c->scratch.data, "::", 2);
        memcpy((char *)c->scratch.data + 2, cls, strlen(cls));
        return dgxt_comp_push_string(c, c->scratch.data, strlen(cls) + 2);
    }
    case 4:
        if (m->kind == CDEF_METHOD) return dgxt_comp_push_text(c, AT(c->strs, str_t, m->name).bytes, AT(c->strs, str_t, m->name).len);
        return dgxt_comp_push_string(c, m->kind == CDEF_CTOR ? "<constructor>" : "<destructor>", m->kind == CDEF_CTOR ? 13 : 12);
    case 6:
        return self_next(c, m) && dgxt_comp_push_string(c, c->scratch.data, c->scratch.len);
    case 7:
        return dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0);
    case sizeof words / sizeof *words:
        return fail_quoting(c, dgxt_comp_pos(c, cmd, 1), "bad subcommand \"", word, len,
                            "\": must be call, caller, class, filter, method, namespace, next, object, or target");
    default:
        return fail_quoting(c, dgxt_comp_pos(c, cmd, 1), "self ", word, len,
                            " is not taken: a class of a module has no filters, no namespaces and no chains of calls to tell of; self takes object, "
                            "class, method and next");
    }
}

/*
 * my name ?arg ...?, and tailcall my name ?arg ...? where tailcall ends the
 * procedure: a call of a method of the class of the object whose method
 * runs, through the name method_link() makes. my stands only in a method,
 * with the name of the method written as it is.
 */
bool dgxt_comp_my(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t first, bool tail)
{
    uint32_t pos = dgxt_comp_pos(c, cmd, first), d = c->b->depth;
    /*
     * a text compiled while the scripts run calls my by its name, which the method the text runs in takes when the call
     * runs (vm.c), as next and self; where no method runs it is the error of a command no command has
     */
    if (c->mdef == NONE && c->opts.dynamic && !tail) return call_anyway(c, cmd, first);
    if (c->mdef == NONE && c->opts.dynamic)
        return dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, 0),
                              "tailcall my stands where the method ends: not inside catch or try, nor in a body a command runs", NULL);
    if (c->mdef == NONE) return dgxt_comp_fail(c, pos, "my stands only in a method of a class", NULL);
    if (cmd->nwords < first + 2) return dgxt_comp_fail(c, pos, "wrong # args: should be \"my method ?arg ...?\"", NULL);
    const char *name;
    size_t      len;
    uint16_t    link;
    if (word_at(c, cmd->word + first + 1)->expand || !dgxt_comp_const(c, cmd, first + 1, &name, &len))
        return c->failed ? false : dgxt_comp_fail(c, dgxt_comp_pos(c, cmd, first + 1), "my: the name of the method is written as it is", NULL);
    /* my destroy, which every object a script makes has: the object called by its reference when it runs */
    if (self_method(c) && len == 7 && !memcmp(name, "destroy", 7)) {
        if (cmd->nwords != first + 2 && !c->survey) return dgxt_comp_fail(c, pos, "wrong # args: should be \"my destroy\"", NULL);
        if (tail && !c->survey)
            return dgxt_comp_fail(c, pos, "tailcall my destroy: the object goes while its method runs, which destroy may not end", NULL);
        if (dgxt_comp_named_frame(c) && !c->survey)
            return dgxt_comp_fail(c, pos, "my stands in a method of a class whose objects a script makes, not in a script of uplevel there", NULL);
        return dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0) && dgxt_comp_push_string(c, "destroy", 7) && dgxt_comp_emit8(c, DGXT_I_INVOKE_DYN, 2);
    }
    /* a method in C of the class above the family, which no class whose object may run this code defines: laid out by its description */
    const dgx_tcl_command_t *cm = self_method(c) ? my_c_method(c, name, len) : NULL;
    if (c->failed) return false;
    if (cm) {
        if (dgxt_comp_named_frame(c) && !c->survey)
            return dgxt_comp_fail(c, pos, "my stands in a method of a class whose objects a script makes, not in a script of uplevel there", NULL);
        if (!compile_cself(c, cmd, cm, first + 2, false)) return false;
        /* tailcall my of one: the method ends with its result, as the call of a command in C has no frame to leave */
        if (tail && !dgxt_comp_emit(c, DGXT_I_DONE)) return false;
        if (tail) as_result(c, d);
        return true;
    }
    /* my destroy of a family taken for one of owners, which may be one of objects */
    bool guessing = !self_method(c) && len == 7 && !memcmp(name, "destroy", 7) && kind_guessing(c);
    if (!method_link(c, name, len, dgxt_comp_pos(c, cmd, first + 1), "my: \"", &link)) {
        if (!kind_end(c, guessing) || !call_anyway(c, cmd, first) || (tail && !dgxt_comp_emit(c, DGXT_I_DONE))) return false;
        if (tail) as_result(c, d);
        return true;
    }
    uint32_t from = first + 2, n = cmd->nwords - from;
    /* a method of a class of objects gets its object first, the local 0 of the method that calls it */
    bool self = self_method(c);
    if (self && dgxt_comp_named_frame(c) && !c->survey)
        return dgxt_comp_fail(c, pos, "my stands in a method of a class whose objects a script makes, not in a script of uplevel there", NULL);
    /*
     * tailcall my of a name that leads to a method in C for a class whose object may run this code: the call, through
     * the place, and the method ends with its result, as the call of a method in C has no frame to leave
     */
    bool called = tail && self && my_reaches_c(c, name, len);
    if (c->failed) return false;
    if (tail && !called) {
        if (as_list(c, cmd, from) || n + self > DGXT_MAX_WORDS)
            return dgxt_comp_fail(c, pos, "tailcall my: the words of the method are written one by one, with no {*}", NULL);
        if ((self && !dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0)) || !push_words(c, cmd, from, 0) ||
            !dgxt_comp_emit16_8(c, DGXT_I_TAILCALL, link, (uint8_t)(n + self)))
            return false;
        as_result(c, d);
        return true;
    }
    bool ok;
    if (as_list(c, cmd, from) || n + self > DGXT_MAX_WORDS) {
        if (self && (!dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0) || !dgxt_comp_emit8(c, DGXT_I_LIST, 1))) return false;
        ok = push_word_list(c, cmd, from, 0, false) && (!self || dgxt_comp_emit8(c, DGXT_I_LIST_CONCAT, 2)) &&
             dgxt_comp_emit16(c, DGXT_I_INVOKE_X, link);
    } else
        ok = (!self || dgxt_comp_emit8(c, DGXT_I_LOAD_L, 0)) && push_words(c, cmd, from, 0) &&
             dgxt_comp_emit16_8(c, DGXT_I_INVOKE, link, (uint8_t)(n + self));
    if (!ok || !called) return ok;
    if (!dgxt_comp_emit(c, DGXT_I_DONE)) return false;
    as_result(c, d);
    return true;
}

/* ---- Declarations ---- */

/*
 * A declaration, a command a line declare of the descriptions describes:
 * it stands at the top level of a file, after the class it is of, the one
 * the last oo::class create above it creates, and runs only now. Its words
 * are written as they are and checked by the kinds of the description:
 * a method the class exports, a name a declaration of the file gives to a
 * set of names, a member of an enum. What it says goes to dgx_tclc -p, with
 * the numbers of the methods and the members, and nowhere else.
 */

/* a name a set of the declarations of file f holds, NONE for none: in dnames, the text of the set and the name */
static uint32_t decl_name(const dgxt_comp_t *c, uint32_t f, const char *set, uint32_t name)
{
    for (uint32_t i = 0; i < c->dnames.len; i++) {
        const dname_t *d = &AT(c->dnames, dname_t, i);
        if (d->file == f && d->name == name && !strcmp(d->set, set)) return i;
    }
    return NONE;
}

/* a value of a declaration for -p: a text of the pool, a number, or a method by its definition */
static bool decl_value(dgxt_comp_t *c, uint8_t kind, uint32_t value)
{
    return PUSH(c, c->dvals, dval_t, ((dval_t){kind, value}));
}

static bool enum_number(dgxt_comp_t *c, const dgxt_tcmd_enum_t *e, const char *text, size_t len, uint32_t pos, int32_t *number);

/* word i of declaration cmd, of the kind of word w of its description, checked, and its value kept */
static bool decl_word(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, uint32_t i, const dgxt_tcmd_dword_t *w)
{
    uint32_t pos = dgxt_comp_pos(c, cmd, i), s, k = c->last_class;
    if (!literal_word(c, cmd->word + i, "a word of a declaration", &s)) return false;
    const str_t *t = &AT(c->strs, str_t, s);
    dgxt_num_t   num;
    switch (w->kind) {
    case DGXT_DECL_INT:
        if (dgxt_num_parse(t->bytes, t->len, &num) != DGXT_NUM_INT)
            return fail_quoting(c, pos, "expected integer but got \"", t->bytes, t->len, "\"");
        return decl_value(c, DVAL_NUMBER, (uint32_t)num.i);
    case DGXT_DECL_ENUM:
        for (uint32_t j = 0; j < w->nvalues; j++)
            if (strlen(w->values[j]) == t->len && !memcmp(w->values[j], t->bytes, t->len)) return decl_value(c, DVAL_NUMBER, j);
        if (err_begin(c, pos)) {
            err_put(c, "bad ", 4);
            err_put(c, w->name, strlen(w->name));
            err_put(c, " \"", 2);
            err_put(c, t->bytes, t->len);
            err_put(c, "\": must be ", 11);
            for (uint32_t j = 0; j < w->nvalues; j++) {
                if (j) err_put(c, w->nvalues > 2 ? ", " : " ", w->nvalues > 2 ? 2 : 1);
                if (j && j + 1 == w->nvalues) err_put(c, "or ", 3);
                err_put(c, w->values[j], strlen(w->values[j]));
            }
        }
        return false;
    case DGXT_DECL_NUMBERS: {
        int32_t number;
        return enum_number(c, &c->opts.cmds->enums[w->e], t->bytes, t->len, pos, &number) && decl_value(c, DVAL_NUMBER, (uint32_t)number);
    }
    case DGXT_DECL_METHOD: {
        uint32_t d = class_method(c, k, s);
        if (d == NONE && w->set && decl_name(c, c->file, w->set, s) != NONE) return decl_value(c, DVAL_TEXT, s);
        const char *cls = pool_text(c, AT(c->classes, cclass_t, k).name);
        if (d == NONE && w->set)
            return dgxt_comp_fail(c, pos, "\"", t->bytes, "\" is no method of class \"", cls, "\" and no ", w->set, " of the file", NULL);
        if (d == NONE) return dgxt_comp_fail(c, pos, "\"", t->bytes, "\" is no method of class \"", cls, "\"", NULL);
        if (!class_exports(c, k, s)) return dgxt_comp_fail(c, pos, "\"", t->bytes, "\" is a method class \"", cls, "\" does not export", NULL);
        return decl_value(c, DVAL_METHOD, d);
    }
    case DGXT_DECL_NEW:
        if (decl_name(c, c->file, w->set, s) != NONE) return dgxt_comp_fail(c, pos, w->set, " \"", t->bytes, "\" is given twice in the file", NULL);
        if (class_method(c, k, s) != NONE)
            return dgxt_comp_fail(c, pos, w->set, " \"", t->bytes, "\" is the name of a method of class \"",
                                  pool_text(c, AT(c->classes, cclass_t, k).name), "\"", NULL);
        if (!t->len || dgxt_num_parse(t->bytes, t->len, &num) != DGXT_NUM_NONE)
            return dgxt_comp_fail(c, pos, w->set, " \"", t->bytes, "\" is no name", NULL);
        return PUSH(c, c->dnames, dname_t, ((dname_t){c->file, w->set, s})) && decl_value(c, DVAL_TEXT, s);
    case DGXT_DECL_NAME:
        if (decl_name(c, c->file, w->set, s) == NONE)
            return dgxt_comp_fail(c, pos, "\"", t->bytes, "\" is no ", w->set, " the file gives before", NULL);
        return decl_value(c, DVAL_TEXT, s);
    default:
        return decl_value(c, DVAL_TEXT, s);
    }
}

/* a declaration described by d: at the top level of a file, after a class; nothing of it runs */
static bool compile_declaration(dgxt_comp_t *c, const dgxt_ccmd_t *cmd, const dgxt_tcmd_decl_t *d)
{
    uint32_t   pos = dgxt_comp_pos(c, cmd, 0);
    builder_t *b   = c->b;
    if (cmd->depth || b->outer || b->kind != DGXT_BLOCK_SCRIPT || c->opts.root != DGXT_BLOCK_SCRIPT || c->opts.uncompiled || c->line_fixed != NONE)
        return dgxt_comp_fail(c, pos, d->name, " stands only at the top level of a file", NULL);
    if (c->last_class == NONE)
        return dgxt_comp_fail(c, pos, d->name, ": a declaration is of the class oo::class create makes above it in the file, and there is none",
                              NULL);
    uint32_t fixed = d->nwords - (d->nwords && d->words[d->nwords - 1].rest), given = cmd->nwords - 1;
    if (given < fixed || (given > fixed && fixed == d->nwords)) {
        if (err_begin(c, pos)) {
            err_put(c, "wrong # args: should be \"", 25);
            err_put(c, d->name, strlen(d->name));
            for (uint32_t i = 0; i < d->nwords; i++) {
                err_put(c, " ", 1);
                if (d->words[i].rest) err_put(c, "?", 1);
                err_put(c, d->words[i].name, strlen(d->words[i].name));
                if (d->words[i].rest) err_put(c, " ...?", 5);
            }
            err_put(c, "\"", 1);
        }
        return false;
    }
    uint32_t first = c->dvals.len, sight = c->sight;
    c->sight = c->last_class;
    bool ok  = true;
    for (uint32_t i = 1; ok && i < cmd->nwords; i++)
        ok = decl_word(c, cmd, i, &d->words[i - 1 < fixed ? i - 1 : fixed]);
    c->sight = sight;
    return ok && PUSH(c, c->cdecls, cdecl_t, ((cdecl_t){d, c->last_class, first, c->dvals.len - first})) &&
           (cmd->discard || dgxt_comp_emit(c, DGXT_I_PUSH_EMPTY));
}

/* ---- The tables of the classes ---- */

/* the flags of the block of the method of definition d: its class, DGXT_METHOD_* */
static uint16_t method_parent(const dgxt_comp_t *c, uint32_t d)
{
    const cdef_t   *m  = &AT(c->cdefs, cdef_t, d);
    const cclass_t *cl = &AT(c->classes, cclass_t, m->cls);
    if (family_slot(c, cl->root, m->name) != NONE) return (uint16_t)(cl->number | DGXT_METHOD_SLOT);
    return (uint16_t)(cl->number | (class_exports(c, m->cls, m->name) ? DGXT_METHOD_EXPORT : 0));
}

/* whether KEEP names a class, or all names, for the program to find it by its name in a module without lines */
static bool class_kept(const dgxt_comp_t *c, uint32_t name)
{
    const str_t *t = &AT(c->strs, str_t, name);
    if (!c->opts.nolines || c->opts.all_names) return true;
    for (uint32_t i = 0; i < c->opts.nkeep; i++) {
        const char *k = c->opts.keep[i];
        if (!strcmp(k, "ALL")) return true;
        while (k[0] == ':' && k[1] == ':')
            k += 2;
        if (strlen(k) == t->len && !memcmp(k, t->bytes, t->len)) return true;
    }
    return false;
}

/* the class of number num */
static uint32_t class_numbered(const dgxt_comp_t *c, uint32_t num)
{
    for (uint32_t i = 0; i < c->classes.len; i++)
        if (AT(c->classes, cclass_t, i).number == num) return i;
    return NONE;
}

/*
 * The constants of the names of the classes kept, those of objects always,
 * as a call finds such a class by its name when it runs; of the names of
 * the places of the families of objects; and the procedures of the places,
 * which a module numbers below DGXT_SLOT_C.
 */
static bool class_consts(dgxt_comp_t *c)
{
    for (uint32_t i = 0; i < c->classes.len; i++) {
        cclass_t *cl = &AT(c->classes, cclass_t, i);
        uint16_t  k  = DGXT_NONE16;
        if ((cl->objects || class_kept(c, cl->name)) && !str_const(c, cl->name, &k)) return false;
        AT(c->classes, cclass_t, i).konst = k;
    }
    for (uint32_t i = 0; i < c->cslots.len; i++) {
        uint16_t k;
        if (AT(c->classes, cclass_t, AT(c->cslots, cslot_t, i).root).objects && !str_const(c, AT(c->cslots, cslot_t, i).name, &k)) return false;
    }
    for (uint32_t i = 0; i < c->cslots.len; i++)
        for (uint32_t k = 0; k < c->classes.len; k++) {
            const cslot_t *s = &AT(c->cslots, cslot_t, i);
            if (AT(c->classes, cclass_t, k).root != s->root) continue;
            uint32_t d = class_method(c, k, s->name);
            if (d != NONE && AT(c->cdefs, cdef_t, d).proc >= DGXT_SLOT_C)
                return dgxt_comp_fail(c, 0, "too many procedures in a module with classes (more than 32767)", NULL);
            if (s->cname != NONE && s->cname >= DGXT_SLOT_C)
                return dgxt_comp_fail(c, 0, "too many names in a module with classes below classes in C (more than 32767)", NULL);
        }
    return true;
}

/* the room of the tables of the classes, from *off on: the records, then each class's first values and places */
static uint32_t class_room(dgxt_comp_t *c, uint64_t *off)
{
    uint32_t at = align(off, 4);
    *off += (uint64_t)c->classes.len * sizeof(dgxt_class_t);
    for (uint32_t num = 0; num < c->classes.len; num++) {
        cclass_t *cl  = &AT(c->classes, cclass_t, class_numbered(c, num));
        cl->at_params = cl->objects ? 0 : align(off, 4);
        if (!cl->objects) *off += (uint64_t)cl->nparams * 4u;
        uint32_t nslots = family_slots(c, cl->root);
        cl->at_slots    = align(off, 2);
        *off += 2u * (uint64_t)nslots + (nslots + 7u) / 8u;
        cl->at_names = cl->objects ? align(off, 2) : 0;
        if (cl->objects) *off += 2u * (uint64_t)nslots;
    }
    return at;
}

/* the procedure of the constructor, CDEF_CTOR, or the destructor of class k, DGXT_NONE16 for none */
static uint16_t class_special_link(const dgxt_comp_t *c, uint32_t k, uint8_t kind)
{
    uint32_t d = class_special(c, k, kind);
    return d == NONE ? DGXT_NONE16 : (uint16_t)AT(c->cdefs, cdef_t, d).proc;
}

/* the first value of variable i of class k: the last its constructor gives it, else that of its base, else 0 */
static int32_t class_value(const dgxt_comp_t *c, uint32_t k, uint32_t i)
{
    for (uint32_t n = 0; k != NONE && n <= c->classes.len; k = AT(c->classes, cclass_t, k).base, n++) {
        bool    given = false;
        int32_t value = 0;
        for (uint32_t j = 0; j < c->csets.len; j++) {
            const cset_t *v = &AT(c->csets, cset_t, j);
            if (v->cls == k && v->number == i) given = true, value = v->value;
        }
        if (given) return value;
    }
    return 0;
}

static void class_write(const dgxt_comp_t *c, uint8_t *mod, uint32_t at)
{
    for (uint32_t num = 0; num < c->classes.len; num++) {
        uint32_t        k      = class_numbered(c, num);
        const cclass_t *cl     = &AT(c->classes, cclass_t, k);
        uint32_t        nslots = family_slots(c, cl->root);
        /* a class below a class in C names the constructor in C for its base */
        uint16_t base  = cl->cbase ? (uint16_t)cl->cbase_link : cl->base == NONE ? DGXT_NONE16 : (uint16_t)AT(c->classes, cclass_t, cl->base).number;
        dgxt_class_t r = {.name    = (uint16_t)cl->konst,
                          .base    = base,
                          .flags   = (uint8_t)(cl->objects ? DGXT_CLASS_OBJECTS | (cl->cbase ? DGXT_CLASS_BASE_C : 0) : DGXT_CLASS_OWNER),
                          .nparams = (uint8_t)cl->nparams,
                          .nslots  = (uint16_t)nslots,
                          .params  = cl->at_params,
                          .slots   = cl->at_slots,
                          .ctor    = cl->objects ? class_special_link(c, k, CDEF_CTOR) : DGXT_NONE16,
                          .dtor    = cl->objects ? class_special_link(c, k, CDEF_DTOR) : DGXT_NONE16,
                          .names   = cl->at_names};
        memcpy(mod + at + sizeof r * num, &r, sizeof r);
        for (uint32_t i = 0; cl->objects && i < c->cslots.len; i++) {
            const cslot_t *sl = &AT(c->cslots, cslot_t, i);
            if (sl->root != cl->root) continue;
            uint16_t name = (uint16_t)AT(c->strs, str_t, sl->name).konst;
            memcpy(mod + cl->at_names + 2u * family_slot(c, cl->root, sl->name), &name, 2);
        }
        for (uint32_t i = 0; !cl->objects && i < cl->nparams; i++) {
            int32_t value = class_value(c, k, i);
            memcpy(mod + cl->at_params + 4u * i, &value, 4);
        }
        uint8_t *bits = mod + cl->at_slots + 2u * nslots;
        for (uint32_t i = 0, slot = 0; i < c->cslots.len; i++) {
            const cslot_t *s = &AT(c->cslots, cslot_t, i);
            if (s->root != cl->root) continue;
            uint32_t d = class_method(c, k, s->name);
            uint16_t p = d == NONE ? DGXT_NONE16 : (uint16_t)AT(c->cdefs, cdef_t, d).proc;
            /* the method in C of the name, which no class of the files from k up defines */
            if (d == NONE && s->cname != NONE) p = (uint16_t)(DGXT_SLOT_C | s->cname);
            memcpy(mod + cl->at_slots + 2u * slot, &p, 2);
            if (p != DGXT_NONE16 && class_exports(c, k, s->name)) bits[slot / 8] |= (uint8_t)(1u << slot % 8);
            slot++;
        }
    }
}

/* ---- The lines of dgx_tclc -p ---- */

/* a line being made: its text in scratch */
static void line_put(dgxt_comp_t *c, const char *text, size_t len)
{
    if (!vec_room(c, &c->scratch, 1, len + 1)) return;
    memcpy((char *)c->scratch.data + c->scratch.len, text, len);
    c->scratch.len += (uint32_t)len;
}

static void line_element(dgxt_comp_t *c, const char *text, size_t len)
{
    if (c->scratch.len) line_put(c, " ", 1);
    dgxt_quote_t q = dgxt_quote_scan(text, len, !c->scratch.len);
    size_t       n = dgxt_quote_write(text, len, q, !c->scratch.len, NULL);
    if (!vec_room(c, &c->scratch, 1, n + 1)) return;
    dgxt_quote_write(text, len, q, !c->scratch.len, (char *)c->scratch.data + c->scratch.len);
    c->scratch.len += (uint32_t)n;
}

static void line_number(dgxt_comp_t *c, int32_t n)
{
    char buf[DGXT_NUM_TEXT_MAX];
    line_element(c, buf, dgxt_num_int_text(n, buf));
}

static void line_pool(dgxt_comp_t *c, uint32_t s)
{
    line_element(c, AT(c->strs, str_t, s).bytes, AT(c->strs, str_t, s).len);
}

static void line_end(dgxt_comp_t *c)
{
    if (!c->failed) c->opts.classes(c->opts.classes_arg, c->scratch.data, c->scratch.len);
    c->scratch.len = 0;
}

/*
 * The lines of -p of the classes, class by class in the order of their
 * numbers: class, its name, number and base; method, the class, the name,
 * the procedure and 1 or 0 for exported, for each method an object of the
 * class has, in the order the files define the names; variable, the class, the
 * name, its number in the owner and its first value, for each variable of
 * the object, those of the base first; field, the class, the name and the
 * number of the field, for each field the class declares; then each
 * declaration, declare, the class, its name and its words, a method as
 * its procedure, a member of an enum as its number.
 */
static void tell_classes(dgxt_comp_t *c)
{
    if (!c->opts.classes) return;
    c->scratch.len = 0;
    for (uint32_t num = 0; num < c->classes.len; num++) {
        uint32_t        k  = class_numbered(c, num);
        const cclass_t *cl = &AT(c->classes, cclass_t, k);
        line_element(c, "class", 5);
        line_pool(c, cl->name);
        line_number(c, (int32_t)num);
        if (cl->cbase) line_element(c, cl->cbase->name, strlen(cl->cbase->name));
        else if (cl->base == NONE) line_element(c, "", 0);
        else line_pool(c, AT(c->classes, cclass_t, cl->base).name);
        line_end(c);
        /* each name of a method of k or of a class above it once, in the order the files define them */
        for (uint32_t i = 0; i < c->cdefs.len; i++) {
            const cdef_t *d    = &AT(c->cdefs, cdef_t, i);
            bool          seen = d->kind != CDEF_METHOD || !class_above(c, d->cls, k);
            for (uint32_t j = 0; j < i && !seen; j++) {
                const cdef_t *e = &AT(c->cdefs, cdef_t, j);
                seen            = e->kind == CDEF_METHOD && e->name == d->name && class_above(c, e->cls, k);
            }
            if (seen) continue;
            uint32_t to = class_method(c, k, d->name);
            line_element(c, "method", 6);
            line_pool(c, cl->name);
            line_pool(c, d->name);
            line_number(c, (int32_t)AT(c->cdefs, cdef_t, to).proc);
            line_number(c, class_exports(c, k, d->name));
            line_end(c);
        }
        /* the first values of the variables of an owner: an object a script makes has its constructor */
        for (uint32_t i = 0; !cl->objects && i < cl->nparams; i++) {
            line_element(c, "variable", 8);
            line_pool(c, cl->name);
            line_pool(c, AT(c->cparams, cparam_t, cl->params + i).name);
            line_number(c, (int32_t)i);
            line_number(c, class_value(c, k, i));
            line_end(c);
        }
        for (uint32_t i = 0; i < cl->nvars; i++) {
            const cvar_t *v = &AT(c->cvars, cvar_t, cl->vars + i);
            if (v->form != DGXT_CFORM_FIELD) continue;
            line_element(c, "field", 5);
            line_pool(c, cl->name);
            line_pool(c, v->name);
            line_number(c, (int32_t)v->number);
            line_end(c);
        }
    }
    for (uint32_t i = 0; i < c->cdecls.len; i++) {
        const cdecl_t *d = &AT(c->cdecls, cdecl_t, i);
        line_element(c, "declare", 7);
        line_pool(c, AT(c->classes, cclass_t, d->cls).name);
        line_element(c, d->decl->name, strlen(d->decl->name));
        for (uint32_t j = 0; j < d->count; j++) {
            const dval_t *v = &AT(c->dvals, dval_t, d->first + j);
            if (v->kind == DVAL_TEXT) line_pool(c, v->value);
            else if (v->kind == DVAL_NUMBER) line_number(c, (int32_t)v->value);
            else line_number(c, (int32_t)AT(c->cdefs, cdef_t, v->value).proc);
        }
        line_end(c);
    }
}

/* ---- The module --------------------------------------------------------- */

static uint32_t align(uint64_t *off, uint32_t to)
{
    *off = (*off + to - 1) & ~(uint64_t)(to - 1);
    return (uint32_t)*off;
}

/* string s at the next offset divisible by 4, unless it lies somewhere already */
static void place_str(dgxt_comp_t *c, uint32_t s, uint64_t *off)
{
    str_t *t = &AT(c->strs, str_t, s);
    if (t->offset) return;
    t->offset = align(off, 4);
    *off += sizeof(dgxt_ustr_t) + t->len + 1u;
}

static void write_str(uint8_t *mod, const str_t *s)
{
    dgxt_ustr_t  u = {.len = s->len};
    dgxt_num_t   num;
    dgxt_value_t v;
    dgxt_num_parse(s->bytes, s->len, &num);
    if (dgxt_exact_number(s->bytes, s->len, &v)) u.exact = v.kind;
    u.num = (uint8_t)(num.kind + 1);
    if (num.kind == DGXT_NUM_INT) u.i = num.i;
    else if (num.kind == DGXT_NUM_FLOAT) u.f = num.f;
    memcpy(mod + s->offset, &u, sizeof u);
    memcpy(mod + s->offset + sizeof u, s->bytes, s->len);
}

/* whether KEEP names the procedure of string s, ::s as well, for the program to find it by its name */
static bool kept_name(const dgxt_comp_t *c, const str_t *t)
{
    for (uint32_t i = 0; i < c->opts.nkeep; i++) {
        const char *k = c->opts.keep[i];
        while (k[0] == ':' && k[1] == ':')
            k += 2;
        if (strlen(k) == t->len && !memcmp(k, t->bytes, t->len)) return true;
    }
    return false;
}

/* the string of a name without its leading ::, which names what it names; NONE when the module holds no such string */
static uint32_t bare_name(const dgxt_comp_t *c, uint32_t s)
{
    const str_t *t = &AT(c->strs, str_t, s);
    if (t->len < 2 || t->bytes[0] != ':' || t->bytes[1] != ':') return s;
    size_t skip = 0;
    while (skip + 1 < t->len && t->bytes[skip] == ':' && t->bytes[skip + 1] == ':')
        skip += 2;
    return find_str(c, t->bytes + skip, t->len - skip);
}

/*
 * The names of the procedures and of the records of names, made constants
 * now, after those the code names: in a module without lines a procedure
 * that no name reaches when the module runs keeps none, and the module
 * calls it by its number (DGXT_NAME_OWN). A procedure keeps its name when
 * the module holds the name as a value, a text a command may take for a
 * command to call; when KEEP names it; when it is a procedure of a module
 * given, which the module defines again for all; when the module defines
 * it twice; and every procedure when the module may look for one by a name
 * it makes when it runs, or KEEP keeps all, or the module is a library of
 * others or a text compiled while the scripts run, or it keeps its text.
 */
static bool name_consts(dgxt_comp_t *c)
{
    uint32_t n   = c->strs.len;
    bool     all = !c->opts.nolines || c->opts.source || c->opts.all_names || c->all_names;
    for (uint32_t i = 0; i < c->opts.nkeep; i++)
        all = all || !strcmp(c->opts.keep[i], "ALL") || !strcmp(c->opts.keep[i], "CORE");
    /* every name kept: no need to look at the values */
    uint8_t *value = n && !all ? dgxt_alloc(c->m, n) : NULL;
    if (n && !all && !value) return oom(c);
    for (uint32_t i = 0; value && i < n; i++)
        value[i] = AT(c->strs, str_t, i).konst != NONE;
    for (uint32_t i = 0; value && i < c->lists.len; i++) {
        const lst_t *l = &AT(c->lists, lst_t, i);
        if (l->konst == NONE) continue;
        value[l->text] = 1;
        for (uint32_t j = 0; j < l->count; j++)
            value[AT(c->items, uint32_t, l->first + j)] = 1;
    }
    /* ::f names what f names */
    for (uint32_t i = 0; value && i < n; i++) {
        uint32_t bare = value[i] ? bare_name(c, i) : NONE;
        if (bare != NONE && bare < n) value[bare] = 1;
    }
    bool ok = true;
    for (uint32_t i = 0; ok && i < c->procs.len; i++) {
        cproc_t *p = &AT(c->procs, cproc_t, i);
        /* a method is found by no name: it keeps one only for the messages, as every name is kept */
        bool named = all || (p->mdef == NONE && (value[p->name] || ext_is(c, p->name, true) || kept_name(c, &AT(c->strs, str_t, p->name))));
        for (uint32_t j = 0; !named && p->mdef == NONE && j < c->procs.len; j++)
            named = j != i && AT(c->procs, cproc_t, j).name == p->name && AT(c->procs, cproc_t, j).mdef == NONE;
        uint16_t k = DGXT_NONE16;
        ok         = !named || str_const(c, p->name, &k);
        /* the block of a procedure left out has no name, and the string of the procedure says so: NONE as its constant */
        AT(c->blocks, cblock_t, p->block).name = named ? k : NONE;
        p->nameless                            = !named;
    }
    for (uint32_t i = 0; ok && i < c->names.len; i++) {
        cname_t *e = &AT(c->names, cname_t, i);
        /* a name of a method by its number, or of a place, has no text: that of a method gets its procedure now */
        if (e->str == NONE) {
            if (e->kind == DGXT_NAME_OWN || e->kind == DGXT_NAME_NEXT) e->sig = AT(c->cdefs, cdef_t, e->sig).proc;
            e->konst = DGXT_NONE16;
            continue;
        }
        /* a call written ::f calls f */
        uint32_t own = NONE, bare = !all && e->kind == DGXT_NAME_COMMAND ? bare_name(c, e->str) : NONE;
        for (uint32_t j = 0; bare != NONE && own == NONE && j < c->procs.len; j++)
            if (AT(c->procs, cproc_t, j).nameless && AT(c->procs, cproc_t, j).mdef == NONE && AT(c->procs, cproc_t, j).name == bare) own = j;
        if (own != NONE) {
            e->kind  = DGXT_NAME_OWN;
            e->sig   = own;
            e->konst = DGXT_NONE16;
            continue;
        }
        /* none when the constant cannot be made, and the compiling fails */
        uint16_t k = DGXT_NONE16;
        ok         = str_const(c, e->str, &k);
        e->konst   = k;
    }
    if (value) dgxt_free(c->m, value, n);
    return ok;
}

static bool layout(dgxt_comp_t *c, uint8_t **module, size_t *size)
{
    if (!name_consts(c) || !class_consts(c)) return false;
    for (uint32_t i = 0; i < c->consts.len; i++) {
        konst_t k = AT(c->consts, konst_t, i);
        if (k.kind == DGXT_CONST_STR) AT(c->strs, str_t, k.ref).used = true;
        else if (k.kind == DGXT_CONST_LIST) {
            lst_t *l                         = &AT(c->lists, lst_t, k.ref);
            AT(c->strs, str_t, l->text).used = true;
            for (uint32_t j = 0; j < l->count; j++)
                AT(c->strs, str_t, AT(c->items, uint32_t, l->first + j)).used = true;
        }
    }

    uint64_t off       = sizeof(dgxt_header_t);
    uint32_t at_consts = (uint32_t)off;
    off += (uint64_t)c->consts.len * 4;
    uint32_t at_names = align(&off, 4);
    off += (uint64_t)c->names.len * sizeof(dgxt_name_t);
    uint32_t at_blocks = align(&off, 4);
    off += (uint64_t)c->blocks.len * sizeof(dgxt_block_t);
    /* the lines and the text of each block, in a module that keeps either */
    bool debug = !c->opts.nolines;
    for (uint32_t i = 0; !debug && i < c->blocks.len; i++)
        debug = AT(c->blocks, cblock_t, i).source != NONE;
    uint32_t at_debug = debug ? align(&off, 4) : 0;
    if (debug) off += (uint64_t)c->blocks.len * sizeof(dgxt_bdebug_t);
    uint32_t at_procs = align(&off, 4);
    off += (uint64_t)c->procs.len * 2;
    uint32_t at_decls = align(&off, 4);
    off += (uint64_t)c->udecls.len * sizeof(dgxt_decl_t);
    uint32_t at_classes = class_room(c, &off);
    /*
     * The constants lie in the order of their numbers, which the check of a
     * module holds to, so that a string or a list a light context keeps is
     * found by its offset (dgxt_light_begin()): a list is followed by its
     * text and its elements that are no string constants and lie nowhere
     * yet. The record of a block of code holds its number.
     */
    uint32_t ncode = 0;
    for (uint32_t i = 0; i < c->consts.len; i++)
        ncode += AT(c->consts, konst_t, i).kind == DGXT_CONST_CODE;
    uint32_t *code_at = ncode ? dgxt_alloc(c->m, ncode * sizeof *code_at) : NULL;
    if (ncode && !code_at) return oom(c);
    ncode = 0;
    for (uint32_t i = 0; i < c->consts.len; i++) {
        konst_t k = AT(c->consts, konst_t, i);
        if (k.kind == DGXT_CONST_STR) place_str(c, k.ref, &off);
        else if (k.kind == DGXT_CONST_LIST) {
            lst_t *l  = &AT(c->lists, lst_t, k.ref);
            l->offset = align(&off, 4);
            off += sizeof(dgxt_ulist_t) + (uint64_t)l->count * 4;
            if (AT(c->strs, str_t, l->text).konst == NONE) place_str(c, l->text, &off);
            for (uint32_t j = 0; j < l->count; j++) {
                uint32_t item = AT(c->items, uint32_t, l->first + j);
                if (AT(c->strs, str_t, item).konst == NONE) place_str(c, item, &off);
            }
        } else if (k.kind == DGXT_CONST_CELLS) {
            ccells_t *set = &AT(c->cellsets, ccells_t, k.ref);
            set->offset   = align(&off, 4);
            off += 4 + (uint64_t)set->count * sizeof(dgxt_ucell_t);
        } else {
            code_at[ncode++] = align(&off, 4);
            off += 4;
        }
    }
    for (uint32_t i = 0; i < c->blocks.len; i++)
        AT(c->blocks, cblock_t, i).proc = NONE;
    for (uint32_t i = 0; i < c->procs.len; i++)
        AT(c->blocks, cblock_t, AT(c->procs, cproc_t, i).block).proc = i;
    /* the code of each block, then the default values of its parameters, the names of its locals and its ranges */
    for (uint32_t i = 0; i < c->blocks.len; i++) {
        cblock_t *b = &AT(c->blocks, cblock_t, i);
        b->at_code  = align(&off, 4);
        off += b->code.len;
        align(&off, 4);
        off += (uint64_t)b->ranges.len * sizeof(dgxt_range_t) + (uint64_t)b->locals.len * 2;
        if (b->proc != NONE) off += (uint64_t)AT(c->procs, cproc_t, b->proc).nparams * 2;
        b->at_lines = align(&off, 4);
        if (!c->opts.nolines) off += (uint64_t)b->lines.len * sizeof(dgxt_line_t);
        b->at_cmds = align(&off, 4);
        off += (uint64_t)b->cmds.len * sizeof(dgxt_cmdmap_t);
    }
    align(&off, 4);
    uint8_t *mod = off > UINT32_MAX || off > SIZE_MAX ? NULL : dgxt_alloc(c->m, (size_t)off);
    if (!mod) {
        if (code_at) dgxt_free(c->m, code_at, ncode * sizeof *code_at);
        return oom(c);
    }
    memset(mod, 0, (size_t)off);
    dgxt_header_t h = {.version  = DGXT_VERSION,
                       .nscripts = (uint16_t)(c->opts.root == DGXT_BLOCK_SCRIPT ? c->nfiles : 0),
                       .size     = (uint32_t)off,
                       .flags    = c->opts.nolines ? DGXT_UNIT_NOLINES : 0,
                       .consts   = at_consts,
                       .nconsts  = c->consts.len,
                       .names    = at_names,
                       .nnames   = c->names.len,
                       .blocks   = at_blocks,
                       .nblocks  = c->blocks.len,
                       .debug    = at_debug,
                       .procs    = at_procs,
                       .nprocs   = c->procs.len,
                       .decls    = at_decls,
                       .ndecls   = c->udecls.len,
                       .classes  = at_classes,
                       .nclasses = c->classes.len};
    memcpy(h.magic, DGXT_MAGIC, 4);
    memcpy(mod, &h, sizeof h);

    uint32_t ncodes = ncode;
    ncode           = 0;
    for (uint32_t i = 0; i < c->consts.len; i++) {
        konst_t  k = AT(c->consts, konst_t, i);
        uint32_t e;
        if (k.kind == DGXT_CONST_STR) e = AT(c->strs, str_t, k.ref).offset;
        else if (k.kind == DGXT_CONST_LIST) e = AT(c->lists, lst_t, k.ref).offset;
        else if (k.kind == DGXT_CONST_CELLS) {
            /* the count, then the cells */
            const ccells_t *set = &AT(c->cellsets, ccells_t, k.ref);
            e                   = set->offset;
            memcpy(mod + e, &set->count, 4);
            memcpy(mod + e + 4, &AT(c->cells, dgxt_ucell_t, set->first), set->count * sizeof(dgxt_ucell_t));
        } else {
            /* a block of code: a record holding its number */
            e = code_at[ncode++];
            memcpy(mod + e, &k.ref, 4);
        }
        e |= k.kind;
        memcpy(mod + at_consts + 4 * i, &e, 4);
    }
    if (code_at) dgxt_free(c->m, code_at, ncodes * sizeof *code_at);
    for (uint32_t i = 0; i < c->names.len; i++) {
        cname_t     n = AT(c->names, cname_t, i);
        dgxt_name_t r = {(uint16_t)n.konst, n.kind, 0, n.sig};
        memcpy(mod + at_names + sizeof r * i, &r, sizeof r);
    }
    if (c->udecls.len) memcpy(mod + at_decls, c->udecls.data, c->udecls.len * sizeof(dgxt_decl_t));
    class_write(c, mod, at_classes);
    for (uint32_t i = 0; i < c->strs.len; i++)
        if (AT(c->strs, str_t, i).used) write_str(mod, &AT(c->strs, str_t, i));
    for (uint32_t i = 0; i < c->lists.len; i++) {
        lst_t *l = &AT(c->lists, lst_t, i);
        if (l->konst == NONE) continue;
        dgxt_ulist_t r = {l->count, (int32_t)(AT(c->strs, str_t, l->text).offset - l->offset)};
        memcpy(mod + l->offset, &r, sizeof r);
        for (uint32_t j = 0; j < l->count; j++) {
            int32_t item = (int32_t)(AT(c->strs, str_t, AT(c->items, uint32_t, l->first + j)).offset - l->offset);
            memcpy(mod + l->offset + sizeof r + 4 * j, &item, 4);
        }
    }
    /* without lines the table of each block is left out, and its line is 0 */
    uint32_t keep = c->opts.nolines ? 0 : 1;
    for (uint32_t i = 0; i < c->blocks.len; i++) {
        cblock_t      *b = &AT(c->blocks, cblock_t, i);
        const cproc_t *p = b->proc != NONE ? &AT(c->procs, cproc_t, b->proc) : NULL;
        dgxt_block_t   r = {.code    = b->at_code,
                            .size    = (uint16_t)b->code.len,
                            .stack   = (uint16_t)b->stack,
                            .nranges = (uint16_t)b->ranges.len,
                            .parent  = p && p->mdef != NONE ? method_parent(c, p->mdef)
                                     : b->parent == NONE    ? DGXT_NONE16
                                                            : (uint16_t)b->parent,
                            .name    = b->name == NONE ? DGXT_NONE16 : (uint16_t)b->name,
                            .file    = (uint16_t)b->file,
                            .kind    = b->kind,
                            .nlocals = b->nlocals,
                            .nparams = p ? p->nparams : 0,
                            .flags   = p ? p->flags : 0};
        /* a body or an expression of a frame the compiler does not know */
        if (b->named) r.flags = DGXT_BLOCK_NAMED;
        memcpy(mod + at_blocks + sizeof r * i, &r, sizeof r);
        if (b->code.len) memcpy(mod + b->at_code, b->code.data, b->code.len);
        uint32_t at = (b->at_code + b->code.len + 3u) & ~3u;
        if (p && p->nparams) memcpy(mod + at, &AT(c->defaults, uint16_t, p->defaults), p->nparams * 2u);
        at += p ? p->nparams * 2u : 0u;
        if (b->locals.len) memcpy(mod + at, b->locals.data, b->locals.len * 2u);
        at += b->locals.len * 2u;
        if (b->ranges.len) memcpy(mod + at, b->ranges.data, b->ranges.len * sizeof(dgxt_range_t));
        if (debug) {
            dgxt_bdebug_t d = {.lines  = b->at_lines,
                               .cmds   = b->at_cmds,
                               .line   = b->line * keep,
                               .nlines = (uint16_t)(b->lines.len * keep),
                               .ncmds  = (uint16_t)b->cmds.len,
                               .source = b->source == NONE ? DGXT_NONE16 : (uint16_t)b->source};
            memcpy(mod + at_debug + sizeof d * i, &d, sizeof d);
        }
        if (b->lines.len && keep) memcpy(mod + b->at_lines, b->lines.data, b->lines.len * sizeof(dgxt_line_t));
        if (b->cmds.len) memcpy(mod + b->at_cmds, b->cmds.data, b->cmds.len * sizeof(dgxt_cmdmap_t));
    }
    for (uint32_t i = 0; i < c->procs.len; i++) {
        uint16_t block = (uint16_t)AT(c->procs, cproc_t, i).block;
        memcpy(mod + at_procs + 2 * i, &block, 2);
    }
    for (uint32_t i = 0; c->opts.proc_name && i < c->procs.len; i++) {
        const str_t *t = &AT(c->strs, str_t, AT(c->procs, cproc_t, i).name);
        c->opts.proc_name(c->opts.proc_name_arg, i, t->bytes, t->len);
    }
    for (uint32_t i = 0; !keep && c->opts.lines && i < c->blocks.len; i++) {
        const cblock_t *b = &AT(c->blocks, cblock_t, i);
        c->opts.lines(c->opts.lines_arg, i, b->line, b->lines.data, b->lines.len);
    }
    *module = mod;
    *size   = (size_t)off;
    return true;
}

/* ---- Compiling files ---------------------------------------------------- */

/* the error of a call at its file and line */
static void call_error(dgxt_comp_t *c, const call_t *call)
{
    c->failed       = true;
    c->err->file    = call->file;
    c->err->line    = call->line;
    c->err->text[0] = 0;
}

/* calls of commands no file defines and no one knows; callbacks that name a procedure, with the words they give it */
static bool check_calls(dgxt_comp_t *c)
{
    for (uint32_t i = 0; i < c->calls.len; i++) {
        call_t       call = AT(c->calls, call_t, i);
        const str_t *s    = &AT(c->strs, str_t, call.str);
        /* a name rename gives may be that of any procedure, whatever the files define of it */
        if (s->renamed) continue;
        if (s->proc && call.nwords) {
            for (uint32_t j = c->procs.len; j--;) {
                const cproc_t *p = &AT(c->procs, cproc_t, j);
                uint32_t       min, max;
                if (p->name != call.str || p->mdef != NONE) continue;
                proc_words(c, p, &min, &max);
                if (call.nwords >= min && call.nwords <= max) break;
                call_error(c, &call);
                proc_usage(c, p, s);
                return false;
            }
            continue;
        }
        const ext_t *e = ext_proc(c, call.str);
        if (e && call.nwords) {
            uint32_t sig = dgxt_unit_proc_sig(e->u, e->proc);
            if (call.nwords < DGXT_PROC_SIG_REQUIRED(sig) || (!DGXT_PROC_SIG_ARGS(sig) && call.nwords > DGXT_PROC_SIG_PARAMS(sig))) {
                call_error(c, &call);
                ext_usage(c, e, s);
                return false;
            }
        }
        if (s->proc || s->strct || s->ext != NONE || dgxt_comp_c_named(c, s->bytes, s->len, NULL) ||
            (c->opts.known && c->opts.known(c->opts.arg, s->bytes, s->len)))
            continue;
        call_error(c, &call);
        err_put(c, "invalid command name \"", 22);
        err_put(c, s->bytes, s->len);
        err_put(c, "\"", 1);
        /* as in Tk a widget is, but here a reference is a value, given to the commands that work on it */
        if (s->len && s->bytes[0] == '&') {
            static const char hint[] = ": a reference is a value, not a command";
            err_put(c, hint, sizeof hint - 1);
        }
        return false;
    }
    return true;
}

bool dgxt_comp_proc_word(dgxt_comp_t *c, const char *name, size_t len, uint32_t pos)
{
    uint32_t s;
    /* ::f names f */
    if (len >= 2 && name[0] == ':' && name[1] == ':')
        while (len && *name == ':')
            name++, len--;
    return !len || (intern(c, name, len, &s) && PUSH(c, c->pwords, call_t, ((call_t){s, c->file, line_of(c, pos), 0})));
}

bool dgxt_comp_proc_name(dgxt_comp_t *c, const char *name, size_t len, uint16_t *index)
{
    return dgxt_comp_name(c, name, len, DGXT_NAME_COMMAND, index);
}

/*
 * The procedures words of the kind proc name: each a procedure of the
 * files, or of a module given, or in a text that comes while the scripts
 * run one the interpreter may have when it runs; else the error of Tcl for
 * a name that is no procedure. The word is a command name, linked when it
 * runs as a call of it is, which ext_names() makes a procedure of a module
 * given.
 */
static bool check_proc_words(dgxt_comp_t *c)
{
    for (uint32_t i = 0; i < c->pwords.len; i++) {
        call_t       w = AT(c->pwords, call_t, i);
        const str_t *s = &AT(c->strs, str_t, w.str);
        if (s->proc || s->renamed || ext_proc(c, w.str) || c->opts.dynamic) continue;
        call_error(c, &w);
        err_put(c, "\"", 1);
        err_put(c, s->bytes, s->len);
        err_put(c, "\" isn't a procedure", 19);
        return false;
    }
    return true;
}

/*
 * The procedures of the modules given that the module calls: the name of
 * each call becomes one of kind DGXT_NAME_PROC, with the signature it was
 * compiled against, which the loading of the module checks; a callback
 * that names one gets such a name too.
 */
static bool ext_names(dgxt_comp_t *c)
{
    uint16_t n;
    for (uint32_t i = 0; i < c->calls.len; i++) {
        call_t call = AT(c->calls, call_t, i);
        if (call.nwords && ext_proc(c, call.str) &&
            !dgxt_comp_name(c, AT(c->strs, str_t, call.str).bytes, AT(c->strs, str_t, call.str).len, DGXT_NAME_COMMAND, &n))
            return false;
    }
    for (uint32_t i = 0; i < c->names.len; i++) {
        cname_t     *name = &AT(c->names, cname_t, i);
        uint32_t     s;
        const ext_t *e;
        if (name->kind != DGXT_NAME_COMMAND || name->sig) continue;
        const char *text = AT(c->strs, str_t, name->str).bytes;
        size_t      len  = AT(c->strs, str_t, name->str).len;
        /* the name as written: ::f names f */
        if (len >= 2 && text[0] == ':' && text[1] == ':')
            while (len && *text == ':')
                text++, len--;
        if (!intern(c, text, len, &s)) return false;
        if (!(e = ext_proc(c, s))) continue;
        name       = &AT(c->names, cname_t, i);
        name->kind = DGXT_NAME_PROC;
        name->sig  = dgxt_unit_proc_sig(e->u, e->proc);
    }
    return true;
}

static void comp_free(dgxt_comp_t *c)
{
    if (c->kept) dgxt_free(c->m, c->kept, sizeof *c->kept);
    c->kept = NULL;
    while (c->b) {
        builder_t *b = c->b;
        c->b         = b->outer;
        builder_free(c, b);
    }
    for (uint32_t i = 0; i < c->blocks.len; i++) {
        cblock_t *b = &AT(c->blocks, cblock_t, i);
        vec_free(c, &b->code, 1);
        vec_free(c, &b->lines, sizeof(dgxt_line_t));
        vec_free(c, &b->ranges, sizeof(dgxt_range_t));
        vec_free(c, &b->locals, sizeof(uint16_t));
        vec_free(c, &b->cmds, sizeof(dgxt_cmdmap_t));
    }
    vec_free(c, &c->blocks, sizeof(cblock_t));
    vec_free(c, &c->words, sizeof(dgxt_word_t));
    vec_free(c, &c->parts, sizeof(dgxt_part_t));
    vec_free(c, &c->nodes, sizeof(dgxt_expr_t));
    vec_free(c, &c->marks, sizeof(uint32_t));
    vec_free(c, &c->strs, sizeof(str_t));
    vec_free(c, &c->buckets, sizeof(uint32_t));
    vec_free(c, &c->lists, sizeof(lst_t));
    vec_free(c, &c->items, sizeof(uint32_t));
    vec_free(c, &c->phrases, sizeof(cphrase_t));
    vec_free(c, &c->phcalls, sizeof(cpcall_t));
    vec_free(c, &c->cellsets, sizeof(ccells_t));
    vec_free(c, &c->cells, sizeof(dgxt_ucell_t));
    vec_free(c, &c->consts, sizeof(konst_t));
    vec_free(c, &c->names, sizeof(cname_t));
    vec_free(c, &c->procs, sizeof(cproc_t));
    vec_free(c, &c->defaults, sizeof(uint16_t));
    vec_free(c, &c->calls, sizeof(call_t));
    vec_free(c, &c->exts, sizeof(ext_t));
    vec_free(c, &c->decls, sizeof(decl_t));
    vec_free(c, &c->pcalls, sizeof(pcall_t));
    vec_free(c, &c->pwords, sizeof(call_t));
    vec_free(c, &c->udecls, sizeof(dgxt_decl_t));
    vec_free(c, &c->classes, sizeof(cclass_t));
    vec_free(c, &c->cdefs, sizeof(cdef_t));
    vec_free(c, &c->corder, sizeof(uint32_t));
    vec_free(c, &c->cvars, sizeof(cvar_t));
    vec_free(c, &c->cparams, sizeof(cparam_t));
    vec_free(c, &c->cslots, sizeof(cslot_t));
    vec_free(c, &c->csets, sizeof(cset_t));
    vec_free(c, &c->cdecls, sizeof(cdecl_t));
    vec_free(c, &c->dvals, sizeof(dval_t));
    vec_free(c, &c->dnames, sizeof(dname_t));
    vec_free(c, &c->cbad, sizeof(uint32_t));
    vec_free(c, &c->vfields, sizeof(uint32_t));
    vec_free(c, &c->cconsts, sizeof(cconst_t));
    vec_free(c, &c->fenums, sizeof(fenum_t));
    vec_free(c, &c->fmembers, sizeof(fmember_t));
    vec_free(c, &c->scratch, 1);
    while (c->chunks) {
        chunk_t *k = c->chunks;
        c->chunks  = k->next;
        dgxt_free(c->m, k, sizeof *k + k->size);
    }
}

/* the paths and the objects the files make, and the families whose objects they make, copied for a second compiling; false without memory */
static bool keep_priors(dgxt_comp_t *c, priors_t *priors)
{
    uint32_t n = 0, nk = c->classes.len;
    for (uint32_t i = 0; i < c->decls.len; i++)
        n += AT(c->decls, decl_t, i).own;
    priors->created = nk ? dgxt_alloc(c->m, nk) : NULL;
    if (nk && !priors->created) return oom(c);
    priors->nclasses = nk;
    for (uint32_t i = 0; i < nk; i++)
        priors->created[i] = AT(c->classes, cclass_t, i).created;
    priors->paths = n ? dgxt_alloc(c->m, n * sizeof *priors->paths) : NULL;
    if (n && !priors->paths) return oom(c);
    priors->cap = n;
    for (uint32_t i = 0; i < c->decls.len; i++) {
        const decl_t *d = &AT(c->decls, decl_t, i);
        const str_t  *s = &AT(c->strs, str_t, d->str);
        char         *t = d->own ? dgxt_alloc(c->m, s->len + 1) : NULL;
        if (!d->own) continue;
        if (!t) return oom(c);
        memcpy(t, s->bytes, s->len + 1);
        priors->paths[priors->count++] = (prior_t){t, s->len, d->file, d->line, d->cls, d->k};
    }
    return true;
}

static void priors_free(dgxt_mem_t *m, priors_t *priors)
{
    for (uint32_t i = 0; i < priors->count; i++)
        dgxt_free(m, priors->paths[i].text, priors->paths[i].len + 1);
    if (priors->paths) dgxt_free(m, priors->paths, priors->cap * sizeof *priors->paths);
    if (priors->created) dgxt_free(m, priors->created, priors->nclasses);
    *priors = (priors_t){0};
}

/*
 * Compiles the files once: with priors, knowing the paths, the objects and
 * the families of objects a first compiling found the files make. *again
 * tells that a call of a path or of an object came before the files made
 * it, or that the families are to be known, the first compiling having
 * taken them all for ones of objects or met new or create of one it took
 * for one of owners, so that the files are to be compiled again.
 */
#if DGXT_COUNT_COMPILES
uint32_t dgxt_compiles;
#endif

static bool compile_once(dgxt_comp_t *c, const dgxt_source_t *files, size_t nfiles, const priors_t *priors, bool *again, uint8_t **module,
                         size_t *size)
{
#if DGXT_COUNT_COMPILES
    dgxt_compiles++;
#endif
    c->priors = priors;
    *again    = false;
    if (nfiles > DGXT_MAX_CONSTS) return dgxt_comp_fail(c, 0, "too many files", NULL);
    if (c->opts.root != DGXT_BLOCK_SCRIPT && (nfiles != 1 || c->opts.root != DGXT_BLOCK_BODY)) return internal(c, "a body is one file");

    bool ok = add_units(c) && add_paths(c) && desc_consts(c) && vec_room(c, &c->blocks, sizeof(cblock_t), nfiles) &&
              vec_room(c, &c->cbad, sizeof(uint32_t), 2 * nfiles);
    if (ok) c->blocks.len = (uint32_t)nfiles, c->cbad.len = 2 * (uint32_t)nfiles;
    for (uint32_t i = 0; ok && i < nfiles; i++) {
        memset(&AT(c->blocks, cblock_t, i), 0, sizeof(cblock_t));
        AT(c->cbad, uint32_t, 2 * i) = AT(c->cbad, uint32_t, 2 * i + 1) = NONE;
    }
    /* the constants, the enums and the classes of all files, before any is compiled */
    for (uint32_t f = 0; ok && f < nfiles; f++) {
        at_file(c, f);
        ok = const_scan(c, f) && class_scan(c, f);
    }
    ok = ok && class_resolve(c);
    for (uint32_t f = 0; ok && f < nfiles; f++) {
        at_file(c, f);
        c->last_class = NONE;
        /* the text of the file, which the blocks of its code quote */
        uint16_t text = DGXT_NONE16;
        if (c->opts.source) {
            ok = text_const(c, files[f].text, files[f].len, &text);
            if (ok) c->source = text;
        }
        ok = ok && builder_begin(c, f, (dgxt_block_kind_t)c->opts.root, 0) && compile_script(c, 0, files[f].len, 0, false) &&
             dgxt_comp_emit(c, DGXT_I_DONE) && builder_end(c, NONE);
    }
    c->p.src = NULL;
    ok       = ok && check_paths(c, again);
    /*
     * a first compiling that took every family for one of objects, or met new or create of one it took for one of
     * owners, or the name of an object before the files made it
     */
    if (ok && !c->priors) *again = *again || c->survey || c->made || c->later || objects_called(c);
    if (ok && *again) return true;
    /* one that took the families for ones of owners rightly: the error of their kind it kept, the first, is that of the files */
    if (ok && c->kept) {
        *c->err   = *c->kept;
        c->failed = c->told = true;
        return false;
    }
    ok = ok && check_calls(c) && check_proc_words(c) && ext_names(c) && decl_table(c) && layout(c, module, size) && !c->failed;
    if (ok) tell_enums(c);
    if (ok) tell_classes(c);
    if (ok) tell_phrases(c);
    return ok && !c->failed;
}

static void comp_init(dgxt_comp_t *c, dgxt_mem_t *m, const dgxt_source_t *files, size_t nfiles, const dgxt_compile_opts_t *opts,
                      dgxt_compile_error_t *err)
{
    memset(c, 0, sizeof *c);
    memset(err, 0, sizeof *err);
    c->m          = m;
    c->files      = files;
    c->err        = err;
    c->nfiles     = (uint32_t)nfiles;
    c->line_fixed = NONE;
    c->source     = NONE;
    c->top_pos = c->top_stop = c->body_pos = NONE;
    c->mdef = c->sight = c->last_class = c->const_why = c->pclass = NONE;
    if (opts) c->opts = *opts;
    /* the owner the classes are compiled for: of the descriptions, or of a set added */
    const dgxt_tcmd_t *t = c->opts.cmds;
    if (t && t->owner_type) {
        c->owned    = true;
        c->ofields  = t->fields;
        c->nofields = t->nfields;
        c->onparams = t->owner_params ? t->owner_nparams : 0;
    }
    for (uint32_t i = 0; !c->owned && i < c->opts.ncsets; i++) {
        const dgx_tcl_owner_t *o = c->opts.csets[i].owner;
        if (!o) continue;
        c->owned    = true;
        c->ofields  = o->fields;
        c->nofields = o->nfields;
        c->onparams = o->nparams;
    }
}

/*
 * Compiles the files once, and again when the first compiling says so,
 * knowing what it found; guess as dgxt_comp_t::guess. *retry tells that it
 * failed where compiling the files without guessing may give another
 * error, or none: a first compiling that guessed met an error that is not
 * of the kind of a family, nor out of memory, or a second one met new or
 * create of a family the first took for one of owners.
 */
static bool compile_files(dgxt_comp_t *c, dgxt_mem_t *m, const dgxt_source_t *files, size_t nfiles, const dgxt_compile_opts_t *opts, uint8_t **module,
                          size_t *size, dgxt_compile_error_t *err, bool guess, bool *retry)
{
    priors_t priors = {0};
    bool     again;
    comp_init(c, m, files, nfiles, opts, err);
    c->guess = guess;
    bool ok  = compile_once(c, files, nfiles, NULL, &again, module, size);
    /* out of memory is that error whatever the families are */
    *retry = !ok && guess && c->classes.len && !c->told && strcmp(err->text, "out of memory");
    if (ok && again) {
        /* a call of a path or an object came before the files made it, or a family of objects is to be known: the files once more, knowing them */
        ok = keep_priors(c, &priors);
        comp_free(c);
        if (ok) {
            comp_init(c, m, files, nfiles, opts, err);
            ok     = compile_once(c, files, nfiles, &priors, &again, module, size);
            *retry = !ok && guess && c->missed;
        }
    }
    comp_free(c);
    priors_free(m, &priors);
    return ok;
}

bool dgxt_compile(dgxt_mem_t *m, const dgxt_source_t *files, size_t nfiles, const dgxt_compile_opts_t *opts, uint8_t **module, size_t *size,
                  dgxt_compile_error_t *err)
{
    dgxt_comp_t c;
    bool        retry;
    *module = NULL;
    *size   = 0;
    /*
     * The files with classes are compiled first taking each family below no class in C for one of owners, as most are:
     * when the code makes no object of one, once is enough. Failed otherwise than by an error of the kind of a family,
     * they are compiled as they were before the guess: every family taken for one of objects first, which finds those
     * the code makes, then knowing them, so that the error is the one that knows the families.
     */
    bool ok = compile_files(&c, m, files, nfiles, opts, module, size, err, true, &retry);
    if (!ok && retry) ok = compile_files(&c, m, files, nfiles, opts, module, size, err, false, &retry);
    return ok;
}

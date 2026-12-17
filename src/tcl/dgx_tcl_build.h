/*
 * dgx_tcl_build.h
 *
 *  What a build gives the interpreter: the functions of the core commands
 *  it keeps, and the sets of commands in C that dgx_tcl_init() adds. A
 *  build that compiles scripts, dgx_tcl_need() of project_include.cmake,
 *  makes both with dgx_tclc -T in a C file of the program that keeps only
 *  the commands its modules call, so that the linker leaves the others
 *  out; any other build, and every build on a computer, compiles
 *  build_all.c, which keeps every one and adds no set. Exactly one of the
 *  two is in a program.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#pragma once

#include <stdint.h>

#include "code.h"
#include "dgx_tcl.h"

struct dgxt_ctx;

/*
 * A core command at run time, for INVOKE_CORE and for a name known only
 * when it runs. It gets its words after its name and returns a code:
 * DGX_TCL_OK with its result in *out, or another code with the message of
 * an error, or the value of a return, in *out.
 */
typedef int32_t (*dgxt_core_fn_t)(struct dgxt_ctx *x, dgx_tcl_value_t *words, uint32_t n, dgx_tcl_value_t *out);

/*
 * The functions of the core commands by dgxt_core_t, X(core, function) for
 * each of them. Those marked DGXT_CORE_COMPILED have none, but eval: they
 * run where they are written, and that of eval runs those named only when
 * they run (code.h, INVOKE_DYN), so a build keeps it when its scripts call
 * eval with words made at run time. Only the call of a command by its name
 * calls it, and tells it above the count of the words how the command is
 * called (vm.c). That of uplevel is called by INVOKE_DYN alone, and a
 * build keeps it when a script of it calls uplevel.
 */
#define DGXT_CORE_FUNCTIONS(X)               \
    X(SET, dgxt_core_set)                    \
    X(UNSET, dgxt_core_unset)                \
    X(INCR, dgxt_core_incr)                  \
    X(APPEND, dgxt_core_append)              \
    X(GLOBAL, dgxt_core_global)              \
    X(INFO, dgxt_cmd_info)                   \
    X(BREAK, dgxt_core_break)                \
    X(CONTINUE, dgxt_core_continue)          \
    X(RETURN, dgxt_core_return)              \
    X(ERROR, dgxt_core_error)                \
    X(LIST, dgxt_core_list)                  \
    X(LINDEX, dgxt_core_lindex)              \
    X(LLENGTH, dgxt_core_llength)            \
    X(LAPPEND, dgxt_core_lappend)            \
    X(PUTS, dgxt_core_puts)                  \
    X(LRANGE, dgxt_cmd_lrange)               \
    X(LINSERT, dgxt_cmd_linsert)             \
    X(LREPLACE, dgxt_cmd_lreplace)           \
    X(LSET, dgxt_cmd_lset)                   \
    X(LSEARCH, dgxt_cmd_lsearch)             \
    X(LSORT, dgxt_cmd_lsort)                 \
    X(LREVERSE, dgxt_cmd_lreverse)           \
    X(LREPEAT, dgxt_cmd_lrepeat)             \
    X(LASSIGN, dgxt_cmd_lassign)             \
    X(JOIN, dgxt_cmd_join)                   \
    X(SPLIT, dgxt_cmd_split)                 \
    X(CONCAT, dgxt_cmd_concat)               \
    X(LMAP, dgxt_cmd_lmap)                   \
    X(STRING, dgxt_cmd_string)               \
    X(FORMAT, dgxt_cmd_format)               \
    X(SCAN, dgxt_cmd_scan)                   \
    X(DICT, dgxt_cmd_dict)                   \
    X(DICT_PAIRS, dgxt_cmd_dict_pairs)       \
    X(THROW, dgxt_core_throw)                \
    X(UPVAR, dgxt_cmd_upvar)                 \
    X(SWITCH_OPTION, dgxt_cmd_switch_option) \
    X(AFTER, dgxt_cmd_after)                 \
    X(UPTIME, dgxt_cmd_uptime)               \
    X(EVAL, dgxt_core_eval)                  \
    X(TAILCALL, dgxt_core_tailcall)          \
    X(UPLEVEL, dgxt_core_uplevel)            \
    X(RENAME, dgxt_core_rename)              \
    X(TRACE, dgxt_core_trace)                \
    X(BINARY, dgxt_cmd_binary)

#define DGXT_CORE_DECLARE(core, function) int32_t function(struct dgxt_ctx *x, dgx_tcl_value_t *words, uint32_t n, dgx_tcl_value_t *out);
DGXT_CORE_FUNCTIONS(DGXT_CORE_DECLARE)
#undef DGXT_CORE_DECLARE

/*
 * The functions of the core commands the build keeps, by dgxt_core_t; NULL
 * for one it leaves out, which a module that calls it is refused for, and
 * which a name known only at run time does not find.
 */
extern const dgxt_core_fn_t dgxt_core_fns[DGXT_CORE_COUNT];

/*
 * A set of commands in C that dgx_tcl_init() adds: by its function, which
 * adds the set and sets up what the set needs, or, without one, with no
 * ctx.
 */
typedef struct
{
    const dgx_tcl_commands_t *commands;
    dgx_tcl_status_t (*init)(dgx_tcl_t *tcl);
} dgxt_build_set_t;

/*
 * What runs the fields of an owner (dgx_tcl_owner_t): the instructions of
 * the variables of a class and of the fields the executor takes the long
 * way, the check of a module that has them against the owner of the
 * interpreter when it is loaded, which gives NULL or the reason it is
 * refused, and that of the description of the owner of a set added. A
 * build keeps it, dgxt_owner_ops, when a set it describes has an owner, a
 * module of it has classes with variables or reads fields, or it keeps
 * every core command, as build_all.c and the compiler on the chip do;
 * else it leaves it out, and a module that has such variables or reads
 * fields is refused when it is loaded.
 */
struct dgxt_unit;
typedef struct
{
    int32_t (*insn)(struct dgxt_ctx *x, const uint8_t *pc, dgx_tcl_value_t *out);
    const char *(*check)(const dgx_tcl_t *tcl, const struct dgxt_unit *u, char *text, size_t cap);
    /* what is wrong with the description of the owner of a set added, NULL for nothing */
    const char *(*refuse)(const dgx_tcl_owner_t *owner);
} dgxt_owner_ops_t;

extern const dgxt_owner_ops_t dgxt_owner_ops;

/*
 * What runs the classes of a module (code.h, dgxt_class_t): the call of a
 * method through a place of the table of the class of the object, and
 * whether a method is one of a class, for the calls of light.c that enter
 * one and for a jump. A build keeps it, dgxt_class_ops, when a module of
 * it has classes, or it keeps every core command, as build_all.c and the
 * compiler on the chip do; else it leaves it out, and a module with classes
 * is refused when it is loaded.
 */
struct dgxt_module;
typedef struct
{
    /* the procedure place slot of the table of the class of the object whose method runs the code of mod leads to: DGX_TCL_OK, or the error */
    int32_t (*slot)(struct dgxt_ctx *x, struct dgxt_module *mod, uint32_t slot, uint32_t *proc, dgx_tcl_value_t *out);
    /* the same for tailcall, as the link of a procedure called by its number (DGXT_OWN_LINK); NULL with the error raised at the tailcall */
    void *(*tail)(struct dgxt_ctx *x, struct dgxt_module *mod, uint32_t slot);
    /* whether method proc of u is one the name it has leads to for an object of class cls of u; with exported, one exported there too */
    bool (*has)(const struct dgxt_unit *u, uint32_t cls, uint32_t proc, bool exported);
    /* whether the classes of a module that is loaded are whole, dgxt_unit_classes_ok() */
    bool (*check)(const struct dgxt_unit *u);
    /* my or next of a method in C with words laid out when they run, through name of mod, the n words on top (dgxt_cbase_ops_t::slot) */
    int32_t (*method)(struct dgxt_ctx *x, struct dgxt_module *mod, uint32_t name, uint32_t n, dgx_tcl_value_t *out);
} dgxt_class_ops_t;

extern const dgxt_class_ops_t dgxt_class_ops;

/*
 * What runs the objects the scripts make (code.h, DGXT_CLASS_OBJECTS, and
 * the classes in C with constructors): a call by a name that is no
 * procedure and no command in C, which may be an object, a class of
 * objects in C or a class of objects of a module, the instructions of the
 * objects, and the check of a module that makes them. A build keeps it,
 * dgxt_object_ops, when a module of it has classes of objects or makes
 * objects of a class in C, KEEP names such a class, or it keeps every core
 * command, as build_all.c and the compiler on the chip do; else it leaves
 * it out, and a module that makes objects is refused when it is loaded.
 */
typedef struct
{
    /*
     * The call by name, the n words from cell words, its result to go to cell result, how the opcode of the call made:
     * DGXT_NO_OBJECT when nothing has the name.
     */
    int32_t (*call)(struct dgxt_ctx *x, uint32_t words, uint32_t n, uint32_t result, const char *name, size_t len, uint8_t how, dgx_tcl_value_t *out);
    /* the same for an object a reference names, the words after the one that names it; DGXT_NO_OBJECT for a reference to no object */
    int32_t (*call_ref)(struct dgxt_ctx *x, struct dgxt_object *o, uint32_t words, uint32_t n, uint32_t result, uint8_t how, dgx_tcl_value_t *out);
    /* OBJVAR, OBJ_NEW and OBJ_CREATE of the code of mod at pc */
    int32_t (*insn)(struct dgxt_ctx *x, struct dgxt_module *mod, const uint8_t *pc, dgx_tcl_value_t *out);
    /*
     * the word of the kind new of a constructor in C, the name of the object: one create gives, checked, or one new gives
     * it (ref.c); or the object of a class below the class, which the build that keeps such classes makes the word of,
     * DGXT_ATTACHED then
     */
    int32_t (*name)(struct dgxt_ctx *x, const dgx_tcl_word_t *w, dgx_tcl_value_t *v, dgx_tcl_value_t *out);
    /* an error leaves the method of an object of a class of a module of frame h, told as TclOO tells it; false for no such method */
    bool (*log)(struct dgxt_ctx *x, const dgx_tcl_value_t *h, dgx_tcl_value_t msg);
    /*
     * the frame h of a constructor or a destructor ends normally with *v: the object made is the result, the one destroyed
     * goes; DGX_TCL_ERROR, the message in *v, for a constructor that destroyed its object
     */
    int32_t (*end)(struct dgxt_ctx *x, dgx_tcl_value_t *h, dgx_tcl_value_t *v);
    /* the live object of a name, or NULL (ref.c, dgxt_object_named()) */
    struct dgxt_object *(*named)(const dgx_tcl_t *tcl, const char *name, size_t len);
    /* an object of a class of a module destroyed: the locals that stand for its variables stand for nothing, its module and its variables let go */
    void (*kill)(struct dgxt_object *o);
    /*
     * wrong # args of the constructor of a class in C, called by new, which gives the name of the class as word 0, or by
     * create; and of a method in C of an object of a class below its class, word 0
     */
    int32_t (*usage)(struct dgxt_ctx *x, const dgx_tcl_command_t *d, dgx_tcl_value_t word0, dgx_tcl_value_t *out);
    /* why class k of a set added, which has a constructor, is refused; NULL when it is not */
    const char *(*refuse)(const dgx_tcl_t *tcl, const dgx_tcl_commands_t *set, uint32_t k);
    /* whether the objects a module that is loaded makes are whole, dgxt_unit_objects_ok() */
    bool (*check)(const struct dgxt_unit *u);
    /*
     * the words of the call of a method of a class of objects, of frame h, that come before its parameters, appended to
     * *r: the call named it name, len bytes, and level asks for those of info level; 1, and the object, the first
     * parameter, is none of the words; 0 for any other frame, *r as it was; -1 without memory
     */
    int32_t (*words)(struct dgxt_ctx *x, const dgx_tcl_value_t *h, const char *name, size_t len, bool level, dgx_tcl_value_t *r);
    /*
     * the name a method of a class of objects, called by its number by an opcode how of the frame on top, is told by
     * in wrong # args, the method *name being: my and it, *sub, or next alone for a call of next
     */
    void (*called)(struct dgxt_ctx *x, uint8_t how, const char **name, size_t *len, const char **sub, size_t *slen);
    /*
     * my or next of the code of a method, a name of kind DGXT_NAME_OWN, _SLOT or _NEXT of unit u, calls procedure proc
     * for object self, destroyed or whose destructor runs: the error of TclOO when the object is no command now, which
     * took my with it; DGX_TCL_OK when the call goes on
     */
    int32_t (*gone)(struct dgxt_ctx *x, const struct dgxt_unit *u, uint32_t proc, uint8_t kind, struct dgxt_object *self, dgx_tcl_value_t *out);
} dgxt_object_ops_t;

#define DGXT_NO_OBJECT (-100)
#define DGXT_ATTACHED  (-101)

extern const dgxt_object_ops_t dgxt_object_ops;

/*
 * What runs the classes of a module below classes in C (code.h,
 * DGXT_CLASS_BASE_C), with the objects: an object of one holds the object
 * in C its constructor in C makes, by next or at once, and has the methods
 * in C of the class, which a call reaches by a place of the table of its
 * class or by its name. A build keeps it, dgxt_cbase_ops, when a module of
 * it has such a class, KEEP names a class in C with a constructor, or it
 * keeps every core command; else such a module is refused when it is loaded.
 */
typedef struct
{
    /* the class in C above class cls of mod, of whose family the objects hold an object in C; NULL for none */
    const dgx_tcl_class_t *(*cclass)(const struct dgxt_module *mod, uint32_t cls);
    /*
     * new or create of a class below a class in C whose family has no constructor of the scripts: the constructor in C
     * for object o, in cell self, with the n words after it, the result to go to cell result
     */
    int32_t (*make)(struct dgxt_ctx *x, struct dgxt_object *o, uint32_t self, uint32_t n, uint32_t result, dgx_tcl_value_t *out);
    /* the method in C of a name of the class of object o, the words from cell words its name and those after it; DGXT_NO_OBJECT for none */
    int32_t (*method)(struct dgxt_ctx *x, struct dgxt_object *o, const char *name, size_t len, uint32_t words, uint32_t n, uint32_t result,
                      dgx_tcl_value_t *out);
    /*
     * the method in C of a place, or of my and next with words laid out when they run, by name, of kind
     * DGXT_NAME_METHOD, of mod: the n words on top, the object first; or the constructor in C next calls so
     */
    int32_t (*slot)(struct dgxt_ctx *x, struct dgxt_module *mod, uint32_t name, uint32_t n, dgx_tcl_value_t *out);
    /* the word of the kind new of a constructor in C given an object, dgxt_object_attach() */
    int32_t (*attach)(struct dgxt_ctx *x, const dgx_tcl_word_t *w, dgx_tcl_value_t *v, dgx_tcl_value_t *out);
    /* wrong # args of method d in C laid out when the call runs for object o of a class below its class: of my, next or the object */
    int32_t (*usage)(struct dgxt_ctx *x, const dgx_tcl_command_t *d, const struct dgxt_object *o, dgx_tcl_value_t *out);
    /* the error of object o, live, whose object in C its constructor has not made yet, which nothing in C takes */
    int32_t (*unmade)(struct dgxt_ctx *x, const struct dgxt_object *o, dgx_tcl_value_t *out);
    /* dgx_tcl_return_instance() of the constructor in C of such an object, whose word made the record o, of ATTACH */
    dgx_tcl_status_t (*made)(dgx_tcl_call_t *call, struct dgxt_object *o, void *object);
} dgxt_cbase_ops_t;

extern const dgxt_cbase_ops_t dgxt_cbase_ops;

/*
 * What runs the methods C calls on the objects of classes below classes in
 * C (dgx_tcl_method_start(), dgx_tcl_method_post()): the messages of the
 * ring of the configuration taken at each step and at the end, and the
 * methods started. A build keeps it, dgxt_call_ops, when a module of it has
 * a class below a class in C with lines callback, KEEP names such a class,
 * or it keeps every core command; else those calls are refused.
 */
typedef struct
{
    /* the messages of the ring taken in dgx_tcl_step(): the method of the next one started when that of the one before is no longer ready */
    void (*take)(dgx_tcl_t *tcl);
    /* those left dropped, by dgx_tcl_deinit() */
    void (*drop)(dgx_tcl_t *tcl);
    /* dgx_tcl_method_start() of a method, line l of the class of object o, with the texts */
    dgx_tcl_status_t (*start)(dgx_tcl_t *tcl, struct dgxt_object *o, const dgx_tcl_callback_line_t *l, const char *const *texts, const size_t *lens);
} dgxt_call_ops_t;

extern const dgxt_call_ops_t dgxt_call_ops;

typedef struct
{
    const dgxt_build_set_t  *sets;
    uint32_t                 count;
    const dgxt_owner_ops_t  *owner;   /* dgxt_owner_ops, or NULL for a build that leaves the fields of an owner out */
    const dgxt_class_ops_t  *classes; /* dgxt_class_ops, or NULL for a build that leaves the classes out */
    const dgxt_object_ops_t *objects; /* dgxt_object_ops, or NULL for a build that leaves the objects out */
    const dgxt_cbase_ops_t  *cbase;   /* dgxt_cbase_ops, or NULL for a build that leaves the classes below classes in C out */
    const dgxt_call_ops_t   *calls;   /* dgxt_call_ops, or NULL for a build that leaves the methods called from C out */
} dgxt_build_t;

extern const dgxt_build_t dgxt_build;

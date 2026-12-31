#pragma once
/*
 * code.h
 *
 *  The module of the Tcl interpreter, .dgxt: its layout and its
 *  instructions, what the compiler writes and the executor reads.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

/*
 * ---- The module ----------------------------------------------------------
 *
 * A module is one piece of bytes, read in place at any address divisible by
 * 4. Its numbers are little-endian; it holds offsets from its start, never
 * addresses. It begins with a dgxt_header_t, which gives the offset and the
 * number of entries of each table:
 *
 *   constants  uint32_t each: the offset of a constant, with its kind in the
 *              two low bits (DGXT_CONST_*); an instruction names a constant
 *              by its number in this table. The offsets do not go down
 *              from one constant to the next, and the strings of a list
 *              that are no constants of their own lie after it, before the
 *              next constant, or are those of an earlier list: so an
 *              offset alone tells a string or a list of the module
 *   names      dgxt_name_t each: a command or a global variable the module
 *              refers to by name, or a procedure of another module it
 *              calls; the interpreter keeps one link per name
 *   blocks     dgxt_block_t each: blocks of code; the first nscripts are the
 *              scripts of the files compiled, to be run in that order
 *   debug      dgxt_bdebug_t each, one for each block, in a module that keeps
 *              tables of lines or the text of its files; none in one that
 *              keeps neither (offset 0)
 *   procs      uint16_t each: the procedures the module defines, each the
 *              number of its block, whose record tells the rest
 *   decls      dgxt_decl_t each: the paths of instances the module makes,
 *              with their classes
 *   classes    dgxt_class_t each: the classes the files define with
 *              oo::class create, each after its base
 *
 * The records these point to follow in any order: strings, lists, code,
 * tables of lines and of commands. The code of a block lies at an offset
 * divisible by 4, and after it, at the next such offset, the default
 * values of its parameters, the names of its locals and its ranges
 * (dgxt_block_t). Records of 4-byte fields lie at offsets divisible by 4,
 * uint16_t arrays at even ones. No two strings overlap, nor do two lists,
 * though constants may share one; the code and the data of each block lie
 * after those of the block before it, and so do its table of lines and its
 * table of commands, each after the one of the block before that has one:
 * so the check reads each byte for one record.
 *
 * The text of the files compiled is in a module only when the compiler is
 * asked to keep it (dgx_tclc -g): then each file is a string constant, and
 * each block has a table of its commands, which places the code of each
 * command in that text, for the chain of calls of an error to quote the
 * commands as Tcl's errorInfo does. Without it a block has no commands and
 * no text, and the chain names the procedures and the lines.
 *
 * A module compiled without its tables of lines (DGXT_UNIT_NOLINES,
 * dgx_tclc -l) has none, and each of its blocks has line 0; its code is
 * the same as with them. Where the chain of calls of an error would give a
 * line, it gives the place of the instruction in the module, the offset of
 * the code of its block plus its address, as "at 0x1c4", and -errorline is
 * that offset. The compiler writes the tables of lines in a file of their
 * own beside the module, by which dgx_tclc -w turns such a chain back into
 * the one with lines (unit_lines.c). A module the compiler on the chip
 * makes without them has no such file: its chain gives no place there,
 * only the commands quoted from its text.
 *
 * A module from untrusted hands is checked when it is opened (unit.c):
 * the bounds of every part and table, every operand, every jump target,
 * the depth of the stack along every path. The executor then checks no
 * bounds.
 */

#define DGXT_MAGIC   "DGXT"
/*
 * The number of the format, dgxt_header_t::version. A program takes the
 * modules of every number from DGXT_VERSION_MIN to DGXT_VERSION. Whatever a
 * module may hold that an older program does not know, an instruction, a
 * function of expr, a core command, raises DGXT_VERSION. A change that gives
 * another meaning to what older modules hold raises DGXT_VERSION_MIN to it too.
 */
#define DGXT_VERSION     22
#define DGXT_VERSION_MIN 20
_Static_assert(DGXT_VERSION_MIN <= DGXT_VERSION, "a program takes the modules of its own format");

/* the flags of a module, dgxt_header_t::flags */
#define DGXT_UNIT_NOLINES 1u /* no tables of lines: an error tells places in the module instead of lines */

/* a uint16_t that names no constant, no block, no target */
#define DGXT_NONE16 0xffffu

/* Limits of a module, which the compiler reports as errors. */
#define DGXT_MAX_CONSTS 65535u /* constants, names, blocks, procedures: numbered by uint16_t, DGXT_NONE16 excluded */
#define DGXT_MAX_CODE   65535u /* bytes of code in a block */
#define DGXT_MAX_LOCALS 255u   /* local variables of a procedure */
#define DGXT_MAX_WORDS  255u   /* values an instruction counts; a command of more words runs with its words as one list */
#define DGXT_MAX_STACK  65520u /* values on the stack of a block */
#define DGXT_MAX_FIELDS 255u   /* fields of a struct */

typedef struct
{
    char     magic[4]; /* DGXT_MAGIC */
    uint16_t version;  /* DGXT_VERSION of the compiler */
    uint16_t nscripts; /* blocks 0 .. nscripts - 1 are the scripts of the files, in the order given */
    uint32_t size;     /* bytes of the whole module */
    uint32_t flags;    /* DGXT_UNIT_*, no other bit set */
    uint32_t consts, nconsts;
    uint32_t names, nnames;
    uint32_t blocks, nblocks;
    uint32_t debug; /* 0 when the module has no dgxt_bdebug_t */
    uint32_t procs, nprocs;
    uint32_t decls, ndecls;
    uint32_t classes, nclasses;
} dgxt_header_t;

/*
 * A class, as oo::class create defines it with the module: no code of it
 * runs. Its methods are procedures of the module, which no name defines as
 * commands: the block of a method names its class (DGXT_METHOD_*). A class
 * is a family with its base and all the classes below them, and the
 * objects of a family are of one of two sorts.
 *
 * DGXT_CLASS_OWNER: the object whose methods run is the owner of the light
 * context or of the call from C that runs them (dgx_tcl_owner_t), whose
 * fields hold the variables of its class, each an int32_t numbered from 0,
 * those of its base first under the same numbers; params gives their
 * first values, which the constructor sets, for the program that makes the
 * objects. It has no constructor nor destructor to run, ctor and dtor
 * DGXT_NONE16, and names 0.
 *
 * DGXT_CLASS_OBJECTS: the scripts make the objects, by OBJ_NEW and
 * OBJ_CREATE, and each is a command of its own, a reference with a name
 * (dgx_tcl_priv.h, dgxt_oo_t) that holds nparams values of Tcl, the
 * variables of the object, numbered as those of an owner are; params is 0.
 * A method of such a class has the object as its first parameter, a local
 * without a name, which OBJVAR reads; ctor and dtor are the procedures of
 * its constructor and its destructor, its own or those of the nearest base
 * that has one, DGXT_NONE16 for none, each a method of the family taking
 * the object first, the constructor its words after it. Every name of a
 * method of the family has a place in the table of each of its classes, and
 * names gives the offset of nslots uint16_t, the constant of the name of
 * each place, by which a call that names a method when it runs finds it.
 *
 * A class of a family with a name of a method that two classes of the
 * family do not take alike, one defining it again or exporting it
 * otherwise, has a place for it in its table, slots, the same place in
 * each class of the family, which holds the procedure the name leads to
 * for an object of the class, and whether it is exported there; the code
 * calls such a method through the place (DGXT_NAME_SLOT), any other method
 * by its number (DGXT_NAME_OWN).
 *
 * A place holds a procedure of the module, DGXT_NONE16 when the name leads
 * to none in the class; with DGXT_SLOT_C set, the number below it is that
 * of a name of kind DGXT_NAME_METHOD, a method in C of the class in C
 * above the family, which the class takes the name to as it defines no
 * method of the name itself. A base is a class of the module, of a number
 * below that of the class, but for DGXT_CLASS_BASE_C: the class at the top
 * of a family of objects (DGXT_CLASS_OBJECTS) whose base is a class in C of
 * a set, which makes the objects in C and gives them its methods; base is
 * then the number of a name of kind DGXT_NAME_METHOD, the constructor of
 * that class, named by the class alone. Its object holds the object in C
 * its constructor makes besides its variables; the constructor in C runs
 * by next in the constructor of the family, or at once, the words of new
 * and create its own, for a family with none.
 */
typedef struct
{
    uint16_t name;    /* constant: its name; DGXT_NONE16 in a module without lines when nothing looks for the class by its name */
    uint16_t base;    /* its base, a class of a number below its own, or DGXT_NONE16 for none */
    uint8_t  flags;   /* DGXT_CLASS_*: OWNER or OBJECTS, the same in a family */
    uint8_t  nparams; /* its variables, those of its base first */
    uint16_t nslots;  /* the places of its table */
    uint32_t params;  /* OWNER: offset of nparams int32_t, divisible by 4: the first value of each variable */
    uint32_t slots;   /* offset of nslots uint16_t, at an even offset, then a byte of export bits for each 8 of them, bit i of byte i / 8 */
    uint16_t ctor;    /* OBJECTS: the procedure of its constructor, or DGXT_NONE16 */
    uint16_t dtor;    /* OBJECTS: the procedure of its destructor, or DGXT_NONE16 */
    uint32_t names;   /* OBJECTS: offset of nslots uint16_t, at an even offset: the constant of the name of each place */
} dgxt_class_t;

#define DGXT_CLASS_OWNER   1u /* its variables lie in the owner of the light context or of the call from C, as int32_t */
#define DGXT_CLASS_BASE_C  2u /* with OBJECTS: its base is a class in C of a set, base the name of its constructor */
#define DGXT_CLASS_OBJECTS 4u /* the scripts make its objects, which hold its variables */

#define DGXT_SLOT_C 0x8000u /* a place that holds a method in C, a name of kind DGXT_NAME_METHOD below it */

/*
 * The block of a procedure names in its parent the class whose method it is,
 * with these bits, or holds DGXT_NONE16 for a procedure that is no method.
 * DGXT_METHOD_SLOT: its name has a place in the tables of the family, which
 * tell whether it is exported in each class; without it the method is the
 * one its name leads to in its class and every class below, exported in
 * all of them or in none, DGXT_METHOD_EXPORT.
 */
#define DGXT_METHOD_EXPORT   0x8000u
#define DGXT_METHOD_SLOT     0x4000u
#define DGXT_METHOD_CLASS(p) ((uint32_t)(p) & 0x3fffu)
#define DGXT_MAX_CLASSES     0x3fffu /* classes of a module, numbered below it */

/*
 * A constant: the offset of its record, divisible by 4, with the kind in
 * the two low bits.
 *
 *   DGXT_CONST_STR   a dgxt_ustr_t (dgx_tcl_priv.h): length, the number the
 *                    text reads as, always given (num is 1 + the
 *                    dgxt_num_kind_t), the text and a NUL
 *   DGXT_CONST_LIST  a dgxt_ulist_t: a list parsed by the compiler, whose
 *                    text and elements are module strings
 *   DGXT_CONST_CODE  a uint32_t holding a block number: a word that a
 *                    command of the program takes as a body, a script or
 *                    an expression (DGXT_BLOCK_BODY, DGXT_BLOCK_SCRIPT,
 *                    DGXT_BLOCK_EXPR), pushed as a DGXT_CODE value
 *   DGXT_CONST_CELLS a uint32_t count, then count dgxt_ucell_t: numbers
 *                    the compiler converted for the words of a command in
 *                    C, which INVOKE_C_K passes as they lie; no instruction
 *                    pushes one
 *
 * A module holds each text once: its string constants and the elements and
 * texts of its lists are one string for one text, so that two strings of a
 * module at different places have different texts. STR_EQ, STR_NE and
 * CASE take two strings of the module that runs at different places for
 * different texts, without comparing them; a module that holds a text
 * twice runs as safely, only its two strings of that text compare as
 * different there.
 */
typedef enum
{
    DGXT_CONST_STR,
    DGXT_CONST_LIST,
    DGXT_CONST_CODE,
    DGXT_CONST_CELLS,
} dgxt_const_kind_t;

/*
 * A cell of DGXT_CONST_CELLS: an integer or a float, as a value of the
 * interpreter lies in memory on a chip of 32 bits (dgx_tcl_priv.h), so
 * that a chip reads the cells where they lie: the kind of the value, two
 * reserved bytes, 0, and the bits of the number.
 */
#define DGXT_CELL_INT   5 /* DGXT_INT of the interpreter: bits an int32_t */
#define DGXT_CELL_FLOAT 6 /* DGXT_FLOAT: bits a float, never NaN */

typedef struct
{
    uint8_t  kind; /* DGXT_CELL_INT, DGXT_CELL_FLOAT */
    uint8_t  reserved8;
    uint16_t reserved16;
    uint32_t bits;
} dgxt_ucell_t;

#define DGXT_CONST_KIND(entry)   ((entry) & 3u)
#define DGXT_CONST_OFFSET(entry) ((entry) & ~3u)

/*
 * A name the module refers to. A command name is resolved to a procedure,
 * a command of the program, or nothing, when it is first called; a variable
 * name to a global variable, which exists from then on, with no value
 * while it is unset. The interpreter keeps the link of each name and drops
 * the links of commands when a command is defined.
 *
 * sig: for a command in C that the compiler knew by its description, the
 * signature of that description; the module was compiled against it and is
 * not loaded where the command is missing or has another one, since its
 * words were laid out by that description. Such a name is only called by
 * INVOKE_C and INVOKE_C_X, and its text is the name of the command, with
 * its subcommand after a space when it has one: "gpio set". 0 for a
 * procedure, or any other command, whose words are passed as written.
 *
 * DGXT_NAME_PROC: a procedure that no file of the module defines, which
 * the compiler knew from another module it was given (dgx_tclc -m), a
 * library of procedures; sig is its signature, DGXT_PROC_SIG(). The module
 * is loaded only after that library: the last module loaded before it that
 * defines a procedure of the name must define it with the same signature.
 * In all else it is a command name: it is called by INVOKE and INVOKE_X and
 * linked when it is first called, to the procedure of that name then, so a
 * procedure defined again replaces it, as in Tcl. A callback of the module
 * that names such a procedure has a name of its own too, which no
 * instruction uses.
 *
 * DGXT_NAME_OWN: a procedure of the module called by its number: one that
 * has no name, which only a module without lines has (DGXT_UNIT_NOLINES),
 * or a method, which no name defines in any module: sig is its number, and
 * name DGXT_NONE16. Its link is the procedure itself, made when the module
 * is loaded and never dropped: a procedure defined later under the name it
 * had does not replace it for the module, whose calls of it the compiler
 * saw all. That of a procedure is called once its proc has run, that of a
 * method at once. It is called by INVOKE, INVOKE_X and TAILCALL, and a
 * word of the kind proc or method names it (dgx_tcl.h).
 *
 * DGXT_NAME_NEXT: a method, a constructor or a destructor of a class of
 * objects that next calls, as DGXT_NAME_OWN calls one by its number, sig;
 * name DGXT_NONE16. It is called by INVOKE and INVOKE_X alone, and the
 * frame of the call names it next, as info level 0 and the errors of TclOO
 * do.
 *
 * DGXT_NAME_SLOT: a method of the class of the object whose method runs
 * the code, through place sig of the table of the class (dgxt_class_t),
 * which my writes where the classes that may run the code do not all
 * take the name to one procedure; name is DGXT_NONE16. It is called by
 * INVOKE, INVOKE_X and TAILCALL, and a word of the kind method names it.
 *
 * DGXT_NAME_METHOD: a subcommand of a class of instances (dgx_tcl.h,
 * dgx_tcl_class_t) that the module calls, its text the class and the
 * subcommand after a space, "label configure", and sig the signature of
 * its description. It is linked when the module is loaded, as a command
 * in C is, to the subcommand of the class of that name of the sets added,
 * and called by INVOKE_C, INVOKE_C_X and INVOKE_C_K, its first word the
 * path of the instance; or by INVOKE_X, which my and next of a method in
 * C, or next of the constructor of a class in C, write with words of {*}
 * or -options: the object first, the words laid out by the description
 * when the call runs, its options told as they come. INVOKE of such a name
 * is refused, as its link is no procedure.
 *
 * DGXT_NAME_FIELD: a field of the owner a method reads (dgx_tcl_owner_t), by
 * FIELD alone: sig is its number among the fields of the description the
 * module was compiled with. The loading checks that the owner of the sets
 * added has a field of the name at that number.
 */
typedef enum
{
    DGXT_NAME_COMMAND,
    DGXT_NAME_VARIABLE,
    DGXT_NAME_PROC,
    DGXT_NAME_METHOD,
    DGXT_NAME_FIELD,
    DGXT_NAME_OWN,
    DGXT_NAME_SLOT,
    DGXT_NAME_NEXT,
} dgxt_name_kind_t;

typedef struct
{
    uint16_t name; /* constant: the name as written, ::x as well; it names what x names; DGXT_NONE16 of DGXT_NAME_OWN, _SLOT and _NEXT */
    uint8_t  kind; /* dgxt_name_kind_t */
    uint8_t  reserved;
    uint32_t sig;
} dgxt_name_t;

/*
 * A path of an instance the module makes, where it calls a command of a
 * class with the path written as it is, wherever that call lies: the
 * compiler takes a call of the path as one of the class anywhere in the
 * module, and in a module compiled with this one as a library
 * (dgx_tclc -m). The executor reads none of them.
 */
typedef struct
{
    uint16_t path; /* constant: the path, as .status */
    uint16_t cls;  /* constant: the name of its class */
} dgxt_decl_t;

/*
 * A block of code and where its variables live.
 *
 *   DGXT_BLOCK_SCRIPT  runs at the global level in a frame of its own: the
 *                      script of a file, or a script a command of the
 *                      program runs later as a context of its own; it has
 *                      no locals, its variables are global
 *   DGXT_BLOCK_PROC    the body of a procedure: a frame of its own whose
 *                      first locals are the parameters
 *   DGXT_BLOCK_BODY    a body a command of the program runs at once in the
 *                      variables of its caller: it shares the frame, and the
 *                      locals, of the block parent
 *   DGXT_BLOCK_EXPR    an expression a command of the program evaluates when
 *                      it needs to, in the variables of the block parent
 *
 * A body or an expression with DGXT_BLOCK_NAMED finds its variables by
 * their names when it runs, in whatever frame it is run in, a procedure's
 * or the global level: the body of uplevel written with the module, a text
 * compiled while the scripts run in the frame of a procedure, and the
 * bodies and expressions written in either. It has no parent, and its code
 * names no local by its slot.
 *
 * A block ends every path with DONE, RETURN, BREAK, CONTINUE or a jump;
 * DONE leaves its result. The compiler gives the deepest the stack gets
 * (stack), counting from the empty stack of the block, the locals apart.
 *
 * A local without a name, DGXT_NONE16 in the table of locals, is one the
 * code keeps for itself: the lists of a loop foreach and the count of its
 * turns (FOREACH_START_L). No name finds it, and info locals does not give
 * it.
 *
 * After the code, at the next offset divisible by 4, lie, in the block of
 * a procedure, nparams uint16_t, the default value of each parameter; then
 * nlocals uint16_t, the constant of the name of each local; then nranges
 * dgxt_range_t (dgxt_block_defaults(), dgxt_block_locals(),
 * dgxt_block_ranges() of dgx_tcl_priv.h). What only the messages of an
 * error read, the lines and the text, lies in a dgxt_bdebug_t of its own.
 */
typedef enum
{
    DGXT_BLOCK_SCRIPT,
    DGXT_BLOCK_PROC,
    DGXT_BLOCK_BODY,
    DGXT_BLOCK_EXPR,
} dgxt_block_kind_t;

typedef struct
{
    uint32_t code;    /* offset of the code, divisible by 4 */
    uint16_t size;    /* bytes of code */
    uint16_t stack;   /* the deepest the stack of values gets */
    uint16_t nranges; /* exception ranges */
    uint16_t parent;  /* BODY, EXPR: the block whose frame it runs in, or DGXT_NONE16 at the global level; PROC: its class, DGXT_METHOD_* */
    uint16_t name;    /* constant: the procedure's name, or DGXT_NONE16 */
    uint16_t file;    /* constant: the name of the file */
    uint8_t  kind;    /* dgxt_block_kind_t */
    uint8_t  nlocals; /* PROC: its locals; BODY, EXPR: 0, the locals being the parent's */
    uint8_t  nparams; /* PROC: its parameters, the first of its locals; others 0 */
    uint8_t  flags;   /* PROC: DGXT_PROC_*, below; BODY, EXPR: DGXT_BLOCK_NAMED or 0; SCRIPT: 0 */
} dgxt_block_t;

/* dgxt_block_t::flags of a body or an expression: its variables are found by their names in the frame it is run in */
#define DGXT_BLOCK_NAMED 1u

/*
 * What the messages of an error read of a block, in a module that keeps
 * tables of lines or the text of its files: the lines its code comes from
 * and the commands of that text it holds.
 */
typedef struct
{
    uint32_t lines;  /* offset of nlines dgxt_line_t */
    uint32_t cmds;   /* offset of ncmds dgxt_cmdmap_t */
    uint32_t line;   /* the line of the file the block's text begins on; 0 in a module without lines */
    uint16_t nlines; /* entries of the line table */
    uint16_t ncmds;  /* commands placed in the text; 0 without text */
    uint16_t source; /* constant: the text of the file, or DGXT_NONE16 when the module keeps none */
    uint16_t reserved;
} dgxt_bdebug_t;

/*
 * Lines: the instructions from addr up to the addr of the next entry come
 * from line block->line + delta of the file. Entries are in increasing
 * order of addr; an instruction before the first entry has the block's line.
 * A module without lines has no entries, and the line of every instruction
 * is 0, not known. The code of a text that is no part of the file as it is
 * written, words joined or a word with backslash sequences, has the line
 * the text begins on in the file and the newlines of the text before it,
 * as Tcl counts the lines of a script it is given.
 */
typedef struct
{
    uint16_t addr;
    uint16_t delta;
} dgxt_line_t;

/*
 * A command of a block, in a module that keeps the text of its files: its
 * code is [start, end) of the block's code, its text len bytes from text in
 * the block's source. A command inside another, in one of its words or in a
 * body compiled in place, comes after it: the commands are in the order of
 * their starts, the one holding another first, so the last one whose code
 * holds an address is the innermost command there. DGXT_CMD_DIRECT marks a
 * command that Tcl would evaluate directly as it reads the file, not
 * compiled: one at the top level of a file, or in a [script] of a word of
 * such a command; the chain of an error that ends a script quotes each of
 * them, as Tcl's does. DGXT_CMD_TEXT marks a command whose text the source
 * of the block does not hold as it is: one of a script or an expression
 * made of several words joined, as eval, uplevel and expr join theirs, or
 * of a word with backslash sequences. Its text is then a string constant
 * of the module, `text` its number and len the bytes of it the command is,
 * from its start.
 */
#define DGXT_CMD_DIRECT 1u
#define DGXT_CMD_TEXT   2u

typedef struct
{
    uint16_t start, end;
    uint32_t text;
    uint16_t len; /* bytes of its text, 65535 at most: a message quotes 150 */
    uint8_t  flags;
    uint8_t  reserved;
} dgxt_cmdmap_t;

/*
 * An exception range: what happens when an instruction at an address in
 * [start, end) raises an exception. Inner ranges come before the ranges
 * that hold them; ranges that are not nested do not overlap, and ranges of
 * the same addresses are nested in the order they come.
 *
 *   DGXT_RANGE_CATCH  takes any exception: the stack is cut to depth, the
 *                     code (an integer: 1 error, 2 return, 3 break, 4
 *                     continue) and the result are pushed, the result on
 *                     top, and execution goes on at target; target2 is the
 *                     line the line of an error in it counts from, counted
 *                     from the line of the block: that of the script of
 *                     the catch, or 0 in a procedure, whose body Tcl counts
 *                     from, but for a script of a try that Tcl runs
 *                     uncompiled (DGXT_RANGE_INFO), counted from itself;
 *                     DGXT_NONE16 for a script Tcl compiles in place, a
 *                     try's, whose lines count as those around it do
 *   DGXT_RANGE_LOOP   takes break, going on at target, and continue, going
 *                     on at target2 unless it is DGXT_NONE16; the stack is
 *                     cut to depth
 *   DGXT_RANGE_INFO   takes nothing: an error that leaves it adds to its
 *                     chain of calls the line Tcl adds when the error leaves
 *                     a script of a command that Tcl runs uncompiled, which
 *                     `what` names (dgxt_info_t): ("foreach" body line 2).
 *                     The line counts from target2, as for a catch. Unless
 *                     target is DGXT_NONE16, the error is then said to be at
 *                     target, an instruction of that command outside the
 *                     script, as an error of the command itself: invoked
 *                     from within it. The error goes on to the ranges that
 *                     hold this one, which come after it, and are just the
 *                     ranges that hold target
 *
 * what is 0 but for DGXT_RANGE_INFO.
 */
typedef enum
{
    DGXT_RANGE_CATCH,
    DGXT_RANGE_LOOP,
    DGXT_RANGE_INFO,
} dgxt_range_kind_t;

typedef struct
{
    uint16_t start, end;
    uint16_t target, target2;
    uint16_t depth;
    uint8_t  kind; /* dgxt_range_kind_t */
    uint8_t  what; /* DGXT_RANGE_INFO: dgxt_info_t */
} dgxt_range_t;

/*
 * The scripts of DGXT_RANGE_INFO. Tcl compiles a script in place, adding
 * nothing to the chain of calls, inside a procedure; elsewhere it runs some
 * commands uncompiled, and each adds a line: foreach, lmap and dict for
 * anywhere at the global level, while and for at the top level of a file,
 * and try at the global level when it has a handler, or a handler of more
 * than two variables or a trap of an empty pattern anywhere, or at the top
 * level of a file; switch at the top level of a file, and anywhere unless
 * its options end with -- or it has none and its patterns and bodies are
 * one list, with patterns written as they are; and eval, whose words with
 * no substitution are compiled with the module, where Tcl compiles them
 * when eval runs, and tells of them as of a script it runs. Tcl compiles
 * the script of eval as it compiles one outside a procedure, even in one,
 * so foreach, lmap, dict for and try with a handler add their lines there
 * as at the global level. The texts are those of Tcl.
 *
 * A word that is no plain text, one written with a backslash sequence,
 * Tcl does not compile in place either, anywhere. With such a word for a
 * condition or a script, if, while, for with any but its first script,
 * foreach, lmap and dict for with such a body, and try with such a handler
 * or finally script run uncompiled, each adding its lines as above. The
 * script of catch, the body of try, the first script of for and the words
 * of expr are evaluated when the command runs, the command compiled; so
 * are the conditions and the scripts of if, and the conditions of while
 * and for, when those run uncompiled. An error that leaves one of these
 * adds no line, and is then at the command, which the chain quotes after
 * the command the error began in (DGXT_INFO_LATE); one of the expression
 * itself is at the command already. Tcl compiles such a script, and every
 * script of a command it runs uncompiled, as it compiles that of eval. A
 * catch with a variable it compiles only in a procedure: elsewhere it runs
 * it uncompiled, which adds nothing, and so does the catch at the top
 * level of a file, which Tcl evaluates itself.
 * The range of an arm of switch has a depth of at least 1: the code keeps
 * the pattern that matched under the stack of the arm while it runs.
 */
typedef enum
{
    DGXT_INFO_FOREACH,     /* ("foreach" body line N) */
    DGXT_INFO_LMAP,        /* ("lmap" body line N) */
    DGXT_INFO_DICT_FOR,    /* ("dict for" body line N) */
    DGXT_INFO_WHILE,       /* ("while" body line N) */
    DGXT_INFO_FOR,         /* ("for" body line N) */
    DGXT_INFO_FOR_START,   /* ("for" initial command) */
    DGXT_INFO_FOR_NEXT,    /* ("for" loop-end command) */
    DGXT_INFO_TRY,         /* ("try" body line N) */
    DGXT_INFO_TRY_ON,      /* ("try ... on" handler line N) */
    DGXT_INFO_TRY_TRAP,    /* ("try ... trap" handler line N) */
    DGXT_INFO_TRY_FINALLY, /* ("try ... finally" body line N) */
    DGXT_INFO_TRY_VARS,    /* the variables of a handler set: nothing is added, and an error there quotes no command */
    DGXT_INFO_SWITCH_ARM,  /* ("pattern" arm line N): the pattern matched is the value under the stack of the range, depth - 1 */
    DGXT_INFO_EVAL,        /* ("eval" body line N): eval of words with no substitution, compiled with the module */
    DGXT_INFO_FOREACH_TEXT, /* the turn of foreach whose body comes from a substitution: run as a text, which says ("foreach" body line N) */
    DGXT_INFO_LMAP_TEXT,    /* the same of lmap */
    DGXT_INFO_LATE,         /* a script or an expression Tcl evaluates when its command runs: nothing is added, the error is then at the command */
    DGXT_INFO_COUNT
} dgxt_info_t;

/*
 * A procedure: its block, whose name is the procedure's. In a module
 * without lines a procedure that no name reaches when the module runs has
 * none, DGXT_NONE16: proc defines nothing for it, the module calls it by
 * its number (DGXT_NAME_OWN), and an error names it by its number, which
 * the tables of lines beside the module turn back into its name. Its parameters
 * are the first nparams locals of the block, named in the block's table of
 * locals. Its defaults have a constant for each parameter: its default
 * value, or DGXT_NONE16 when it has none. With
 * DGXT_PROC_ARGS the last parameter is args, which takes the words left
 * over as a list, the empty list when there are none: as in Tcl, args has
 * no default value, and its entry is DGXT_NONE16.
 */
#define DGXT_PROC_ARGS 1u
/*
 * DGXT_PROC_KEEP: the body may change a parameter, so a call keeps a copy
 * of each parameter as the call set it, for info level to give the words
 * of the call (dgx_tcl_priv.h). Without it the parameters are the words
 * until something else changes one, which keeps them first.
 */
#define DGXT_PROC_KEEP 2u
/*
 * DGXT_PROC_HEAP: never in a module; set when a module the compiler on the
 * chip made is loaded, which may go while values it made live on: the
 * default values of the parameters are pushed from the strings of the
 * interpreter, as PUSH_HEAP pushes constants, and the call goes the long
 * way.
 */
#define DGXT_PROC_HEAP 4u

/*
 * The signature of a procedure, as a module that calls the procedure of
 * another module keeps it (DGXT_NAME_PROC): its parameters, args among
 * them; how many of them a call must give, those up to the last one
 * without a default value, args not counted; and whether the last is args.
 */
#define DGXT_PROC_SIG(nparams, required, args) ((uint32_t)(nparams) | (uint32_t)(required) << 8 | ((args) ? 1u << 16 : 0u))
#define DGXT_PROC_SIG_PARAMS(sig)              ((sig) & 0xffu)
#define DGXT_PROC_SIG_REQUIRED(sig)            ((sig) >> 8 & 0xffu)
#define DGXT_PROC_SIG_ARGS(sig)                ((sig) >> 16 & 1u)

/*
 * ---- Core commands -------------------------------------------------------
 *
 * The commands of the core, by the numbers INVOKE_CORE gives, one line each
 * in the order of the numbers: X for one with a function, N for one that
 * runs only compiled. A line gives the name; the words after it, as the
 * message wrong # args tells them; the fewest and the most of them; the
 * flags (DGXT_CORE_COMPILED and the others, dgx_tcl_priv.h); the function.
 * The numbers (dgxt_core_t), dgxt_core[] (unit.c), the functions a build
 * keeps (dgx_tcl_build.h, build_all.c) and the table of dgx_tclc -T are
 * made of this list.
 *
 * The commands cannot be redefined, so the compiler compiles many of them
 * into instructions; each also has a number, so that the executor runs it
 * when its name is known only at run time ($cmd) or its words come from
 * {*}. Those marked DGXT_CORE_COMPILED take scripts or expressions, which
 * need the compiler: the executor runs them that way only by compiling
 * them when they run, which a firmware does with the compiler on the chip
 * (DGX_TCL_COMPILER). eval is one of them. uplevel puts up frames of its
 * own for the script it runs, so only INVOKE_DYN calls it, its name under
 * its words, and the check of a module refuses INVOKE_CORE and
 * INVOKE_CORE_X of it as well.
 */
#define DGXT_CORES(X, N) \
    X(SET, "set", "varName ?newValue?", 1, 2, 0, dgxt_core_set)                                                                       \
    X(UNSET, "unset", "?-nocomplain? ?--? ?name name name ...?", 0, DGXT_CORE_ANY, 0, dgxt_core_unset)                                \
    X(INCR, "incr", "varName ?increment?", 1, 2, 0, dgxt_core_incr)                                                                   \
    X(APPEND, "append", "varName ?value ...?", 1, DGXT_CORE_ANY, 0, dgxt_core_append)                                                 \
    X(GLOBAL, "global", "?varName ...?", 0, DGXT_CORE_ANY, 0, dgxt_core_global)                                                       \
    X(INFO, "info", "subcommand ?arg ...?", 1, DGXT_CORE_ANY, 0, dgxt_cmd_info)                                                       \
    N(EXPR, "expr", "arg ?arg ...?", 1, DGXT_CORE_ANY, DGXT_CORE_COMPILED)                                                            \
    N(IF, "if", "expr1 ?then? body1 elseif expr2 ?then? body2 elseif ... ?else? ?bodyN?", 0, DGXT_CORE_ANY, DGXT_CORE_COMPILED)       \
    N(WHILE, "while", "test command", 2, 2, DGXT_CORE_COMPILED)                                                                       \
    N(FOR, "for", "start test next command", 4, 4, DGXT_CORE_COMPILED)                                                                \
    N(FOREACH, "foreach", "varList list ?varList list ...? command", 3, DGXT_CORE_ANY, DGXT_CORE_COMPILED)                            \
    X(BREAK, "break", "", 0, 0, 0, dgxt_core_break)                                                                                   \
    X(CONTINUE, "continue", "", 0, 0, 0, dgxt_core_continue)                                                                          \
    N(PROC, "proc", "name args body", 3, 3, DGXT_CORE_COMPILED)                                                                       \
    X(RETURN, "return", "?-option value ...? ?result?", 0, DGXT_CORE_ANY, 0, dgxt_core_return)                                        \
    N(CATCH, "catch", "script ?resultVarName? ?optionVarName?", 1, 3, DGXT_CORE_COMPILED)                                             \
    X(ERROR, "error", "message ?errorInfo? ?errorCode?", 1, 3, 0, dgxt_core_error)                                                    \
    X(LIST, "list", "?arg ...?", 0, DGXT_CORE_ANY, 0, dgxt_core_list)                                                                 \
    X(LINDEX, "lindex", "list ?index ...?", 1, DGXT_CORE_ANY, 0, dgxt_core_lindex)                                                    \
    X(LLENGTH, "llength", "list", 1, 1, 0, dgxt_core_llength)                                                                         \
    X(LAPPEND, "lappend", "varName ?value ...?", 1, DGXT_CORE_ANY, 0, dgxt_core_lappend)                                              \
    X(PUTS, "puts", "?-nonewline? ?channelId? string", 1, 3, 0, dgxt_core_puts)                                                       \
    /* lists: cmd_lists.c, compile_lists.c */                                                                                         \
    X(LRANGE, "lrange", "list first last", 3, 3, 0, dgxt_cmd_lrange)                                                                  \
    X(LINSERT, "linsert", "list index ?element ...?", 2, DGXT_CORE_ANY, 0, dgxt_cmd_linsert)                                          \
    X(LREPLACE, "lreplace", "list first last ?element ...?", 3, DGXT_CORE_ANY, 0, dgxt_cmd_lreplace)                                  \
    X(LSET, "lset", "listVar ?index? ?index ...? value", 2, DGXT_CORE_ANY, 0, dgxt_cmd_lset)                                          \
    X(LSEARCH, "lsearch", "?-option value ...? list pattern", 2, DGXT_CORE_ANY, 0, dgxt_cmd_lsearch)                                  \
    X(LSORT, "lsort", "?-option value ...? list", 1, DGXT_CORE_ANY, 0, dgxt_cmd_lsort)                                                \
    X(LREVERSE, "lreverse", "list", 1, 1, 0, dgxt_cmd_lreverse)                                                                       \
    X(LREPEAT, "lrepeat", "count ?value ...?", 1, DGXT_CORE_ANY, 0, dgxt_cmd_lrepeat)                                                 \
    X(LASSIGN, "lassign", "list ?varName ...?", 1, DGXT_CORE_ANY, 0, dgxt_cmd_lassign)                                                \
    X(JOIN, "join", "list ?joinString?", 1, 2, 0, dgxt_cmd_join)                                                                      \
    X(SPLIT, "split", "string ?splitChars?", 1, 2, 0, dgxt_cmd_split)                                                                 \
    X(CONCAT, "concat", "?arg ...?", 0, DGXT_CORE_ANY, 0, dgxt_cmd_concat)                                                            \
    X(LMAP, "lmap", "varList list ?varList list ...? command", 3, DGXT_CORE_ANY, DGXT_CORE_COMPILED, dgxt_cmd_lmap)                   \
    /* strings: cmd_strings.c, cmd_format.c */                                                                                        \
    X(STRING, "string", "subcommand ?arg ...?", 1, DGXT_CORE_ANY, 0, dgxt_cmd_string)                                                 \
    X(FORMAT, "format", "formatString ?arg ...?", 1, DGXT_CORE_ANY, 0, dgxt_cmd_format)                                               \
    X(SCAN, "scan", "string format ?varName ...?", 2, DGXT_CORE_ANY, 0, dgxt_cmd_scan)                                                \
    /* dictionaries: cmd_dict.c, compile_dict.c; DICT_PAIRS is not a command a script names: dict for compiles to it */               \
    X(DICT, "dict", "subcommand ?arg ...?", 1, DGXT_CORE_ANY, 0, dgxt_cmd_dict)                                                       \
    X(DICT_PAIRS, "dict for pairs", "dictionary", 1, 1, DGXT_CORE_INNER, dgxt_cmd_dict_pairs)                                         \
    /* structures: compile_struct.c, cmd_struct.c */                                                                                  \
    N(STRUCT, "struct", "name fields", 2, 2, DGXT_CORE_COMPILED)                                                                      \
    /* errors: compile_errors.c, cmd_core.c */                                                                                        \
    N(TRY, "try", "body ?handler ...? ?finally script?", 1, DGXT_CORE_ANY, DGXT_CORE_COMPILED)                                        \
    X(THROW, "throw", "type message", 2, 2, 0, dgxt_core_throw)                                                                       \
    /* procedures and names: cmd_info.c, compile_switch.c; SWITCH_OPTION is not a command a script names: switch compiles to it */    \
    X(UPVAR, "upvar", "?level? otherVar localVar ?otherVar localVar ...?", 2, DGXT_CORE_ANY, 0, dgxt_cmd_upvar)                       \
    N(SWITCH, "switch", "?-option ...? string ?pattern body ...? ?default body?", 2, DGXT_CORE_ANY, DGXT_CORE_COMPILED)               \
    X(SWITCH_OPTION, "switch option", "string mode count pattern body", 5, 5, DGXT_CORE_INNER, dgxt_cmd_switch_option)                \
    /* time: context.c, compile_after.c */                                                                                            \
    X(AFTER, "after", "option ?arg ...?", 1, DGXT_CORE_ANY, 0, dgxt_cmd_after)                                                        \
    X(UPTIME, "uptime", "?option arg ...?", 0, 4, 0, dgxt_cmd_uptime)                                                                 \
    /* text run as a script: compile_flow.c, and eval.c when the compiler runs on the chip */                                         \
    X(EVAL, "eval", "arg ?arg ...?", 1, DGXT_CORE_ANY, DGXT_CORE_COMPILED, dgxt_core_eval)                                            \
    /* a command called in place of the procedure: compile.c, vm.c */                                                                 \
    X(TAILCALL, "tailcall", "?command? ?arg ...?", 0, DGXT_CORE_ANY, 0, dgxt_core_tailcall)                                           \
    /* constants, and the members of an enum a file gives: compile.c */                                                               \
    N(CONST, "const", "varName value", 2, 2, DGXT_CORE_COMPILED)                                                                      \
    N(ENUM, "enum", "name ?member ...?", 1, DGXT_CORE_ANY, DGXT_CORE_COMPILED)                                                        \
    /* a script run in the variables of a frame below: compile.c, vm.c */                                                             \
    X(UPLEVEL, "uplevel", "?level? command ?arg ...?", 1, DGXT_CORE_ANY, DGXT_CORE_DYN, dgxt_core_uplevel)                            \
    /* a procedure under another name: compile.c, vm.c */                                                                             \
    X(RENAME, "rename", "oldName newName", 2, 2, 0, dgxt_core_rename)                                                                 \
    /* traces of variables: vm.c */                                                                                                   \
    X(TRACE, "trace", "option ?arg ...?", 1, DGXT_CORE_ANY, 0, dgxt_core_trace)                                                       \
    /* bytes: cmd_binary.c */                                                                                                         \
    X(BINARY, "binary", "subcommand ?arg ...?", 1, DGXT_CORE_ANY, 0, dgxt_cmd_binary)                                                 \
    /* subcommands of dict and string called by numbers of their own, no commands a script names: "dict get" compiles to DICT_GET */  \
    X(DICT_EXISTS, "dict exists", "dictionary key ?key ...?", 2, DGXT_CORE_ANY, DGXT_CORE_INNER, dgxt_cmd_dict_exists)                \
    X(DICT_GET, "dict get", "dictionary ?key ...?", 1, DGXT_CORE_ANY, DGXT_CORE_INNER, dgxt_cmd_dict_get)                             \
    X(DICT_INCR, "dict incr", "dictVarName key ?increment?", 2, 3, DGXT_CORE_INNER, dgxt_cmd_dict_incr)                               \
    X(DICT_SET, "dict set", "dictVarName key ?key ...? value", 3, DGXT_CORE_ANY, DGXT_CORE_INNER, dgxt_cmd_dict_set)                  \
    X(STRING_INDEX, "string index", "string charIndex", 2, 2, DGXT_CORE_INNER, dgxt_cmd_string_index)                                 \
    X(STRING_LENGTH, "string length", "string", 1, 1, DGXT_CORE_INNER, dgxt_cmd_string_length)                                        \
    X(STRING_RANGE, "string range", "string first last", 3, 3, DGXT_CORE_INNER, dgxt_cmd_string_range)                                \
    /* integers of 64 bits: wide.c; int64_t() of expr is compiled to it too */                                                        \
    X(INT64, "int64_t", "number", 1, 1, 0, dgxt_cmd_int64)

#define DGXT_CORE_NUMBER(core, ...) DGXT_CORE_##core,
typedef enum
{
    DGXT_CORES(DGXT_CORE_NUMBER, DGXT_CORE_NUMBER)
    DGXT_CORE_COUNT
} dgxt_core_t;
#undef DGXT_CORE_NUMBER
_Static_assert(DGXT_CORE_SET == 0 && DGXT_CORE_PUTS == 21 && DGXT_CORE_BINARY == 55 && DGXT_CORE_STRING_RANGE == 62,
               "modules hold the numbers of the core commands: a change of them raises DGXT_VERSION");

/*
 * ---- Instructions --------------------------------------------------------
 *
 * The machine works on a stack of values. An instruction is a byte, then
 * its operands: u8, i8, or u16 little-endian, at any alignment. A target is
 * a u16 offset from the start of the block, which must be the start of an
 * instruction. "Pops a, b" takes b from the top and a under it; "pushes"
 * puts on top. A value that a command leaves is called its result.
 *
 * Any instruction may raise an error, an exception of code 1 with the
 * message as its result; the exception ranges of the block (dgxt_range_t)
 * say where it goes. An instruction raises at its own address; a call
 * raises at the address of the INVOKE when the called frame ends with an
 * exception. When no range of the block takes an exception, the frame
 * ends:
 *
 *   - error: the frame ends with the error, which goes to the caller;
 *   - return (code 2): the frame ends normally with the result;
 *   - break, continue: the error invoked "break" outside of a loop, or
 *     invoked "continue" outside of a loop, raised by the frame's caller,
 *     or ending the script.
 *
 * Operands, in the order they follow the opcode:
 *
 *   const   u16  a constant
 *   int     i8   an integer
 *   i32     i32  an integer, little-endian like all
 *   f32     f32  the bits of a float, little-endian
 *   cmp     u8   the outcomes of a comparison a jump takes, and its operator, below
 *   n       u8   a count
 *   target  u16  a target
 *   name    u16  a name of the module; a variable name for the forms .g and
 *                .ge and GLOBAL, a command name without a signature, or a
 *                procedure of another module, for INVOKE and INVOKE_X
 *   slot    u8   a local of the frame
 *   core    u8   a dgxt_core_t
 *   fn      u8   a dgxt_fn_t (dgx_tcl_priv.h)
 *   proc    u16  a procedure of the module
 *   flags   u8
 *   ms      i32  milliseconds
 */
typedef enum
{
    DGXT_I_INVALID, /* never valid: zeroed memory does not run */

    /* ---- Values ---- */
    DGXT_I_PUSH_EMPTY,  /* pushes the empty string */
    DGXT_I_PUSH_CONST,  /* const: pushes the constant: a module string, a module list, or a block of code (DGXT_CODE) */
    DGXT_I_PUSH_INT,    /* int: pushes the integer */
    DGXT_I_POP,         /* pops a value */
    DGXT_I_POPN,        /* n >= 1: pops n values */
    DGXT_I_SWAP,        /* pops a, b; pushes b, a */
    DGXT_I_PICK,        /* n: pushes a copy of the value n places below the top, 0 being the top */
    DGXT_I_CONCAT,      /* n >= 2: pops n values, pushes a string of their texts joined, the deepest first */
    DGXT_I_LIST,        /* n: pops n values, pushes a list of them, the deepest first; n = 0 pushes the empty list */
    DGXT_I_LIST_CONCAT, /* n >= 1: pops n values, reads each as a list, pushes a list of all their elements in order */
    DGXT_I_LIST_ADD,    /* n: pops a value and appends it to the list n places below the top after the pop, which is a list or empty */

    /* ---- Flow ---- */
    DGXT_I_JUMP,       /* target: goes on at target */
    DGXT_I_JUMP_TRUE,  /* target: pops a value and goes on at target if it is true */
    DGXT_I_JUMP_FALSE, /* target: pops a value and goes on at target if it is false */
    DGXT_I_DONE,       /* pops a value: the frame ends normally with it */
    DGXT_I_RETURN,     /* pops a value: raises return (code 2) with it */
    DGXT_I_BREAK,      /* raises break (code 3) with the empty string */
    DGXT_I_CONTINUE,   /* raises continue (code 4) with the empty string */

    /* ---- Commands ---- */
    DGXT_I_INVOKE_CORE,   /* core, n: pops n words, runs the core command with them after its name, pushes its result */
    DGXT_I_INVOKE,        /* name, n: pops n words, calls the command the name links to with them, pushes its result */
    DGXT_I_INVOKE_DYN,    /* n >= 1: pops n words, the deepest being the name of the command, looked up now; pushes its result */
    DGXT_I_INVOKE_CORE_X, /* core: pops a value read as a list of the words; otherwise as INVOKE_CORE */
    DGXT_I_INVOKE_X,      /* name: pops a value read as a list of the words; otherwise as INVOKE */
    DGXT_I_INVOKE_DYN_X,  /* pops a value read as a list of the words, the name first; otherwise as INVOKE_DYN */
    DGXT_I_INVOKE_C,      /* name, n: pops the n words of a command in C laid out by its description, calls it, pushes its result */
    DGXT_I_INVOKE_C_X,    /* name, n, const: pops n words as written, which the string const tells apart, below; otherwise as INVOKE_C */
    DGXT_I_TAILCALL,      /* name, n: pops n words; the procedure ends, and the command the name links to is called in its place, below */
    DGXT_I_TAILCALL_X,    /* pops a value read as a list of the words, the name first, looked up now; otherwise as TAILCALL */
    DGXT_I_PROC,         /* proc: defines the procedure under its name */
    DGXT_I_STRUCT,        /* const: defines the struct whose type is the list constant, below */
    DGXT_I_GLOBAL,        /* slot, name: makes the local an alias of the global variable */
    DGXT_I_FOREACH_START, /* n >= 1: reads the n values on top as lists, in place; pushes the integer 0 */
    DGXT_I_FOREACH_NEXT,  /* n >= 1, target, then n bytes c1 .. cn >= 1: the next turn of a foreach, below */
    DGXT_I_OPTIONS,       /* the top is a code of catch, left there; pushes the return options of that completion */
    DGXT_I_TRY_MATCH,     /* const, target: the top is a code of catch, left there; goes on at target when the handler const takes it */
    DGXT_I_OUTCOME,       /* pops c, the code of catch above its result r; pushes the rest of the outcome of that completion, below */
    DGXT_I_DURING,        /* pops r, o, p, c, v: an outcome interrupted by a completion; pushes the outcome of the completion, below */
    DGXT_I_RAISE,         /* pops r, o, p: an outcome; goes on with r pushed, or raises the exception o tells of, below */

    /* ---- Expressions ---- */
    DGXT_I_TRY_NUM, /* the top becomes the number it reads as, if it reads as one */

    /* the operators: DGXT_I_OP + a dgxt_expr_op_t up to DGXT_OP_BITOR; unary ones pop a, binary ones a, b; push the result */
    DGXT_I_OP,
    DGXT_I_NEG = DGXT_I_OP,
    DGXT_I_PLUS,
    DGXT_I_NOT,
    DGXT_I_BITNOT,
    DGXT_I_POW,
    DGXT_I_MUL,
    DGXT_I_DIV,
    DGXT_I_MOD,
    DGXT_I_ADD,
    DGXT_I_SUB,
    DGXT_I_SHL,
    DGXT_I_SHR,
    DGXT_I_SHLU,
    DGXT_I_SHRU,
    DGXT_I_LT,
    DGXT_I_GT,
    DGXT_I_LE,
    DGXT_I_GE,
    DGXT_I_EQ,
    DGXT_I_NE,
    DGXT_I_STR_EQ,
    DGXT_I_STR_NE,
    DGXT_I_STR_LT,
    DGXT_I_STR_GT,
    DGXT_I_STR_LE,
    DGXT_I_STR_GE,
    DGXT_I_IN,
    DGXT_I_NI,
    DGXT_I_BITAND,
    DGXT_I_BITXOR,
    DGXT_I_BITOR,

    DGXT_I_CALL_FN, /* fn, n: pops n arguments, pushes the value of the math function */

    /* ---- Variables: DGXT_I_VAR + operation * DGXT_FORMS + form, below ---- */
    DGXT_I_VAR,
    DGXT_I_LOAD_L = DGXT_I_VAR,
    DGXT_I_LOAD_G,
    DGXT_I_LOAD_S,
    DGXT_I_LOAD_LE,
    DGXT_I_LOAD_GE,
    DGXT_I_STORE_L,
    DGXT_I_STORE_G,
    DGXT_I_STORE_S,
    DGXT_I_STORE_LE,
    DGXT_I_STORE_GE,
    DGXT_I_INCR_L,
    DGXT_I_INCR_G,
    DGXT_I_INCR_S,
    DGXT_I_INCR_LE,
    DGXT_I_INCR_GE,
    DGXT_I_APPEND_L,
    DGXT_I_APPEND_G,
    DGXT_I_APPEND_S,
    DGXT_I_APPEND_LE,
    DGXT_I_APPEND_GE,
    DGXT_I_LAPPEND_L,
    DGXT_I_LAPPEND_G,
    DGXT_I_LAPPEND_S,
    DGXT_I_LAPPEND_LE,
    DGXT_I_LAPPEND_GE,
    DGXT_I_UNSET_L,
    DGXT_I_UNSET_G,
    DGXT_I_UNSET_S,
    DGXT_I_UNSET_LE,
    DGXT_I_UNSET_GE,
    DGXT_I_EXISTS_L,
    DGXT_I_EXISTS_G,
    DGXT_I_EXISTS_S,
    DGXT_I_EXISTS_LE,
    DGXT_I_EXISTS_GE,
    DGXT_I_LOAD_LIST_L,
    DGXT_I_LOAD_LIST_G,
    DGXT_I_LOAD_LIST_S,
    DGXT_I_LOAD_LIST_LE,
    DGXT_I_LOAD_LIST_GE,

    /* ---- Short forms of common sequences, below ---- */
    DGXT_I_VAR_END,
    DGXT_I_PUSH_I32 = DGXT_I_VAR_END, /* i32: pushes the integer */
    DGXT_I_PUSH_FLOAT,                /* f32: pushes the float */
    DGXT_I_JUMP_CMP,                  /* cmp, target: pops a, b; goes on at target when the outcome of their comparison is among cmp */
    DGXT_I_JUMP_CMP_K,                /* i32, cmp, target: pops a; as JUMP_CMP with the integer for b */
    DGXT_I_JUMP_CMP_LL,               /* slot, slot, cmp, target: as JUMP_CMP with two locals for a, b */
    DGXT_I_JUMP_CMP_LK,               /* slot, i32, cmp, target: as JUMP_CMP with a local for a, the integer for b */
    DGXT_I_LINDEX_K,                  /* i32: pops a value read as a list, pushes its element at a constant index, below */
    DGXT_I_STORE_L_VOID,              /* slot: as STORE_L, pushing nothing */
    DGXT_I_STORE_G_VOID,              /* name: as STORE_G, pushing nothing */
    DGXT_I_INCR_L_VOID,               /* slot: as INCR_L, pushing nothing */
    DGXT_I_INCR_G_VOID,               /* name: as INCR_G, pushing nothing */
    DGXT_I_INCR_L_K,                  /* slot, int: as INCR_L with the increment int, popping and pushing nothing */
    DGXT_I_INCR_G_K,                  /* name, int: as INCR_G with the increment int, popping and pushing nothing */
    DGXT_I_INVOKE_C_K,                /* name, n, const: as INVOKE_C, its words after the first n the cells of the constant, below */
    DGXT_I_INVOKE_C8,                 /* name8, n: INVOKE_C of a name numbered below 256, its number in a byte */
    DGXT_I_INVOKE_C_K8,               /* name8, n, const: INVOKE_C_K of a name numbered below 256 */
    DGXT_I_PAUSE,                     /* flags, i32: after i32, or after next i32, with the integer written as it is, below */

    /* MUL, DIV, ADD, SUB with the float f32 for b: pop a, push the result */
    DGXT_I_MUL_KF,
    DGXT_I_DIV_KF,
    DGXT_I_ADD_KF,
    DGXT_I_SUB_KF,

    /* the binary operators with the integer i32 for b: DGXT_I_OPK + a dgxt_expr_op_t - DGXT_OP_POW; pop a, push the result */
    DGXT_I_OPK,
    DGXT_I_POW_K = DGXT_I_OPK,
    DGXT_I_MUL_K,
    DGXT_I_DIV_K,
    DGXT_I_MOD_K,
    DGXT_I_ADD_K,
    DGXT_I_SUB_K,
    DGXT_I_SHL_K,
    DGXT_I_SHR_K,
    DGXT_I_SHLU_K,
    DGXT_I_SHRU_K,
    DGXT_I_LT_K,
    DGXT_I_GT_K,
    DGXT_I_LE_K,
    DGXT_I_GE_K,
    DGXT_I_EQ_K,
    DGXT_I_NE_K,
    DGXT_I_STR_EQ_K,
    DGXT_I_STR_NE_K,
    DGXT_I_STR_LT_K,
    DGXT_I_STR_GT_K,
    DGXT_I_STR_LE_K,
    DGXT_I_STR_GE_K,
    DGXT_I_IN_K,
    DGXT_I_NI_K,
    DGXT_I_BITAND_K,
    DGXT_I_BITXOR_K,
    DGXT_I_BITOR_K,

    DGXT_I_PUSH_HEAP, /* const: pushes the string of the interpreter the module keeps for a string or list constant, below */

    DGXT_I_LLENGTH, /* pops a value read as a list, pushes the number of its elements, below */
    DGXT_I_CASE,    /* const, target: goes on at target when the text of the top, left there, is the string const, below */

    /* foreach in a procedure, its state in locals without names */
    DGXT_I_FOREACH_START_L, /* n >= 1, slot: pops the n values on top, reads them as lists into the locals from slot on, and 0 into the next */
    DGXT_I_FOREACH_NEXT_L,  /* n >= 1, slot, target, then n bytes c1 .. cn >= 1: as FOREACH_NEXT, the state in the locals from slot on */
    DGXT_I_FOREACH_END_L,   /* n >= 1, slot: the n + 1 locals from slot on are left without a value, the loop over */

    /* the fields of the owner a method names as variables of its class, below */
    DGXT_I_PARAM,          /* number, const: pushes variable number of the class, the const its name */
    DGXT_I_PARAM_SET,      /* number, const: pops a value and writes it to the parameter, pushes what the parameter holds then */
    DGXT_I_PARAM_SET_VOID, /* number, const: as PARAM_SET, pushing nothing */
    DGXT_I_PARAM_INCR,     /* number, const: pops an increment and adds it to the parameter, pushes what it holds then */
    DGXT_I_PARAM_INCR_K,   /* number, const, int: as PARAM_INCR with the increment int, popping and pushing nothing */
    DGXT_I_FIELD,          /* number, name: pushes field number of the owner, which name, of kind DGXT_NAME_FIELD, names */

    /* the calls of a command in C whose result is not used, below */
    DGXT_I_INVOKE_C_V,    /* name, n: as INVOKE_C, its result let go */
    DGXT_I_INVOKE_C8_V,   /* name8, n: as INVOKE_C8, its result let go */
    DGXT_I_INVOKE_C_K_V,  /* name, n, const: as INVOKE_C_K, its result let go */
    DGXT_I_INVOKE_C_K8_V, /* name8, n, const: as INVOKE_C_K8, its result let go */

    /* the objects the scripts make, below */
    DGXT_I_OBJVAR,     /* slot, number: makes the local stand for variable number of the object of the method, which pushes nothing */
    DGXT_I_OBJ_NEW,    /* class, n: pops n words, makes an object of the class named by its number and runs its constructor, pushes it */
    DGXT_I_OBJ_CREATE, /* class, n: as OBJ_NEW, the first of the n words its name */

    /* MUL, DIV, ADD, SUB with the local slot for b: pop a, push the result */
    DGXT_I_MUL_L,
    DGXT_I_DIV_L,
    DGXT_I_ADD_L,
    DGXT_I_SUB_L,

    /* lset of a variable at one index, below */
    DGXT_I_LSET_L, /* slot: pops an index and a value, sets the element of the list in the local, pushes the list */
    DGXT_I_LSET_G, /* name: the same of the list in the global variable */

    /* upvar of one variable of the caller, below */
    DGXT_I_UPVAR_L, /* slot: pops the name of a variable of the caller, makes the local stand for it */

    /* the elements of a vector, below */
    DGXT_I_ELEM,      /* what, shape, variable, two i8: pops the numbers of an index, then a value; reads or writes the element */
    DGXT_I_ELEM_CALL, /* 0 for vector get, 1 for vector set: the call that follows is made here when its words are a vector and integers */

    /*
     * The first of several instructions run as one, below: named by the operation, by where its operands come from and by
     * where its result goes: L a local, S the stack, K an integer of 8 bits, F a float
     */
    DGXT_I_JOINED,
    DGXT_I_ADD_LLS = DGXT_I_JOINED, /* load.l a, add.l b */
    DGXT_I_SUB_LLS,
    DGXT_I_MUL_LLS,
    DGXT_I_ADD_LLL,                 /* load.l a, add.l b, store.l.void d */
    DGXT_I_MUL_LLL,
    DGXT_I_ADD_SLL,                 /* add.l b, store.l.void d */
    DGXT_I_ADD_LKS,                 /* load.l a, add.k k */
    DGXT_I_SUB_LKS,
    DGXT_I_MUL_LKS,
    DGXT_I_ADD_LFS,                 /* load.l a, add.kf f */
    DGXT_I_MUL_LFS,
    DGXT_I_MOD_SLS,                 /* load.l b, mod */
    DGXT_I_MOVE_LL,                 /* load.l a, store.l.void d */
    DGXT_I_LOAD_LL,                 /* load.l a, load.l b */
    DGXT_I_INCR_LL,                 /* load.l a, incr.l.void d */
    DGXT_I_LINDEX_LLS,              /* load.list.l a, load.l i, invoke.core lindex 2 */
    DGXT_I_LINDEX_LLA,              /* load.list.l a, load.l i, invoke.core lindex 2, add */
    /* i, or x and y, the index of an element: elem load and load.zero, with a constant added to either; call: elem.call and its call */
    DGXT_I_ELEM_LS,                 /* load.l i, elem v */
    DGXT_I_ELEM_LLS,                /* load.l x, load.l y, elem v */
    DGXT_I_ELEM_LL,                 /* load.l i, elem v, store.l.void d */
    DGXT_I_ELEM_LLL,                /* load.l x, load.l y, elem v, store.l.void d */
    DGXT_I_ELEM_LA,                 /* load.l i, elem v, add */
    DGXT_I_ELEM_LLA,                /* load.l x, load.l y, elem v, add */
    DGXT_I_ELEM_SET_LK,             /* load.l i, push.int k, elem store.void v */
    DGXT_I_ELEM_SET_LL,             /* load.l i, load.l a, elem store.void v */
    DGXT_I_ELEM_SET_LLK,            /* load.l x, load.l y, push.int k, elem store.void v */
    DGXT_I_ELEM_SET_LLL,            /* load.l x, load.l y, load.l a, elem store.void v */
    DGXT_I_ELEM_INCR_LK,            /* load.l i, push.int k, elem incr.void v */
    DGXT_I_ELEM_GET,                /* load.l v, load.l i, call get */
    DGXT_I_ELEM_PUT_K,              /* load.l v, load.l i, push.int k, call set */
    DGXT_I_ELEM_PUT_L,              /* load.l v, load.l i, load.l a, call set */
    DGXT_I_LSET_LKL,                /* load.l i, push.int k, lset.l a, pop */
    DGXT_I_JUMP_CMP_SF,             /* push.float f, jump.cmp */
    DGXT_I_JUMP_CMP_SL,             /* load.l b, jump.cmp */
    DGXT_I_FOREACH_NEXT_LL,         /* foreach.next.l of one list and one variable, store.l.void d */
    DGXT_I_JOINED_END,

    /* new instructions go here, at the end: modules hold the numbers of those above */
    DGXT_I_PATH = DGXT_I_JOINED_END, /* what, shape, variable, i8: pops the steps of a path, then a value; reads or writes where it leads */

    /* joined instructions too: the end of a loop with a counter */
    DGXT_I_INCR_JUMP_LK, /* incr.l.k a, jump.cmp.lk of the same local */
    DGXT_I_INCR_JUMP_LL, /* incr.l.k a, jump.cmp.ll of the same local and another */

    DGXT_I_COUNT
} dgxt_insn_op_t;

/*
 * ---- What each instruction does --------------------------------------------
 *
 * PUSH_CONST of a DGXT_CONST_CODE constant pushes a DGXT_CODE value that
 * refers to the block and its module: the word a command of the program
 * takes as a body, a script or an expression. Such a value can be kept in
 * a variable and passed anywhere, so when a body or an expression is run,
 * the executor checks that the frame it is to run in is a frame of the
 * block's parent, or of the global level when it has none; otherwise it is
 * an error, not a run in the locals of another block.
 *
 * PICK lets a command use a value it pushed before others: catch and
 * unset evaluate all their words first, as Tcl does, then use them.
 *
 * CONCAT, LIST, LIST_CONCAT build words. LIST is also the whole list
 * command. A value LIST_CONCAT or an _X form cannot read as a list is an
 * error with the message of the list ("unmatched open brace in list").
 *
 * LSET_L, LSET_G are lset varName index value, the variable named in the
 * code and the index one word, which may be a list of indices: a call of
 * the core command lset, but that the name is not among its words. An
 * integer index in a list only the variable holds changes the element
 * where it lies; everything else, errors too, is left to the command,
 * which the build must keep as for INVOKE_CORE. lset of more words, or of
 * a variable known only when it runs, is INVOKE_CORE.
 *
 * ELEM is $v($x,$y), set v($x-1,$y) value and the like, where the index is
 * written as one integer or two with a comma between, each of them a value,
 * or a value + or - another. The values lie on the stack in the order
 * written, then the value to write, to add, or to give past the edge; a
 * constant from -127 to 127 after a sign lies in the instruction. The
 * variable is a local slot, a name, or, for a frame the compiler does not
 * know, a string const with its name, as the bits of what tell. A variable
 * that holds no vector is one with fields: then the values are joined to
 * the text written, by shape, which is the name of the field. An index that
 * is an integer written is LOAD_LE and the other forms of a field.
 *
 * PATH is $c($i.flap.end), set c($i.x) value and the like: a path of up
 * to DGXT_PATH_MAX steps, each of them written out, or a value, or, one at
 * most, a value + or - a constant. The steps lie on the stack in their
 * order, then the value as for ELEM, whose what it has. The low four bits
 * of shape are the number of steps; the i8, unless 0, is added to the step
 * whose number the high four bits are. A step that is no integer and holds
 * a dot, or is empty, is not one step: then the steps are joined to the
 * text written, which is a path in the forms of a field. The compiler
 * leaves a path with a name after a dot to those forms, and one step too,
 * but before ??.
 *
 * ELEM_CALL stands before a call of a command in C, vector get with an
 * index or vector set, and does what the call would do when that is one
 * element there is and the value a number; otherwise it does nothing and
 * the call runs. A module without it does the same, more slowly.
 *
 * UPVAR_L is upvar ?1? otherVar myVar in a procedure, myVar a local named
 * in the code: a call of the core command upvar with both names, which
 * leaves its empty result to PUSH_EMPTY. Any other upvar is INVOKE_CORE.
 *
 * JUMP_TRUE, JUMP_FALSE take the truth of a value as an expression does:
 * true, false, yes, no, on, off or a number; anything else is the error
 * expected boolean value but got "x", a NaN the error floating point value
 * is Not a Number, an integer outside int32_t integer overflow.
 *
 * DONE ends the frame with the value: a procedure returns it, a script
 * ends with it as its result. The compiler writes return as DONE when no
 * catch range of the block holds it, and as RETURN when one does, so that
 * catch {return 5} gives 2.
 *
 * INVOKE_CORE runs core command `core` with n words, its name not among
 * them. The compiler has checked n against dgxt_core[]; the executor checks
 * it as well, as it must for INVOKE_CORE_X, giving wrong # args: should be
 * "set varName ?newValue?". Core commands marked DGXT_CORE_COMPILED are
 * never invoked so, and the check of a module refuses INVOKE_CORE and
 * INVOKE_CORE_X of them; reached through INVOKE_DYN or INVOKE_DYN_X, they
 * are compiled then, as below, or are an error where the firmware has no
 * compiler. A command of more words than DGXT_MAX_WORDS, for which the
 * count does not fit, is compiled with its words as one list, as with {*}.
 *
 * INVOKE calls through the link of a command name: a procedure, or a
 * command of the program; when there is none, the error invalid command
 * name "x". A procedure gets a new frame on the stack of the context, the n
 * words becoming its first locals where they lie: missing parameters take
 * their default values, args takes the rest as a list, the other locals
 * start with no value. Too few or too many words is the error wrong # args:
 * should be "f x ?y? ?arg ...?", made from the procedure. The frame needs
 * room for the locals and for the stack of the block (dgxt_block_t); a
 * stack of the context without it is the error too many nested
 * evaluations (infinite loop?). The result of the procedure replaces its
 * frame on the caller's stack. A command in C gets the words laid out by
 * its description when it runs, as below.
 *
 * INVOKE_DYN looks the name up when it runs: with a leading :: removed,
 * a core command, a procedure or a command of the program, in that order.
 * The _X forms take the words as one list, built by LIST and LIST_CONCAT
 * from words written after {*}; an empty list of words, for INVOKE_DYN_X,
 * gives the empty result. How many words a list spreads into is known only
 * when it runs, so the executor checks the room for them. A core command
 * run this way works as its compiled form does, a variable it names being
 * found as the form .s finds it. One that takes scripts or expressions
 * (DGXT_CORE_COMPILED), and dict for, is compiled when it runs, its words
 * written as a list, which is a script of that one command, and runs in
 * the variables of the frame that called it; eval runs a list with no text
 * of its own as one command, and compiles any other text so. Without the
 * compiler on the chip that is an error, but for eval of a list, which
 * then runs a text that reads as a list as one command too.
 *
 * uplevel ?level? arg ?arg ...? is always a call by INVOKE_DYN. Its first
 * word is the level when it reads as one, an integer n >= 0 for n levels
 * up or #n for level n; a word that begins with # or a digit and is
 * neither is the error bad level "x", as is a level that does not exist;
 * any other word is the first of the script, at level 1, the caller's. One
 * word that is a list of several elements with no text of its own is
 * never read as a level. The script is the one word left, or the words
 * left joined as concat joins them. It runs as a body in a frame on top
 * of the frame of a command of the interpreter, above the words: its
 * variables are those of the frame of the level, found by their names, the
 * global ones at level 0; info level, upvar and uplevel in it count from
 * that frame, and a procedure it calls is one level above that frame. A
 * script written as it is comes as a DGXT_CODE value, a body of the module
 * with DGXT_BLOCK_NAMED that the compiler made of it, after a level the
 * compiler read, 1 when the call gave none. A list with no text of its
 * own runs as one command. Any other text is compiled when it runs by the
 * compiler on the chip; without it a text that reads as a list runs as
 * one command, and one that does not is an error. What the script ends
 * with is what uplevel ends with at its call: its result, or its
 * exception, return, break and continue too. An error that leaves the
 * script adds ("uplevel" body line N) to its chain of calls.
 *
 * PUSH_HEAP pushes, for a string or a list constant, a string of the
 * interpreter with its text, which the module keeps while it is loaded.
 * A module compiled while the scripts run, that defines no struct, pushes
 * its constants so: the values it makes are then the interpreter's own,
 * and its memory can go back once nothing holds it (dgx_tcl_priv.h,
 * dgxt_module_t).
 *
 * INVOKE_C calls a command in C through the link of a name with a
 * signature (dgxt_name_t), or a subcommand of a class (DGXT_NAME_METHOD),
 * which the loading of the module has checked.
 * The compiler has laid its words out by the description of the command:
 * n words, one for each word of the description in its order, defaults
 * given for those the call left out, an option at its place, a flag as
 * the integer 0 or 1, the words of args as one list. The word of an enum is
 * its number in the list of the description, as the compiler found it in
 * a literal word: a call whose word of an enum is not literal is compiled
 * to INVOKE_C_X. A body, a script or an expression is the block the
 * compiler made of it (DGXT_CODE). The executor converts each word to its
 * kind, a number checked here and an error when it is none, and checks
 * that the number of an enum is in its list, as a module may be spoiled
 * in ways its check does not see. That n is the count of the description
 * is checked when the module is loaded, against the descriptions of the
 * commands added. The stack of the block has room for the frame a command
 * that asks for something gets above its words (DGXT_NATIVE_CELLS of
 * dgx_tcl_priv.h), which the check of the module sees.
 *
 * INVOKE_C_X takes the n words in the order the call wrote them, which
 * the executor lays out by the description when it runs. The string const
 * has a byte for each of them, from the deepest:
 *
 *   DGXT_CWORD_POS          a word given in its place
 *   DGXT_CWORD_POS_LIST     a list of such words, from {*} or a run of
 *                           many words
 *   DGXT_CWORD_PAIR         a word after -options: the name of an option
 *                           and its value alternate
 *   DGXT_CWORD_PAIR_LIST    a list of such words
 *   DGXT_CWORD_OPTION + k   the value of option k, the word k of the
 *                           description, whose name the call wrote as it
 *                           is; for a flag, the integer 1; and the path
 *                           of a call of a subcommand of a class, its
 *                           word 0 of the kind self
 *
 * A word of an enum is then its text. A word of the kind given is made by
 * the executor of the options the call gave; INVOKE_C has it as the
 * integer the compiler made. A command in C reached by INVOKE,
 * INVOKE_X, INVOKE_DYN or INVOKE_DYN_X has its words laid out so too, each
 * in its place, but for those after a word "-options", which alternate. A
 * command with subcommands takes the first word as its subcommand: the
 * whole name or any unambiguous prefix. A name that is the path of an
 * instance calls the subcommand of its class the first word names so,
 * which a script never defines as a procedure.
 *
 * TAILCALL and TAILCALL_X are tailcall in the block of a procedure,
 * outside any catch range: the procedure ends there, and the command of
 * the words is called in its place, as INVOKE and INVOKE_DYN call one, from
 * the caller of the procedure. Its result is that of the procedure, and an
 * exception of the command, break and continue too, is raised at the call
 * of the procedure. The values of the frame are dropped first, then the
 * name of the command and its words lie from the cell the result of the
 * procedure was to go to, as INVOKE_DYN leaves them: a procedure called
 * gets its frame where the frame that ended lay, so a chain of such calls
 * does not grow the stack. The chain of calls of an error names it by the
 * name the words give, and quotes the words, as Tcl's errorInfo does.
 * TAILCALL calls through the link of a name, as INVOKE does; TAILCALL_X
 * looks the name up when it runs, as INVOKE_DYN_X does, and an empty list
 * ends the procedure with the empty string. The check of a module refuses
 * either outside the block of a procedure. Anywhere else tailcall is a call
 * of the core command, which keeps the words with the frame of the
 * procedure whose variables the code uses and raises return: that
 * procedure calls them in its place when it ends normally, and drops them
 * when it ends with an exception, as Tcl does.
 *
 * PROC defines procedure `proc` of the module under its name, replacing a
 * procedure of that name, and drops the links of command names: a call
 * finds a procedure only once its proc has run, as in Tcl. A struct of
 * that name is the error "p" is a struct and cannot be redefined as a
 * procedure. It pushes nothing; the compiler pushes the empty result of
 * proc.
 *
 * STRUCT defines a struct: its constant is a list of an odd number of
 * elements, at least three: the name of the struct, then the name of each
 * field and its default value, the empty string when the declaration gives
 * none; at most DGXT_MAX_FIELDS fields. The command of that name makes a
 * struct of the values of the fields, as many words as it is given, the
 * rest taking their default values; more words than fields is the error
 * too many values for struct "point": it has 2 fields, x and y. A struct
 * defined again under its name is replaced, a value made before keeping
 * the type it was made with; a procedure of that name is an error, as a
 * struct is when a procedure is defined under its name. A struct refers to
 * the list where it lies in the module, as a module string does. Like PROC
 * it drops the links of command names when the name is new, and pushes
 * nothing.
 *
 * GLOBAL makes the local `slot` an alias of the global variable `name`, so
 * that every operation on the local acts on the global. A local that is an
 * alias already, of this global variable or of another one, becomes an
 * alias of this one: global x may run again, in a loop. A local that has a
 * value of its own is the error variable "x" already exists, as for a
 * parameter. It pushes nothing.
 *
 * FOREACH_START and FOREACH_NEXT run foreach. Before the loop the n lists
 * are pushed, the first deepest; FOREACH_START reads them as lists in place
 * and pushes the integer 0, the number of turns done. FOREACH_NEXT n target
 * c1 .. cn finds that number i on top and the lists under it, the first
 * list deepest; list j has cj variables. When no list j has an element at
 * i * cj, the loop is over: it goes on at target, the stack as it was.
 * Otherwise it makes the top i + 1 and pushes the value of each variable of
 * this turn, element i * cj + k of list j or the empty string past its
 * end, from the last variable of the last list to the first of the first,
 * so that the first one ends on top; the compiler stores them one by one.
 * The executor checks that the top is an integer and the n values under it
 * are lists, as a module may be spoiled in ways the check of its code does
 * not see.
 *
 * In a procedure foreach keeps its state in locals of its own, which have
 * no names, rather than on the stack, so that nothing of the loop lies on
 * the stack while its body runs: a light context may pause there
 * (dgx_tcl.h). FOREACH_START_L n slot pops the n lists into the locals
 * slot .. slot + n - 1, read as lists, the first list the deepest, and puts
 * 0 into local slot + n. FOREACH_NEXT_L n slot target c1 .. cn is
 * FOREACH_NEXT with the lists and the count there, the stack left as it
 * is when the loop is over. FOREACH_END_L n slot, where the loop ends and
 * where break goes, leaves those n + 1 locals without a value, letting
 * the lists go.
 *
 * OPTIONS is for catch with a variable of options: the code on top, 0 when
 * the script ended normally, is that of the completion the executor
 * remembers last in the context, the last exception a catch range took; it
 * pushes the dictionary of its options as Tcl's catch gives it: the options
 * return, error or throw gave the exception, then -code and -level, and
 * for an error -errorcode, -errorinfo and -errorline; for a normal end
 * -code 0 -level 0.
 *
 * TRY_MATCH, OUTCOME, DURING and RAISE are for try. Its body runs in a
 * catch range, then the handlers are tried, the finally script runs, and
 * the outcome is raised again, as Tcl does it:
 *
 *   - TRY_MATCH const target: the top is a code of catch, as for OPTIONS,
 *     left there. const is a list constant: a code, then for trap the
 *     words of its pattern. It goes on at target when the code is that code
 *     and, with words, the exception is an error whose -errorcode is a list
 *     that begins with them. A code other than 1 has no words.
 *   - An outcome is three values, r o p, as the handlers and finally pass
 *     it on: a result; its options, the empty string for a normal end; and
 *     the place an error began, which the program is told of when the error
 *     ends a script: a module string, the name of the file, whose aux8 and
 *     aux16 hold the line (as the length of DGXT_CTEXT, dgx_tcl_priv.h), or
 *     the empty string.
 *   - OUTCOME: the top is a code of catch, as for OPTIONS, under it its
 *     result: r c. It pops the code and pushes the options of the
 *     completion, as OPTIONS makes them, and for an error its place.
 *   - DURING: under the top lie a code of catch, as for OPTIONS, and under
 *     it the outcome that the completion of that code interrupted: r o p c
 *     v. It pops the five values and pushes the outcome of the completion:
 *     v, its options as OPTIONS makes them, the empty string for 0, and its
 *     place; the options of an error (1) get -during and o, the options of
 *     a normal end written -code 0 -level 0, as Tcl does when a handler or
 *     finally fails.
 *   - RAISE pops an outcome, r o p: a normal end pushes r and goes on;
 *     otherwise it acts as return -options o r, raising the exception again
 *     as it was, its -errorinfo and -errorline kept, an error at place p.
 *
 * TRY_NUM ends expr: an expression whose value is an operand, not the
 * result of an operator, is that operand read as a number when it reads as
 * one, so expr {"0x10"} is 16 and expr {"a"} is a. A text that reads as NaN
 * is the error domain error: argument not in valid range.
 *
 * The operators and CALL_FN have the meaning Tcl 8.6 gives them, but for
 * integers of 32 bits that overflow as an error, and for < > <= >=, which
 * compare numbers only. == and != compare numbers when both operands read
 * as numbers, else strings; eq ne in ni compare strings; in, ni read the
 * right operand as a list. STR_LT, STR_GT, STR_LE and STR_GE are lt gt le
 * ge of Tcl 9: the order of two strings by their characters, as string
 * compare gives it. A string where a number is needed is the error can't
 * use non-numeric string as operand of "+", a NaN there the error can't use
 * non-numeric floating-point value as operand of "<". && || ?: are jumps,
 * so they are not instructions: what is not needed is not evaluated, as in
 * Tcl.
 *
 * Variables. An operation acts on a variable named in one of five forms:
 *
 *   .l   slot         a local of the frame
 *   .g   name         a global variable, through the link of the name
 *   .s   (none)       the name is a value on the stack, read when it runs:
 *                     ::x is global x; x(i) is field i of x; in a
 *                     procedure a local by its name in the block's table,
 *                     else one made for the frame; at the global level a
 *                     global variable
 *   .le  slot         field i of a local, i being a value on the stack
 *   .ge  name         field i of a global variable, i on the stack
 *
 * The name of .s, or the field of .le and .ge, lies under the values the
 * operation takes: it is pushed first, as Tcl substitutes words from left
 * to right. A field is that of a structure, a value with named fields, or an
 * element of a list by its index, as lindex takes one; in any other value
 * the error is can't read "x(i)": variable isn't array. i may be a path,
 * its steps separated by dots, i.f.end: each goes into the value found by
 * the one before it. A name that begins with a dot is one name to the end
 * of i, and one that begins with two dots is the name after them. An index
 * out of the list is the error can't read "x(i)": list index out of range,
 * but SET at the end of the list appends. An element can't be unset, as a
 * field can't. A field the structure does not have is the error
 * can't read "x(i)": no such field in struct; a field always has a value,
 * and UNSET of one is the error can't unset "x(i)": struct fields can't be
 * unset. Writing a field changes the structure in place while only the
 * variable holds it, and a copy of it when others do. Operations, each
 * followed by the operands of its form:
 *
 *   LOAD                 pushes the value; none is the error can't read
 *                        "x": no such variable
 *   STORE                pops a value, stores it, pushes it
 *   INCR                 pops an increment, adds it to the integer the
 *                        variable holds, or to 0 when it has no value,
 *                        pushes the sum; expected integer but got "x",
 *                        integer overflow
 *   APPEND  n >= 1       pops n values, appends their texts in order,
 *                        pushes the new value; none is an empty start
 *   LAPPEND n            pops n values, appends them to the list in order,
 *                        pushes the new value; n = 0 makes the variable
 *                        empty when it has no value
 *   UNSET   flags        pops nothing more; leaves the variable without a
 *                        value: none is the error can't unset "x": no such
 *                        variable unless flags has DGXT_UNSET_NOCOMPLAIN;
 *                        pushes nothing
 *   EXISTS               pushes the integer 1 when the variable has a value,
 *                        else 0
 *   LOAD_LIST            as LOAD, for a word read as a list (of foreach,
 *                        lindex, in, {*}): a value that reads as a list is
 *                        made one in the variable itself, its text kept, so
 *                        the next read does not parse it again; one that
 *                        does not is pushed as it is, for the command to
 *                        report, and so are a dictionary, a structure, a
 *                        reference and an int64_t, which stay what they are
 *
 * A local that GLOBAL made an alias acts on the global variable. A global
 * variable without a value is unset; its link stays. upvar, a call of the
 * core command (INVOKE_CORE UPVAR), makes a variable of the frame on top
 * stand for a variable of a frame below it or of the global level, a field
 * of a structure too: every operation on it then acts on that variable,
 * and unset leaves the link. A variable that stands for another never
 * outlives it: it lies in the same frame or above, or both are global.
 *
 * switch is compiled: the string, then for each pattern a comparison and a
 * jump to its body, compiled in place. When a string known only at run
 * time stands where Tcl reads options, INVOKE_CORE SWITCH_OPTION checks it
 * first, as the core command "switch option", a name no script writes.
 *
 * Short forms. Each does what a sequence of the instructions above does,
 * errors included, in one instruction:
 *
 *   PUSH_I32, PUSH_FLOAT  push a number, which the compiler writes for a
 *                         literal whose text is the text of that number
 *                         (1000, 1.5, but not 0x10, 08 or 1e3), so the
 *                         value has the text written
 *   JUMP_CMP...           compare a and b, a local read as LOAD_L reads
 *                         it; then jump when the outcome is in cmp: bit 0
 *                         a below b, bit 1 equal, bit 2 above, bit 3
 *                         numbers unordered (NaN). Bits 4 to 6 of cmp
 *                         name the operator: 0 compares as EQ does;
 *                         DGXT_CMP_LT, _GT, _LE, _GE compare as LT and the
 *                         others do, numbers only, and an operand that is
 *                         no number is the error of the operator named,
 *                         the one the script wrote, even when the
 *                         compiler changed the operands over. a < b is
 *                         cmp 1 | DGXT_CMP_LT, !(a < b) 14 | DGXT_CMP_LT
 *   LINDEX_K i            lindex of the list with one index: i from the
 *                         start when i >= 0, else end + 1 + i, so -1 is
 *                         end; past either end the empty string. A value
 *                         that is no list is the error of lindex
 *   STORE, INCR .VOID     the operation, its result not pushed, as POP
 *                         after it would leave the stack
 *   INCR .K               INCR with an increment of the instruction, its
 *                         result not pushed
 *   the operators .K      the operator with the integer i32 for b
 *   the operators .KF     the operator with the float f32 for b, which the
 *                         compiler writes for a literal it would push by
 *                         PUSH_FLOAT, or the negation of one
 *   the operators .L      the operator with a local for b, read as LOAD_L
 *                         reads it, after a
 *   PAUSE flags ms        after ms, or after next ms with DGXT_PAUSE_NEXT,
 *                         ms an integer the call wrote: the context pauses,
 *                         the empty result pushed unless DGXT_PAUSE_VOID
 *   INVOKE_C_K            INVOKE_C of a call whose words after the first n
 *                         are numbers written as they are, or left out for
 *                         numbers of the description: an integer, a float,
 *                         a bool or a flag (0 or 1), an enum (the number of
 *                         its word). The compiler gives them as the cells of
 *                         the constant, which a chip passes to the command
 *                         as they lie, with no push and no conversion; the
 *                         n words before them come from the stack, as for
 *                         INVOKE_C. The loading of the module checks that n
 *                         and the cells make the count of the description,
 *                         and each cell against its word, as INVOKE_C would
 *                         convert it. The stack of the block has room for
 *                         the cells, and for the frame above them
 *   INVOKE_C_V and the    a call of a command in C as INVOKE_C, INVOKE_C8,
 *   other forms .V        INVOKE_C_K or INVOKE_C_K8, which the compiler
 *                         writes in place of the call and the POP after it:
 *                         the result is let go, nothing pushed. A command
 *                         that asks for something has the same frame, which
 *                         lets go of its result when it ends; a light
 *                         context it pauses keeps it in its state
 *                         (DGXT_LIGHT_PAUSED_VOID), and goes on with
 *                         nothing put for the result
 *   LLENGTH               llength of the list: a value that is no list is
 *                         the error of llength
 *   CASE const target     a pattern of switch compared as written, which
 *                         -exact does: STR_EQ of the string and the
 *                         pattern const, then JUMP_TRUE, with the string
 *                         left on top for the next pattern
 *   PARAM and the others  a variable of the class of a method, which only
 *                         the code of a method has, an int32_t of the
 *                         owner of the context, read where it lies;
 *                         written through the function set of the owner
 *                         when it has one, a value that is no integer of
 *                         32 bits an error first, as for a field of a
 *                         structure of the program. With no owner, the
 *                         error that says so. The number is below the
 *                         count of the variables of the class of the
 *                         method, which the loading checks against the
 *                         owner
 *   FIELD                 the value the function get of the owner gives
 *
 * The objects the scripts make (dgxt_class_t, DGXT_CLASS_OBJECTS):
 *
 *   OBJVAR slot number    in a method of such a class, at its start: the
 *                         local slot stands for variable number of the
 *                         object, local 0, as upvar makes a local stand
 *                         for another variable, every operation acting
 *                         there. Local 0 must be a reference to an object
 *                         of the class of the method or of a class below
 *                         it, which every call of a method gives; the
 *                         number is below the count of the variables of
 *                         the class of the method
 *   OBJ_NEW class n       an object of the class, a reference with a name
 *                         of its own, class#N with N the count of the
 *                         objects the interpreter named so: when the class
 *                         has a constructor, it is called with the object
 *                         and the n words, and the object is the result of
 *                         its frame when it ends normally; when it ends
 *                         with an exception, or has no constructor and n
 *                         is not 0, the object is destroyed and the error
 *                         raised at OBJ_NEW. The stack of the block has
 *                         room for one value more, the object under the
 *                         words
 *   OBJ_CREATE class n    the same, the first of the n words the name of
 *                         the object: letters, digits and _, of no command
 *                         and no object; else can't create object "x":
 *                         command already exists with that name, or the
 *                         error that tells what a name is
 *
 * Joined instructions: from DGXT_I_JOINED on an opcode, but PATH, stands
 * for that of the first of two to five instructions which are run as one, as
 * a machine with registers would run them. The bytes after it are those of the
 * instructions as they are without it: their operands lie where they lie
 * in those, the opcodes of the others too, and a jump may lead to any of
 * them. The one way of a joined instruction is short: numbers, lists and
 * vectors with integer indices, locals that hold a value. For anything else, an error
 * too, the executor runs the first instruction alone and goes on to the
 * next, so what is written to variables, the places of errors, traces and
 * pauses are those of the instructions one by one. The compiler joins them
 * when the block is complete (dgxt_join()); the check of a module sees that
 * the instructions a joined one stands for follow it.
 *
 * destroy, a method every object has, which a call by the name of the
 * object reaches when it runs, calls the destructor of the class with the
 * object, the frame of the destructor destroying the object however it
 * ends, and the object goes at once when it has none.
 */

/* the five forms of a variable, and the operations on one */
typedef enum
{
    DGXT_FORM_L,
    DGXT_FORM_G,
    DGXT_FORM_S,
    DGXT_FORM_LE,
    DGXT_FORM_GE,
    DGXT_FORMS
} dgxt_form_t;

typedef enum
{
    DGXT_VAR_LOAD,
    DGXT_VAR_STORE,
    DGXT_VAR_INCR,
    DGXT_VAR_APPEND,
    DGXT_VAR_LAPPEND,
    DGXT_VAR_UNSET,
    DGXT_VAR_EXISTS,
    DGXT_VAR_LOAD_LIST,
    DGXT_VAR_OPS
} dgxt_var_op_t;

#define DGXT_I_VAR_OP(op, form) ((uint8_t)(DGXT_I_VAR + (op) * DGXT_FORMS + (form)))

#define DGXT_UNSET_NOCOMPLAIN 1u

/* the flags of PAUSE */
#define DGXT_PAUSE_NEXT 1u /* after next: from the last deadline of the script */
#define DGXT_PAUSE_VOID 2u /* its result not pushed, as POP after it would leave the stack */

/* the bytes of the string of INVOKE_C_X: what each of its words is */
#define DGXT_CWORD_POS       0u
#define DGXT_CWORD_POS_LIST  1u
#define DGXT_CWORD_PAIR      2u
#define DGXT_CWORD_PAIR_LIST 3u
#define DGXT_CWORD_OPTION    4u /* + the number of the word in the description */

/* the outcomes of a comparison, for the cmp of JUMP_CMP and the others */
#define DGXT_CMP_BELOW     1u
#define DGXT_CMP_EQUAL     2u
#define DGXT_CMP_ABOVE     4u
#define DGXT_CMP_UNORDERED 8u
#define DGXT_CMP_ALL       15u

/* what of ELEM: the form of the variable in the two low bits, and what is done, a dgxt_elem_what_t, above them */
#define DGXT_ELEM_LOCAL  0u
#define DGXT_ELEM_GLOBAL 1u
#define DGXT_ELEM_NAMED  2u
#define DGXT_ELEM_FORM   3u
#define DGXT_ELEM_SHIFT  2
typedef enum
{
    DGXT_ELEM_LOAD,
    DGXT_ELEM_LOAD_ZERO, /* 0 past the edge of a vector */
    DGXT_ELEM_LOAD_ELSE, /* the value on top is the result past the edge of a vector */
    DGXT_ELEM_STORE,
    DGXT_ELEM_INCR,
    DGXT_ELEM_STORE_VOID,
    DGXT_ELEM_INCR_VOID,
    DGXT_ELEM_WHATS
} dgxt_elem_what_t;

/* shape of ELEM: of each of its integers, the second one two bits higher, how the value after it is taken */
#define DGXT_ELEM_PLUS  1u
#define DGXT_ELEM_MINUS 2u
#define DGXT_ELEM_SIGN  3u
#define DGXT_ELEM_TWO   0x10u /* two integers, else one */
#define DGXT_ELEM_SPACE 0x20u /* ", " between them, else "," */
#define DGXT_PATH_LIST  0x80u /* in what of PATH, of a load: the value is read as a list, and becomes one where it lies */
#define DGXT_PATH_MAX   8u    /* steps of a PATH */
#define DGXT_ELEM_ADD   0x40u /* to the first the i8 of the instruction is added, which is not 0; 0x80 to the second the one after it */

/*
 * The code of an expression of vector for, a string constant: the first
 * byte DGXT_FOR_CODE, which no name begins with, the second the number of
 * its indices, 1 or 2, then the instructions, each value after its
 * operands. A number has its low byte first; k is the place of a value or
 * a vector in the list that the call gives with the code. That of vector
 * reduce begins with DGXT_REDUCE_CODE, and has the accumulator beside the
 * indices.
 */
#define DGXT_FOR_CODE    1u
#define DGXT_REDUCE_CODE 2u
typedef enum
{
    DGXT_FOR_SCALAR,    /* k: a number the call gives */
    DGXT_FOR_AXIS,      /* 0 the first index, 1 the second one */
    DGXT_FOR_ACC,       /* the accumulator of vector reduce */
    DGXT_FOR_INT8,      /* i8 */
    DGXT_FOR_INT,       /* i32 */
    DGXT_FOR_FLOAT,     /* f32 */
    DGXT_FOR_ELEM,      /* k, n: takes n integers, the element of vector k by them, 0 past the edge */
    DGXT_FOR_ELEM_ELSE, /* k, n: takes n integers and what to give past the edge */
    DGXT_FOR_UNARY,     /* dgxt_expr_op_t */
    DGXT_FOR_BINARY,    /* dgxt_expr_op_t */
    DGXT_FOR_CALL,      /* dgxt_fn_t, n */
    DGXT_FOR_THEN,      /* what follows counts where the value on top is true; it stays */
    DGXT_FOR_OTHER,     /* where it is false */
    DGXT_FOR_SWITCH,    /* the other way about from THEN, for the last operand of ?: */
    DGXT_FOR_COND,      /* takes three values, and ends THEN and SWITCH */
    DGXT_FOR_AND,       /* takes two values, and ends THEN */
    DGXT_FOR_OR,        /* takes two values, and ends OTHER */
    DGXT_FOR_OPS
} dgxt_for_op_t;

/* the values of the index of an ELEM of this shape */
static inline uint32_t dgxt_elem_values(uint32_t shape)
{
    return 1u + ((shape & DGXT_ELEM_SIGN) != 0) + ((shape & DGXT_ELEM_TWO) ? 1u + ((shape >> 2 & DGXT_ELEM_SIGN) != 0) : 0u);
}

/* the operator of a comparison in bits 4 to 6 of cmp: 0 for == and !=, else one of order */
#define DGXT_CMP_LT       (1u << 4)
#define DGXT_CMP_GT       (2u << 4)
#define DGXT_CMP_LE       (3u << 4)
#define DGXT_CMP_GE       (4u << 4)
#define DGXT_CMP_OP_SHIFT 4

_Static_assert(DGXT_NAME_SLOT == DGXT_NAME_OWN + 1 && DGXT_NAME_NEXT == DGXT_NAME_OWN + 2,
               "the names of procedures by their numbers follow one another");
_Static_assert(DGXT_I_BITOR - DGXT_I_OP == 30, "operators follow dgxt_expr_op_t up to DGXT_OP_BITOR");
_Static_assert(DGXT_I_BITOR_K - DGXT_I_OPK == DGXT_I_BITOR - DGXT_I_POW, "the operators .K follow the binary operators");
_Static_assert(DGXT_I_VAR_END == DGXT_I_VAR_OP(DGXT_VAR_OPS, 0), "the short forms follow the variable instructions");
_Static_assert(DGXT_I_EXISTS_GE == DGXT_I_VAR_OP(DGXT_VAR_EXISTS, DGXT_FORM_GE) &&
                   DGXT_I_LOAD_LIST_GE == DGXT_I_VAR_OP(DGXT_VAR_LOAD_LIST, DGXT_FORM_GE),
               "variable instructions by operation and form");
_Static_assert(DGXT_I_COUNT <= 256, "an opcode is a byte");
_Static_assert(DGXT_I_JOINED_END == 223 && DGXT_I_INCR_JUMP_LK == 224, "modules hold the numbers of the instructions: a new one goes at the end");
_Static_assert(DGXT_I_PARAM_SET == DGXT_I_PARAM + 1 && DGXT_I_PARAM_SET_VOID == DGXT_I_PARAM + 2 && DGXT_I_PARAM_INCR == DGXT_I_PARAM + 3 &&
                   DGXT_I_PARAM_INCR_K == DGXT_I_PARAM + 4 && DGXT_I_FIELD == DGXT_I_PARAM + 5,
               "the instructions of the fields of an owner follow one another, as unit.c takes them");
_Static_assert(sizeof(dgxt_header_t) == 68 && sizeof(dgxt_class_t) == 24 && sizeof(dgxt_decl_t) == 4 && sizeof(dgxt_name_t) == 8 &&
                   sizeof(dgxt_block_t) == 20 && sizeof(dgxt_bdebug_t) == 20 && sizeof(dgxt_line_t) == 4 && sizeof(dgxt_range_t) == 12 &&
                   sizeof(dgxt_cmdmap_t) == 12 && sizeof(dgxt_ucell_t) == 8,
               "records of a module have fixed sizes");
_Static_assert(DGXT_I_INVOKE_C8_V == DGXT_I_INVOKE_C_V + 1 && DGXT_I_INVOKE_C_K_V == DGXT_I_INVOKE_C_V + 2 &&
                   DGXT_I_INVOKE_C_K8_V == DGXT_I_INVOKE_C_V + 3,
               "the calls of a command in C whose result is not used follow one another");

/* the core command an instruction calls, its operand a of INVOKE_CORE and INVOKE_CORE_X; DGXT_CORE_COUNT when it calls none */
static inline uint32_t dgxt_op_core(uint32_t op, uint32_t a)
{
    if (op == DGXT_I_INVOKE_CORE || op == DGXT_I_INVOKE_CORE_X) return a;
    if (op == DGXT_I_LSET_L || op == DGXT_I_LSET_G) return DGXT_CORE_LSET;
    return op == DGXT_I_UPVAR_L ? (uint32_t)DGXT_CORE_UPVAR : (uint32_t)DGXT_CORE_COUNT;
}

/* a call of a command in C whose result is not used: INVOKE_C_V, INVOKE_C8_V, INVOKE_C_K_V or INVOKE_C_K8_V */
static inline bool dgxt_op_void_call(uint32_t op)
{
    return op - DGXT_I_INVOKE_C_V <= DGXT_I_INVOKE_C_K8_V - DGXT_I_INVOKE_C_V;
}

/* the form of the call op whose result is not used, for INVOKE_C, INVOKE_C8, INVOKE_C_K and INVOKE_C_K8; else DGXT_I_COUNT */
static inline uint32_t dgxt_op_void_form(uint32_t op)
{
    switch (op) {
    case DGXT_I_INVOKE_C:
        return DGXT_I_INVOKE_C_V;
    case DGXT_I_INVOKE_C8:
        return DGXT_I_INVOKE_C8_V;
    case DGXT_I_INVOKE_C_K:
        return DGXT_I_INVOKE_C_K_V;
    case DGXT_I_INVOKE_C_K8:
        return DGXT_I_INVOKE_C_K8_V;
    default:
        return DGXT_I_COUNT;
    }
}

/* a call of a command in C with its words laid out by its description: INVOKE_C, INVOKE_C8, INVOKE_C_K, INVOKE_C_K8, or one of them .V */
static inline bool dgxt_op_laid_call(uint32_t op)
{
    return dgxt_op_void_form(op) != DGXT_I_COUNT || dgxt_op_void_call(op);
}

/* one of them whose words after the first n are the cells of a constant: INVOKE_C_K, INVOKE_C_K8, or one of them .V */
static inline bool dgxt_op_cells_call(uint32_t op)
{
    return op == DGXT_I_INVOKE_C_K || op == DGXT_I_INVOKE_C_K8 || op == DGXT_I_INVOKE_C_K_V || op == DGXT_I_INVOKE_C_K8_V;
}

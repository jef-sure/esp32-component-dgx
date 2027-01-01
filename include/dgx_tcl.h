#pragma once
/*
 * dgx_tcl.h: the Tcl interpreter of DGX, for a program and for the sets of commands in C that extend it.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * Scripts are written in a subset of Tcl 8.6 and compiled before they run, by dgx_tclc on the computer, into modules of
 * bytecode, which are read where they lie, in flash on a chip; with the option DGX_TCL_COMPILER the firmware compiles
 * text that comes while it runs as well, by dgx_tcl_compile(), a console and eval. The interpreter has no task, no clock
 * and no locks of its own. A program sets it up, gives it commands in C, structures and objects of its own, loads modules and starts
 * their scripts, and runs them by calling dgx_tcl_step() from its task. A whole program, cut down from
 * examples/tcl_host/thermostat.c:
 *
 *     #include "dgx_tcl.h"
 *     #include "thermostat_tcl.h" // made by dgx_tclc -H thermostat.tcmd
 *
 *     static dgx_tcl_t      tcl;
 *     static dgx_tcl_unit_t unit;
 *     static settings_t     settings = {.name = "hall", .target = 21}; // the struct settings of thermostat.tcmd
 *     static room_t         room;                                      // the objects of its type room
 *
 *     // its command "room heat r on": the words come checked and converted, the reference as the pointer
 *     dgx_tcl_status_t thermo_heat(dgx_tcl_call_t *call, room_t *r, bool on)
 *     {
 *         r->heating = on;
 *         return DGX_TCL_OK;
 *     }
 *
 *     static void output(void *arg, const char *text, size_t len)
 *     {
 *         fwrite(text, 1, len, stdout);
 *     }
 *
 *     static void failed(void *arg, const char *message, const char *file, int line, const char *info)
 *     {
 *         printf("%s:%d: %s\n", file, line, info);
 *     }
 *
 *     void run_scripts(const void *module, size_t size)
 *     {
 *         static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(48 * 1024);
 *         const dgx_tcl_config_t  config = {.memory = &memory, .uptime_us = esp_timer_get_time, .output = output, .error = failed};
 *         dgx_tcl_init(&tcl, &config);
 *         dgx_tcl_add_commands(&tcl, &thermo_commands, NULL);
 *         dgx_tcl_link_struct(&tcl, "settings", &settings, &settings_desc, NULL, NULL);
 *         dgx_tcl_ref_add(&tcl, "&room", &thermo_room_type, &room);
 *         if (dgx_tcl_load(&tcl, module, size, &unit) != DGX_TCL_OK || dgx_tcl_start(&tcl, &unit, 0) != DGX_TCL_OK) return;
 *         for (;;) {
 *             int32_t wait = dgx_tcl_step(&tcl, esp_timer_get_time() / 1000, 1000);
 *             // the other work of the task, then a sleep of at most wait ms when it is not -1
 *         }
 *     }
 *
 * The parts of this header follow that order: memory, the configuration, the interpreter, modules and the compiler on
 * the chip, running the scripts, events, commands in C (their descriptions, results, errors and requests), values,
 * variables, references to objects, and variables in the memory of the program. A member or a record marked as the interpreter's own is there for its
 * size alone: a program neither reads nor writes it, and it may change with any version.
 *
 * Tasks. All the calls for one interpreter come from one task, the one that calls dgx_tcl_step(); only
 * dgx_tcl_post_from_isr() may come from an interrupt or from another task, and dgx_tcl_method_post() from another
 * task. The functions a program gives the interpreter, for the output of puts, for errors, for watches of variables,
 * for changes of fields and for letting go of objects, run inside it, in that task: from them dgx_tcl_step(),
 * dgx_tcl_deinit(), dgx_tcl_load(), dgx_tcl_start(), dgx_tcl_ref_add(), dgx_tcl_ref_remove() and
 * dgx_tcl_method_start() are refused, and the error function is told why. The function of a command in C may not call
 * dgx_tcl_step() or dgx_tcl_deinit() either.
 *
 * These calls in more detail, the files of descriptions and the tools: docs/tcl-c-api-en.md; the language:
 * docs/tcl-reference-en.md.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/*
 * Memory. The interpreter allocates and frees memory all the time: strings, lists, dictionaries, stacks, tables of
 * names. It gets the memory through two functions the program supplies in a dgx_tcl_memory_t, together with an upper
 * bound in bytes; nothing is reserved in advance. DGX provides two ready-made allocators:
 *
 * - the common heap, the default: malloc() on a computer, heap_caps_malloc() on a chip, where the program may put the
 *   memory of scripts in PSRAM. The interpreter holds only what its scripts need at the moment, and the limit keeps
 *   a script from exhausting the heap the rest of the firmware depends on;
 * - a block of fixed size with its own allocator, which keeps the memory of scripts apart from the rest of the
 *   firmware. The whole block is taken up front.
 *
 *     // the common heap, at most 48 KB
 *     dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(48 * 1024);
 *
 *     // the common heap in PSRAM, at most 256 KB
 *     static const uint32_t psram = MALLOC_CAP_SPIRAM;
 *     dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(256 * 1024);
 *     memory.arg = (void *)&psram;
 *
 *     // a block of 32 KB
 *     static uint8_t scripts[32 * 1024];
 *     dgx_tcl_block_t *block = dgx_tcl_block_init(scripts, sizeof scripts);
 *     dgx_tcl_memory_t memory = DGX_TCL_MEMORY_BLOCK(block, 0);
 *
 * Small pieces, up to 64 bytes, are most of what the interpreter takes. It cuts them from pages of 192 and 256 bytes
 * on a chip, taken through the same functions; with the option DGX_TCL_PAGES of Kconfig turned off, or DGXT_PAGES
 * defined to 0 in a build on the computer, it takes each piece on its own. Measured on ESP32 (CYD), ESP32-S3 and
 * ESP32-P4: a piece is taken and freed in about 0.5 microseconds instead of 6 on the common heap, and scripts that
 * take and free much run 1.4 to 1.5 times faster; the price is that a small script that peaks at 1.4 KB and holds
 * 0.65 KB at rest without pages holds about 1.1 KB more with them, and the common heap is cut up slightly more. A
 * program short of that kilobyte, as one on an ESP32 without PSRAM may be, turns the option off.
 *
 * When memory runs out or the limit is reached, the script gets the Tcl error "out of memory", which catch can
 * intercept; the interpreter stays usable. The counters `used` and `peak` show how much the scripts take: the peak is
 * the bound to give.
 */

/**
 * @brief Allocate memory for the interpreter.
 *
 * @param arg  dgx_tcl_memory_t::arg.
 * @param size Bytes wanted, never 0.
 * @return The memory, aligned at least to the size of a pointer, as malloc() aligns it; NULL when there is none.
 */
typedef void *(*dgx_tcl_alloc_func_t)(void *arg, size_t size);

/**
 * @brief Free memory allocated with dgx_tcl_alloc_func_t.
 *
 * @param arg  dgx_tcl_memory_t::arg.
 * @param ptr  The memory, never NULL.
 * @param size The size it was allocated with, so an allocator needs no header on its pieces.
 */
typedef void (*dgx_tcl_free_func_t)(void *arg, void *ptr, size_t size);

/**
 * @brief Where the interpreter gets its memory, and how much it holds.
 *
 * The program fills in the first four members, and the record must live as long as the interpreter. The counters
 * count what the interpreter holds of what @c alloc gave: a piece by its size, and with pages a page of small pieces
 * whole while it holds one. They leave out what an allocator adds to each piece for itself and, with pages, the
 * interpreter's own table of them and the empty ones it keeps for the next; `limit` is compared with the same number.
 */
typedef struct dgx_tcl_memory_t
{
    dgx_tcl_alloc_func_t alloc;
    dgx_tcl_free_func_t  free;
    void                *arg;   /**< Passed to @c alloc and @c free. */
    size_t               limit; /**< The most bytes the interpreter may hold at once; 0 for no limit. */
    size_t               used;  /**< Bytes held now; kept by the interpreter. */
    size_t               peak;  /**< The most bytes held at once so far; kept by the interpreter. */
    void                *pages; /**< With pages, the pages of small pieces, NULL at first; the interpreter's own. */
} dgx_tcl_memory_t;

/**
 * @brief The functions of the common heap: malloc() and free() on a computer, heap_caps_malloc() and heap_caps_free()
 * on a chip.
 *
 * @c arg is NULL or points to a uint32_t with the MALLOC_CAP_ flags for heap_caps_malloc(); NULL means
 * MALLOC_CAP_8BIT. On a computer it is ignored. The heap keeps a header of its own on each piece, which the counters
 * do not include.
 */
void *dgx_tcl_heap_alloc(void *arg, size_t size);
/** @brief Free a piece of dgx_tcl_heap_alloc(). */
void dgx_tcl_heap_free(void *arg, void *ptr, size_t size);

/** @brief The common heap with a limit in bytes, 0 for none: an initializer of a dgx_tcl_memory_t. */
#define DGX_TCL_MEMORY_HEAP(limit_bytes) \
    {.alloc = dgx_tcl_heap_alloc, .free = dgx_tcl_heap_free, .arg = NULL, .limit = (limit_bytes), .used = 0, .peak = 0, .pages = NULL}

/**
 * @brief A block of fixed size with its own allocator.
 *
 * Free pieces are kept in lists by size, and a freed piece is merged with its free neighbours. Pieces carry no
 * header: each takes its size rounded up to 8 bytes, and at least 16. The start of the block holds the allocator's
 * state and a map with one bit for every 8 bytes. The allocator is the same on a computer and on a chip.
 */
typedef struct dgx_tcl_block_t dgx_tcl_block_t;

/**
 * @brief Set up an allocator in a block of memory.
 *
 * @param memory The block, at any alignment. It must stay valid as long as anything allocates from it.
 * @param size   Its size in bytes.
 * @return The allocator, which lives at the start of the block; NULL when the block is too small for a piece of 16
 *         bytes.
 */
dgx_tcl_block_t *dgx_tcl_block_init(void *memory, size_t size);

/** @brief Allocate from a block, the dgx_tcl_alloc_func_t of a dgx_tcl_block_t, @c arg being the block. */
void *dgx_tcl_block_alloc(void *block, size_t size);
/** @brief Free a piece of a block, the dgx_tcl_free_func_t of a dgx_tcl_block_t, @c arg being the block. */
void dgx_tcl_block_free(void *block, void *ptr, size_t size);

/** @brief A block set up with dgx_tcl_block_init(), with a limit in bytes, 0 for none: an initializer of a dgx_tcl_memory_t. */
#define DGX_TCL_MEMORY_BLOCK(block, limit_bytes) \
    {.alloc = dgx_tcl_block_alloc, .free = dgx_tcl_block_free, .arg = (block), .limit = (limit_bytes), .used = 0, .peak = 0, .pages = NULL}

/*
 * The configuration: what a program gives the interpreter when it sets it up, the memory and the functions through
 * which the interpreter tells the program what the scripts print and how they fail.
 */

/** @brief How a script, a body or a command ended: the codes of Tcl. */
typedef enum
{
    DGX_TCL_OK,
    DGX_TCL_ERROR,
    DGX_TCL_RETURN,
    DGX_TCL_BREAK,
    DGX_TCL_CONTINUE,
} dgx_tcl_status_t;

/**
 * @brief Where the text of puts goes, from the stdout and the stderr of the scripts alike.
 *
 * It runs inside the interpreter, which it must not run, load a module into, start or end: dgx_tcl_step() returns -1
 * then, dgx_tcl_load() and dgx_tcl_start() DGX_TCL_ERROR, dgx_tcl_deinit() does nothing, and the error function is
 * told why; nor may it add or remove the name of a reference. The error function is under the same rule.
 *
 * @param arg  dgx_tcl_config_t::arg.
 * @param text The text, its newline included; not NUL-terminated. A long text may come in two calls, the newline
 *             in the second.
 * @param len  Its length in bytes.
 */
typedef void (*dgx_tcl_output_func_t)(void *arg, const char *text, size_t len);

/**
 * @brief Where an error goes that no script intercepted: the script it happened in has ended.
 *
 * It is told, too, why the interpreter refused a call of the program: a module dgx_tcl_load() refuses, a set of
 * commands, a link or a name taken, a call made where it is not allowed; then the message is the reason, the file ""
 * and the line 0. It runs inside the interpreter, under the rule of dgx_tcl_output_func_t. The texts it gets are valid
 * only while it runs.
 *
 * @param arg     dgx_tcl_config_t::arg.
 * @param message The message of the error.
 * @param file    The file of the script where it happened, "" when not known.
 * @param line    The line in that file; 0 when not known, as for an error in a module without its tables of lines
 *                (DGX_TCL_RELEASE).
 * @param info    The message and the chain of calls that led to it, in the form of Tcl's errorInfo. A module compiled
 *                with the text of its scripts (dgx_tclc -g) quotes each command, as Tcl does:
 *
 *                    divide by zero
 *                        while executing
 *                    "expr {$sum / [llength $values]}"
 *                        (procedure "mean" line 4)
 *                        invoked from within
 *                    "mean $readings"
 *                        (file "main.tcl" line 9)
 *
 *                Without the text it names the procedures and the lines alone:
 *
 *                    divide by zero
 *                        (procedure "mean" line 4)
 *                        (file "main.tcl" line 9)
 *
 *                A module without its tables of lines names the places of the instructions in the module instead,
 *                which dgx_tclc -w turns back into lines by the tables the build wrote beside it; one the compiler
 *                on the chip made so names no place:
 *
 *                    divide by zero
 *                        (procedure "mean" at 0x15f)
 *                        (file "main.tcl" at 0x136)
 *
 *                When memory runs out while the chain grows, it ends with the line "(out of memory)", or is that
 *                message alone.
 */
typedef void (*dgx_tcl_error_func_t)(void *arg, const char *message, const char *file, int line, const char *info);

/**
 * @brief Puts an event in a queue, from an interrupt or from any task.
 *
 * @param arg   dgx_tcl_queue_t::arg.
 * @param event The number of the event, from dgx_tcl_events().
 * @param value Its value.
 * @return false when the queue is full and the event is lost.
 */
typedef bool (*dgx_tcl_put_func_t)(void *arg, uint32_t event, int32_t value);

/**
 * @brief Where events wait for the task of the interpreter: what dgx_tcl_post_from_isr() puts them in.
 *
 * On a chip dgx_tcl_queue_init() (dgx_tcl_freertos.h) makes a FreeRTOS queue of them, which dgx_tcl_step_wait()
 * empties. A program may give a function of its own and pass the events it collects to dgx_tcl_post(). The record
 * must live as long as the interpreter.
 */
typedef struct dgx_tcl_queue_t
{
    dgx_tcl_put_func_t put;
    void              *arg; /**< Passed to @c put. */
} dgx_tcl_queue_t;

/**
 * @brief Where the messages of dgx_tcl_method_post() wait for the task of the interpreter: bytes in a ring, each
 * message of its own length, the texts of its words copied in.
 *
 * On a chip dgx_tcl_ring_init() (dgx_tcl_freertos.h) makes one on a ring buffer of ESP-IDF; on a computer that of
 * host/tcl/dgx_tcl_host_ring.h, with a lock of pthreads. A program may give functions of its own. The record must live
 * as long as the interpreter.
 */
typedef struct dgx_tcl_ring_t
{
    /** From any task: room for a message of @p len bytes, aligned to 4, or NULL when the ring has none. */
    void *(*reserve)(void *arg, size_t len);
    /**
     * From the same task: the message written in the room given is sent. Returns true when the task of the interpreter
     * is to be woken: the message is the first since @c take last found the ring empty.
     */
    bool (*send)(void *arg, void *message);
    /** From the task of the interpreter: the oldest message sent, and its length, or NULL when there is none. */
    const void *(*take)(void *arg, size_t *len);
    /** From the task of the interpreter: the message taken is read, and its room goes back to the ring. */
    void (*done)(void *arg, const void *message);
    void *arg; /**< Passed to them. */
} dgx_tcl_ring_t;

/** @brief The time since the start in microseconds, as esp_timer_get_time() gives it. */
typedef int64_t (*dgx_tcl_uptime_func_t)(void);

/**
 * @brief What dgx_tcl_init() takes; it keeps a copy.
 *
 * @c stack_cells is the stack of every script that after and the handlers of events start, and of a module started
 * without a size of its own. @c uptime_us is the clock the command uptime reads, and by which dgx_tcl_step() tells the
 * time that passes while it runs; without one, uptime gives the time of the last dgx_tcl_step(), and time stands still
 * in a step. It seeds rand() too, but a chip starts its program at nearly the same moment each time, so the seeds
 * differ little: numbers that must differ need srand() with a value from a source of the hardware.
 *
 * @c light_cells is the working stack light contexts and procedures called from C run on (Light contexts below), one
 * for each of the @c light_depth levels of them run one inside another, each made when one first runs at its level: 64
 * cells, 512 bytes on a chip, hold the procedure of an actor of a few dozen commands with some procedures of a few
 * lines it calls.
 */
typedef struct
{
    dgx_tcl_memory_t     *memory;      /**< Where the memory comes from; it must live as long as the interpreter. */
    dgx_tcl_queue_t      *queue;       /**< Where events from interrupts and other tasks wait; NULL when there are none. */
    uint32_t              stack_cells; /**< The stack of a script, in cells of 8 bytes on a chip, at most DGX_TCL_STACK_MAX; 0 for 256. */
    dgx_tcl_uptime_func_t uptime_us;   /**< The time since the start in microseconds; NULL for none. */
    dgx_tcl_output_func_t output;      /**< The text of puts; NULL drops it. */
    dgx_tcl_error_func_t  error;       /**< Errors no script intercepted, and the calls refused; NULL drops them. */
    void                 *arg;         /**< Passed to output and error. */
    uint16_t              light_cells; /**< The working stack of light contexts, in cells; 0 for 64. */
    uint8_t               light_depth; /**< The most light contexts and calls from C run one inside another; 0 for 4. */
    dgx_tcl_ring_t       *ring;        /**< Where the messages of dgx_tcl_method_post() wait; NULL when there are none. */
} dgx_tcl_config_t;

/** @brief The most cells a stack of a script may have. */
#define DGX_TCL_STACK_MAX 65535u

/*
 * The records of the interpreter. A program gives the storage of a dgx_tcl_t and of a dgx_tcl_unit_t, static or its
 * own, and a command in C reads the first members of its dgx_tcl_call_t; the rest is the interpreter's own.
 */

struct dgxt_str;
struct dgxt_bytes;
struct dgxt_list;
struct dgxt_dict;
struct dgxt_struct;
struct dgxt_ustr;
struct dgxt_ulist;
struct dgxt_late;
struct dgxt_object;

/**
 * @brief A value of Tcl: 8 bytes on a chip, 16 on a computer.
 *
 * Its members are the interpreter's own; a program reads a value through the calls of the part Values, and copies it as
 * it is. A value passed to a function of the program is valid while that function runs, unless dgx_tcl_value_keep()
 * holds it.
 */
typedef struct dgxt_value
{
    uint8_t  kind;
    uint8_t  aux8;
    uint16_t aux16;
    union
    {
        int32_t                  i;
        float                    f;
        struct dgxt_str         *str;
        struct dgxt_bytes       *bytes;
        struct dgxt_list        *list;
        struct dgxt_dict        *dict;
        struct dgxt_struct      *strct;
        const struct dgxt_ustr  *ustr;
        const struct dgxt_ulist *ulist;
        const char              *ctext;
        struct dgxt_module      *mod;
        struct dgxt_value       *link;
        struct dgxt_late        *late;
        struct dgxt_object      *ref;
        void                    *obj;
        uintptr_t                word;
    };
} dgx_tcl_value_t;

struct dgxt_entry;
struct dgxt_module;
struct dgxt_ctx;
struct dgxt_timer;
struct dgxt_handler;
struct dgxt_set;
struct dgxt_keep;
struct dgxt_compiler;
struct dgx_tcl_t;
struct dgx_tcl_console_t;

/** @brief The entry of a command whose script ends while it waits: it lets go of what it holds, and its result is not used. */
#define DGX_TCL_ENTRY_CANCEL UINT32_MAX

/**
 * @brief A call of a command in C, which its function gets on each entry.
 *
 * The members up to @c result are for the function, which reads them and writes only @c state; the record is the
 * interpreter's and valid during the entry, so a function keeps no pointer to it. The rest are the interpreter's own.
 */
typedef struct dgx_tcl_call_t
{
    struct dgx_tcl_t *tcl;     /**< The interpreter. */
    void             *ctx;     /**< The pointer given to dgx_tcl_add_commands(). */
    void             *owner;   /**< The owner given to dgx_tcl_light_resume() when a light context runs the command, else NULL. */
    uint32_t          entry;   /**< 0 the first time, one more after each request up to 65535, where it stays; DGX_TCL_ENTRY_CANCEL. */
    uintptr_t         state;   /**< A word the command keeps between its entries, a number or a pointer; 0 at first. */
    int32_t           value;   /**< After dgx_tcl_wait_event(): the value of the event. */
    bool              expired; /**< After a wait with a time limit: the time ran out first. */
    dgx_tcl_status_t  code;    /**< After dgx_tcl_run() or dgx_tcl_eval(): how the body or the expression ended. */
    dgx_tcl_value_t   result;  /**< And its result or the message of its error, valid during this entry. */

    /* the interpreter's own */
    struct dgxt_ctx *x;
    dgx_tcl_value_t  out;     /* the result set, or none */
    dgx_tcl_value_t  held;    /* values made for this entry, let go when it ends: a list, or none */
    dgx_tcl_value_t  failure; /* the message of the last read that failed since out was set, which held holds; or none */
    dgx_tcl_value_t  asked;  /* the body or the expression asked for */
    uint32_t         id;     /* the number of the call, the same on all its entries, which tells it apart */
    uint32_t         caller; /* the frame whose variables it was called in; on a first entry found when asked for */
    uint32_t         event;
    int32_t          ms;
    uint8_t          ask;
} dgx_tcl_call_t;

/** @brief An interpreter. Its members are the interpreter's own; a program only gives the storage. */
typedef struct dgx_tcl_t
{
    dgx_tcl_config_t       config;
    struct dgxt_entry    **vars; /* global variables by name: buckets of a hash table */
    struct dgxt_entry    **cmds; /* procedures and structs by name; the commands in C are in the tables of their sets */
    uint32_t               nvars, vars_size, ncmds, cmds_size;
    struct dgxt_module    *modules;  /* loaded, the last first */
    struct dgxt_ctx       *contexts; /* scripts that run, in the order they started */
    struct dgxt_timer     *timers;   /* scripts of after waiting for their time, the earliest first */
    struct dgxt_ctx       *after;    /* the context the last script of after started, which the next waits for */
    struct dgxt_handler   *handlers; /* handlers of events */
    struct dgxt_set       *sets;     /* the sets of commands in C added */
    struct dgxt_keep      *keeps;    /* the variables held by the program, and their watches, in the order held */
    struct dgx_tcl_call_t *call;     /* the call of a command in C that runs now, NULL when none does */
    dgx_tcl_call_t         first;    /* the call of every first entry of a command in C: no two are ever live at once */
    dgx_tcl_value_t        held;     /* values read outside a command, let go at the next dgx_tcl_step() */
    uint32_t               now;      /* the time of the last dgx_tcl_step(), ms, moved on by uptime_us while it runs scripts */
    uint32_t               after_id; /* the id of the next script of after */
    uint32_t               events;   /* the event numbers handed out */
    uint32_t               rand_seed;
    uint32_t               calls;     /* the calls of commands in C made, which number them */
    uint32_t               notifying; /* the functions of watches and of changes running, one inside another */
    uint32_t               telling;   /* the output and the error functions of the configuration running, one inside another */
    /* after the members the executor reads at every call, whose offsets stay small */
    struct dgxt_object **objects; /* the records of references without a name whose objects live, in the order of their addresses */
    struct dgxt_object **names;   /* those of references with a name, and of instances, in the order of their names */
    struct dgxt_object **pending; /* those of the paths of the calls that make instances, not made yet */
    uint32_t             nobjects, objects_cap, nnames, names_cap, npending, pending_cap;
    uint32_t             made; /* the references made, which number them in the order they were made */
    uint32_t             onew; /* the objects new named, which number their names */
    /* the compiler on the chip, for text that comes while the scripts run; NULL in a build without it */
    const struct dgxt_compiler *compiler;
    uint32_t                    turn;     /* the uses of modules compiled while the scripts run, which tell the least used */
    struct dgx_tcl_console_t   *consoles; /* the consoles set up, which dgx_tcl_deinit() lets go of */
    /* the string compiled last and its module, held, found again at once, as the body of a loop from a substitution is */
    dgx_tcl_value_t     made_text;
    struct dgxt_module *made_mod;
    uint8_t             made_kind;
    bool                nolines; /* the compiler on the chip makes modules without tables of lines: DGX_TCL_RELEASE */
    /* light contexts: the working contexts they run on, one for each level, made when first needed */
    struct dgxt_ctx             *works;
    const struct dgxt_light_ops *light_ops; /* what the executor does for them and for jumps, once a call of them is made */
    uint8_t                      lights;    /* the light contexts that run now, one inside another */
    uint8_t                      nested;    /* of those, the ones resumed from the function of a command */
    uint16_t                     numbered;  /* the numbers given to modules, dgx_tcl_proc_t */
    const struct dgx_tcl_owner_t *owner;    /* that of the set added with one, the only one an interpreter has */
    uint16_t                     by_cap;    /* the room of by_number */
    struct dgxt_module         **by_number; /* the module of each number, by it */
    /* traces of variables: what the executor does for them, set by the first trace added; the variables traced */
    const struct dgxt_trace_ops *trace_ops;
    struct dgxt_tvar            *traces;
    struct dgxt_fire            *trace_fire;  /* writes whose traces run when the command that wrote has ended, the last first */
    struct dgxt_trace_run       *trace_later; /* the traces of writes the program made outside a script, which a context of their own runs */
    /* the clock of the dgx_tcl_step() that runs: a time of uptime_us and the time in ms it stands for, which time in the step is counted from */
    int64_t  step_us;
    uint32_t step_ms;
    uint16_t now_us;      /* the microseconds of now, below 1000 */
    uint16_t over_us;     /* how much longer the wait the last step returned is than the exact one */
    bool     stepping;
    bool     other_clock; /* now_ms is not uptime_us in milliseconds, so its part of a millisecond is not known */
    bool     clock_paused; /* the context that ran last paused at once after it read the clock, which the step need not read again */
    struct dgxt_waker *waker; /* what wakes the task that waits in dgx_tcl_step_wait(), NULL before its first wait for a time */
    /* the number of this life of the interpreter, which dgx_tcl_init() gives and the units loaded keep; never 0 */
    uint32_t life;
    /* the steps of vector for and vector reduce kept from call to call; NULL until the first one */
    struct dgxt_kept_all_t *kept;
} dgx_tcl_t;

/**
 * @brief A module loaded into an interpreter. Its members are the interpreter's own; a program only gives the storage.
 * A unit is of the interpreter that loaded it, until dgx_tcl_deinit(): after that, and in another interpreter, the calls
 * that take a unit refuse it, as one never loaded, even when the same storage is set up again with dgx_tcl_init().
 */
typedef struct
{
    struct dgxt_module *module;
    uint32_t            life; /* that of the interpreter when it loaded the module */
} dgx_tcl_unit_t;

/* ---- The interpreter ------------------------------------------------------------------------------------------- */

/**
 * @brief Set up an interpreter. It keeps a copy of the configuration, and adds the sets of commands in C that the
 * build adds: in a build that compiles scripts, dgx_tcl_need() of ESP-IDF, the sets of dgx_tcl_commands() whose
 * commands the scripts call, each by its function of INIT or with no ctx. Otherwise it takes no memory yet.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR when such a set is not added: the error function of the configuration is told
 *         why, and the interpreter is ended.
 */
dgx_tcl_status_t dgx_tcl_init(dgx_tcl_t *tcl, const dgx_tcl_config_t *config);

/**
 * @brief End an interpreter: its scripts stop, and all the memory it holds goes back.
 *
 * A command in C that waits is called one last time with the entry DGX_TCL_ENTRY_CANCEL. The objects the interpreter
 * holds by reference are let go by their types, the last made first, with names and without, wherever their values
 * lie; those the program lent stay the program's. The modules stay where they lie, and the program may free them after
 * this. The units of the modules end with the interpreter: dgx_tcl_start() refuses one, telling the error function
 * why, and dgx_tcl_proc_find() and the other calls that take one find nothing in it. The interpreter may be set up
 * again with dgx_tcl_init(), and its modules loaded again.
 */
void dgx_tcl_deinit(dgx_tcl_t *tcl);

/* ---- Modules --------------------------------------------------------------------------------------------------- */

/**
 * @brief Load a module of bytecode, made by dgx_tclc.
 *
 * The whole module is checked first: the bounds of its parts, every instruction and its operands, the targets of
 * jumps, the depth of the stack, in time that grows with the size of the module and with the procedures of the modules
 * loaded before it, never with their product. A damaged module is refused, with the reason given to the error function of the
 * configuration; so is a module that calls a command in C no set added has, or one described otherwise than the
 * description it was compiled with, and one that calls a command of the core the firmware leaves out: a build that
 * compiles scripts, dgx_tcl_need() of ESP-IDF, keeps only those its scripts call. A module that calls the procedures
 * of a library, compiled knowing its module (dgx_tclc -m), is loaded after it, and is refused, with the name of the
 * procedure, when no module loaded before it defines one of them with the parameters it was compiled against.
 *
 * The module is read where it lies: its bytes must stay in place, at an address divisible by 4, as long as the
 * interpreter lives, since a module is never unloaded.
 *
 * @param unit Where the module is kept, which dgx_tcl_start() takes; the program gives the storage.
 * @return DGX_TCL_OK, or DGX_TCL_ERROR for a module refused or no memory.
 */
dgx_tcl_status_t dgx_tcl_load(dgx_tcl_t *tcl, const void *bytes, size_t size, dgx_tcl_unit_t *unit);

/**
 * @brief Start the scripts of a module, those of its files one after another, as a new script that runs.
 *
 * It runs at the next dgx_tcl_step().
 *
 * @param stack_cells The cells of its stack, at most DGX_TCL_STACK_MAX; 0 for dgx_tcl_config_t::stack_cells. A stack
 *                    that runs out is the error "too many nested evaluations (infinite loop?)".
 * @return DGX_TCL_OK, or DGX_TCL_ERROR when there is no memory for it or the stack is too large, and for a unit never
 *         loaded, or loaded by an interpreter that has ended since, or by another, which the error function is told of.
 */
dgx_tcl_status_t dgx_tcl_start(dgx_tcl_t *tcl, dgx_tcl_unit_t *unit, uint32_t stack_cells);

/**
 * @brief Compile a script on the chip into a module of the interpreter, and load it, as dgx_tcl_load() loads one: a
 * file read while the program runs, a text that came over a port or a network. In a firmware with the compiler, the
 * option DGX_TCL_COMPILER of Kconfig; on a computer it is always there.
 *
 * The script is compiled as dgx_tclc compiles a file, with three differences. A command it calls that no command is
 * yet, a procedure another module or a later script defines, is found when the call runs, as Tcl finds it, where
 * dgx_tclc stops at it. The commands in C it may call are those of the sets added, by their descriptions. And a script
 * or an expression of a command that comes from a substitution, expr $e or if $cond, is compiled when it runs, as Tcl
 * does it, where dgx_tclc gives the error that it must be in braces.
 *
 * The text is compiled as it is given, as eval takes a text: a CR before an LF stays in it. dgx_tclc reads a file as
 * tclsh does, with CR LF at the ends of its lines made LF; a program that compiles such a file takes out the CRs itself.
 *
 * The module lies in the memory of the interpreter, counted against its limit, with the text of the script, which the
 * chain of calls of an error quotes; it stays until dgx_tcl_deinit(), and the text given may be freed at once. In a
 * firmware built with DGX_TCL_RELEASE it has no tables of lines: an error that runs in it names no line. The
 * compiling takes memory of the interpreter for a while, on an ESP32 3.5 KB for a short command to 8 KB for a procedure
 * of a few lines and more for a longer text, and stack of the task: on an ESP32-S3 3.3 KB of the whole task for one
 * command with -Os, 3.5 KB with -O2, and for each level of nesting of the text about 400 to 620 bytes for if, up to
 * 1.8 KB for the script word of a command in C, up to the depth DGX_TCL_COMPILER_DEPTH, past which the text is the
 * error "nesting too deep" (docs/tcl-c-api-en.md, "Stack").
 *
 * @param text The script, not NUL-terminated.
 * @param len  Its length in bytes.
 * @param name The name of its file, which errors give with the line; NULL for "".
 * @param unit Where the module is kept, which dgx_tcl_start() takes.
 * @return DGX_TCL_OK, or DGX_TCL_ERROR for an error in the script, a module refused or no memory, with the message,
 *         the file and the line given to the error function of the configuration.
 */
dgx_tcl_status_t dgx_tcl_compile(dgx_tcl_t *tcl, const char *text, size_t len, const char *name, dgx_tcl_unit_t *unit);

/*
 * A console: commands that come as lines of text, from a serial port or a terminal, each compiled by the compiler on
 * the chip and run as a script of its own in the interpreter, one after another, the scripts of the program running
 * meanwhile. A command may take several lines, as tclsh reads them: one whose text leaves a brace, a bracket or a quote
 * open, or ends in a backslash, waits for the next; its error, of a word inside it too, is told once the text is whole.
 * When a command ends, its result, unless it is empty, goes to the output function of the configuration with a
 * newline, as tclsh prints it, and its error to the error function, with the file "console". A procedure a command
 * defines, a variable it sets, stay; the memory of a command goes back when it ends, or when the procedures it defined
 * are defined anew.
 *
 * On a chip dgx_tcl_console_step() of dgx_tcl_freertos.h reads the lines from the standard input and is the whole loop
 * of the task; a program with input of its own gives the lines to dgx_tcl_console_line() and calls
 * dgx_tcl_console_poll() after each dgx_tcl_step().
 */

/** @brief The buffer of the line dgx_tcl_console_step() reads: a line takes one byte less, a longer one is refused. */
#define DGX_TCL_CONSOLE_LINE 256

/**
 * @brief What dgx_tcl_console_step() keeps of the text typed while a command runs, which it takes when the command
 * ends; what comes past it is lost, with a message.
 */
#define DGX_TCL_CONSOLE_AHEAD 1024

/** @brief A console. The program gives the storage; the members are the interpreter's own. */
typedef struct dgx_tcl_console_t
{
    dgx_tcl_t                *tcl;
    struct dgx_tcl_console_t *next; /* the next console of the interpreter */
    uint32_t                  stack_cells;
    char                     *text; /* the command so far, in the memory of the interpreter */
    size_t                    len, cap;
    struct dgxt_ctx          *running;                      /* the script of the command that runs, NULL when none does */
    char                      line[DGX_TCL_CONSOLE_LINE];   /* dgx_tcl_console_step(): the line being typed */
    char                      ahead[DGX_TCL_CONSOLE_AHEAD]; /* dgx_tcl_console_step(): text typed while a command runs */
    uint16_t                  at, nahead;
    uint8_t                   input; /* dgx_tcl_console_step(): what it has done of the reading */
} dgx_tcl_console_t;

/** @brief What a console waits for. */
typedef enum
{
    DGX_TCL_CONSOLE_READY, /**< a new command */
    DGX_TCL_CONSOLE_MORE,  /**< the next line of a command, whose text leaves a brace, a bracket or a quote open or ends in a backslash */
    DGX_TCL_CONSOLE_BUSY,  /**< the end of the command that runs */
} dgx_tcl_console_state_t;

/**
 * @brief Set up a console of an interpreter, which must have the compiler on the chip, DGX_TCL_COMPILER.
 *
 * @param stack_cells The stack of the script of each command, as dgx_tcl_start() takes it; 0 for that of the configuration.
 */
void dgx_tcl_console_init(dgx_tcl_console_t *console, dgx_tcl_t *tcl, uint32_t stack_cells);

/**
 * @brief A line that came, without its newline. When the command is whole, it is compiled and starts, to run at the
 * next dgx_tcl_step(); an error of compiling goes to the error function at once.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR while a command still runs or from the function of a command, the line not
 *         taken, or without memory for it, which the error function is told of.
 */
dgx_tcl_status_t dgx_tcl_console_line(dgx_tcl_console_t *console, const char *line, size_t len);

/** @brief After dgx_tcl_step(): tells of the command that has ended, and what the console now waits for. */
dgx_tcl_console_state_t dgx_tcl_console_poll(dgx_tcl_console_t *console);

/** @brief Drop the command that runs, as Ctrl-C does, or the lines of one not yet whole; not from the function of a command. */
void dgx_tcl_console_cancel(dgx_tcl_console_t *console);

/**
 * @brief End a console: its command is dropped, and its memory goes back; not from the function of a command.
 * dgx_tcl_deinit() ends the consoles of the interpreter that are left, after which this does nothing.
 */
void dgx_tcl_console_deinit(dgx_tcl_console_t *console);

/* ---- Running the scripts ------------------------------------------------------------------------------------- */

/*
 * A script that runs is a context: the top-level script of a module, the script of after when its time comes, the
 * handler of an event. dgx_tcl_step() runs those that are ready, until each of them pauses or ends, or the steps run
 * out. The interpreter has no clock of its own: the program gives it the time, so that tests may run with made-up time.
 */

/**
 * @brief Run the scripts that are ready, until each of them pauses or ends, or @p steps steps have run.
 *
 * A step is a jump back in a loop, a call of a command or a procedure, or an exception raised; between two steps
 * the code of a script only goes forward. The steps are shared among the scripts that are ready, and the turns go
 * round, a call with fewer steps than scripts beginning where the last one stopped: a script with an endless loop
 * takes neither the task nor the turn of the others. A script whose pause has ended, the script of after whose time
 * has come, and a handler whose event has come are ready; the scripts of after due at once start one at a time, the
 * next when the one before has paused or ended. Values the program read outside a command are let go first.
 *
 * Time passes while the step runs. With dgx_tcl_config_t::uptime_us a pause counts from the moment it is made: the
 * step reads that clock at its start, at each pause and at its end, and adds the time passed to @p now_ms.
 * A pause is never shorter than asked: the time it ends at is kept to the microsecond, and the wait returned is rounded
 * up. With a @p now_ms that is not uptime_us divided by 1000 a pause is up to two milliseconds longer.
 * The wait it returns counts from its end, so a program that sleeps it after the step wakes when the script is due.
 * Without uptime_us the time of the step stands at @p now_ms, and a script wakes late by the time the step took.
 *
 * Refused, returning -1 with the error function told why, from the function of a command in C and from the functions
 * that run inside the interpreter (see Tasks above).
 *
 * @param now_ms The time of the program in milliseconds. It may pass through 0: times are compared by their
 *               difference, so a pause lasts at most 24.8 days.
 * @param steps  The most steps to run.
 * @return 0 when a script is still ready because the steps ran out; the milliseconds until the nearest paused
 *         script, or script of after, is due; -1 when no script waits for a time.
 */
int32_t dgx_tcl_step(dgx_tcl_t *tcl, uint32_t now_ms, uint32_t steps);

/* ---- Events -------------------------------------------------------------------------------------------------- */

/*
 * An event is a number and an int32_t value. A script waits for one through a command in C, dgx_tcl_wait_event(), or
 * has a handler run at each, dgx_tcl_on_event(); the program hands events to the scripts from its task, or from an
 * interrupt through the queue of the configuration.
 */

/**
 * @brief Reserve numbers of events: a set of commands takes its numbers when it is added, so two sets never share one.
 *
 * @return The first of @p count numbers, the others following it; 0, which is never an event, when @p count is 0
 *         or the numbers have run out.
 */
uint32_t dgx_tcl_events(dgx_tcl_t *tcl, uint32_t count);

/**
 * @brief Hand an event to the scripts, from the task of the interpreter.
 *
 * Every script that waits for the event goes on, with its value. When none waits and the event has a handler, the
 * handler runs at the next dgx_tcl_step(), as a new script, with the value as the last word of its command. While
 * the script of a handler runs, the events for it are kept as one, the last, which starts it again when it ends.
 * Otherwise the event is dropped.
 *
 * @return true when a script waited for the event or it has a handler.
 */
bool dgx_tcl_post(dgx_tcl_t *tcl, uint32_t event, int32_t value);

/**
 * @brief Hand an event to the scripts from an interrupt or from any task: it goes through dgx_tcl_config_t::queue,
 * whose events the task of the interpreter passes to dgx_tcl_post().
 *
 * It is inline, and reads only the configuration of the interpreter, so it runs where its caller runs: an interrupt
 * kept in IRAM may call it while the flash is busy, as the put function of the ready-made queue is in IRAM too. The
 * dgx_tcl_t must then lie in internal RAM. It is inlined at every level of optimization: a copy of its own would lie
 * in flash.
 *
 * @return false when there is no queue, or it is full and the event is lost.
 */
#ifdef __GNUC__
__attribute__((always_inline))
#endif
static inline bool dgx_tcl_post_from_isr(const dgx_tcl_t *tcl, uint32_t event, int32_t value)
{
    const dgx_tcl_queue_t *q = tcl->config.queue;
    return q && q->put && q->put(q->arg, event, value);
}

/* ---- Commands in C ------------------------------------------------------------------------------------------- */

/*
 * A set of commands is a file of descriptions, written as Tcl lists, and ordinary C functions with typed arguments:
 *
 *     prefix lamp_
 *     command lamp set {level int} {-fade int 0}
 *     command lamp wait {edge enum on off any} {-timeout int -1}
 *
 * dgx_tclc -H lamp.tcmd makes of it a header with the prototypes and the enums, and a C file with the table of the
 * commands and the adapters that lay the words out. The author writes the functions alone:
 *
 *     dgx_tcl_status_t lamp_set(dgx_tcl_call_t *call, int32_t level, int32_t fade)
 *     {
 *         if (level < 0 || level > 100) return dgx_tcl_errorf(call, "level %d is not 0 to 100", (int)level);
 *         return lamp_dim(call->ctx, level, fade) ? DGX_TCL_OK : dgx_tcl_error(call, DGX_TCL_LIT("the lamp is off"));
 *     }
 *
 * and the program adds the set: dgx_tcl_add_commands(&tcl, &lamp_commands, ctx). The scripts are compiled with
 * the same file (dgx_tclc -c lamp.tcmd), so a wrong command, a wrong number of words or a literal word of the wrong
 * kind stops the build of the script. The words come to the function checked and converted; the calls of the part
 * Values read what is left: lists, dictionaries, structures.
 *
 * A command never waits inside its function: it asks to be called again, after a time, at an event or when a body
 * has run, by what it returns (Requests below), and the interpreter calls the same function again with the same words,
 * its entry counted in call->entry. So a script may pause anywhere, inside a body a command runs as well. Nor does a
 * command run the scripts there: dgx_tcl_step() and dgx_tcl_deinit() called from its function are refused.
 *
 * A line bind of the file binds a command to a function of a library itself, for which dgx_tclc -H makes the whole
 * adapter, and a line type describes the objects the scripts hold by reference (References below).
 *
 * Instances, as the widgets of Tk are: a line class describes a class of objects of a type, a command makes an
 * instance of it under a path the script gives, and the path is a command of its own, whose subcommands are those of
 * the class:
 *
 *     type widget {ui_node_t *} ui_node_free
 *     class label widget
 *     options label {-text any} {-align {enum left center right} left}
 *     command label {path new label} @label
 *     instance label configure @label {given given}
 *     instance label cget {option @label}
 *
 *     label .status -text idle
 *     .status configure -text running
 *
 * @label stands for the options of the line options of that name, and a word of the kind @label is one of their
 * names. The function of a command that makes an instance gets the path as text and gives the object to
 * dgx_tcl_return_instance(); that of a subcommand gets the object first, after call, and a word of the kind given, the
 * options the call gave:
 *
 *     dgx_tcl_status_t ui_label(dgx_tcl_call_t *call, dgx_tcl_str_t path, dgx_tcl_str_t text, ui_align_t align)
 *     {
 *         ui_node_t *n = ui_label_new(call->ctx, path.text, text.text, align);
 *         return n ? dgx_tcl_return_instance(call, n) : dgx_tcl_error(call, DGX_TCL_LIT("no memory for a label"));
 *     }
 *
 *     dgx_tcl_status_t ui_label_configure(dgx_tcl_call_t *call, ui_node_t *self, dgx_tcl_str_t text, ui_align_t align,
 *                                         uint32_t given)
 *     {
 *         if (given & UI_LABEL_CONFIGURE_GIVEN_TEXT) ui_label_set_text(self, text.text);
 *         if (given & UI_LABEL_CONFIGURE_GIVEN_ALIGN) ui_label_set_align(self, align);
 *         return DGX_TCL_OK;
 *     }
 *
 * The instances are references with the path for a name (References below): a word of their type takes a path, and
 * dgx_tcl_ref_destroy() and dgx_tcl_ref_remove() destroy one, after which a call of its path is the error invalid
 * command name ".status".
 *
 * Objects, as TclOO makes them: a line constructor makes a class of objects, a command by its name, whose new and
 * create make an object, itself a command by its name, whose methods are the subcommands of the class and destroy:
 *
 *     type meter {meter_t *} meter_free
 *     class meter meter
 *     constructor meter {-unit any} {-scale int 1}
 *     instance meter add {count int}
 *
 *     set m [meter new -unit kg]
 *     $m add 3
 *     meter create water
 *     water destroy
 *
 * The function of the constructor, the prefix, the class and _new, gets the words alone and gives the object to
 * dgx_tcl_return_instance(), the name of the object being the interpreter's; destroy lets the object go by its type. An
 * object is a reference with its name, which a word of the type of its class takes.
 *
 * A class of the scripts may be below such a class, superclass meter, as below a class of TclOO: its objects have the
 * methods in C of the class and their own, and hold an object in C, which the constructor in C makes, through next in
 * the constructor of the scripts, or at once for a class with none, and gives to dgx_tcl_return_instance() as for an
 * object of its own class; the type lets it go when the object is destroyed. A line callback names a method the class
 * of the scripts defines and C calls, with texts for its words:
 *
 *     callback meter on_limit reading
 *
 * dgx_tcl_method_start() calls it from the task of the interpreter, dgx_tcl_method_post() from any task, through
 * dgx_tcl_config_t::ring (Methods called from C below).
 */

/**
 * @brief Text of Tcl in C: the bytes, a NUL after them, and their length.
 *
 * It points to the bytes of a value, never a copy; a word of the kind any keeps them valid while its command runs,
 * over all its entries.
 */
typedef struct
{
    const char *text;
    size_t      len;
} dgx_tcl_str_t;

/**
 * @brief Bytes of Tcl in C: a word of the kind bytes, a value read as bytes. Each character of the value from U+0000 to
 * U+00FF is a byte, as a byte array of Tcl 8.6.
 *
 * It points to the bytes of a value, never a copy of a value of bytes, which binary format and dgx_tcl_return_bytes()
 * make; a text whose characters are all below U+0080 is its own bytes, read in place too. A word of the kind bytes
 * keeps them valid while its command runs, over all its entries. A NUL follows them.
 */
typedef struct
{
    const uint8_t *data;
    size_t         len;
} dgx_tcl_bytes_t;

/** @brief A list, a word of the kind list or args: dgx_tcl_list_count() and dgx_tcl_list_item() read it. */
typedef struct
{
    dgx_tcl_value_t value;
} dgx_tcl_list_t;

/**
 * @brief The words left over of the kind int, or of an enum of numbers, {xs args int}: @c count integers, which stay
 * while the command runs. @c items is NULL when there are none.
 */
typedef struct
{
    const int32_t *items;
    uint32_t       count;
} dgx_tcl_ints_t;

/** @brief Code a command asks to run in the variables of its caller, with dgx_tcl_run(): a word of the kind body. */
typedef struct
{
    dgx_tcl_value_t value;
} dgx_tcl_body_t;

/** @brief An expression a command asks to evaluate, with dgx_tcl_eval(): a word of the kind expr. */
typedef struct
{
    dgx_tcl_value_t value;
} dgx_tcl_expr_t;

/**
 * @brief Code for later, a new script at the global level: a word of the kind script. It may be kept and started
 * later, with dgx_tcl_script_start().
 */
typedef struct
{
    dgx_tcl_value_t value;
} dgx_tcl_script_t;

/**
 * @brief A command and words of its own, to which a value is added as the last word: a word of the kind callback,
 * which dgx_tcl_on_event() makes the handler of an event.
 */
typedef struct
{
    dgx_tcl_value_t value;
} dgx_tcl_callback_t;

/**
 * @brief A variable, or a field of a structure, that a script named: a word of the kind var.
 *
 * Only the call of the command it was given to uses it, on any of its entries, finding it each time in the variables
 * of the caller of the command; any other call gets the error that it is not kept. dgx_tcl_var_keep() holds a global
 * one past the call, for the program to read, write and watch at any time, until dgx_tcl_var_release().
 */
typedef struct
{
    dgx_tcl_value_t   name; /**< The name as the script gave it. */
    struct dgxt_ctx  *x;    /* the interpreter's own: the script that called the command, NULL when kept */
    uint32_t          call; /* the interpreter's own: the number of the call it was given to, or of its holding */
    struct dgxt_keep *keep; /* the interpreter's own: the record of one kept */
} dgx_tcl_var_t;

/** @brief The kinds of the words of a command, as a file of descriptions names them. */
typedef enum
{
    DGX_TCL_ANY,      /**< dgx_tcl_str_t: text */
    DGX_TCL_INT,      /**< int32_t */
    DGX_TCL_FLOAT,    /**< float */
    DGX_TCL_BOOL,     /**< bool; a flag {-name} too */
    DGX_TCL_UINT32,   /**< uint32_t: an integer from -2^31 to 2^32 - 1 taken as 32 bits */
    DGX_TCL_ENUM,     /**< an enum made from the description: the number of the word in its list */
    DGX_TCL_LIST,     /**< dgx_tcl_list_t */
    DGX_TCL_VAR,      /**< dgx_tcl_var_t */
    DGX_TCL_BODY,     /**< dgx_tcl_body_t */
    DGX_TCL_SCRIPT,   /**< dgx_tcl_script_t */
    DGX_TCL_EXPR,     /**< dgx_tcl_expr_t */
    DGX_TCL_VALUE,    /**< dgx_tcl_value_t: the value as it is */
    DGX_TCL_ARGS,     /**< dgx_tcl_list_t: the words left over; dgx_tcl_ints_t with DGX_TCL_WORD_INTS */
    DGX_TCL_CALLBACK, /**< dgx_tcl_callback_t */
    DGX_TCL_REF,      /**< the object of a reference, as a pointer of the type a line type gives: a kind the file of descriptions names */
    DGX_TCL_NEW,      /**< dgx_tcl_str_t: the path of a new instance, {path new label}, dgx_tcl_return_instance(); empty when left out */
    DGX_TCL_SELF,     /**< the object of the instance a subcommand of a class is called for, a pointer of the type of the class: its first word */
    DGX_TCL_GIVEN,    /**< uint32_t: bit i set when the call gave the i-th option or flag of the description, {given given} */
    DGX_TCL_PROC,     /**< dgx_tcl_proc_t: a procedure, {target proc}, checked when the script is compiled (Light contexts below) */
    DGX_TCL_METHOD,   /**< dgx_tcl_proc_t: a method of the class of the object, {target method}, in a method only (Classes below) */
    DGX_TCL_BYTES,    /**< dgx_tcl_bytes_t: bytes, a character above U+00FF being an error */
    DGX_TCL_PHRASE,   /**< int32_t: the number of a phrase of the module, a text the call has written as it is; -1 for the empty one */
    DGX_TCL_INT64,    /**< int64_t: an int64_t of the script, or any integer of 64 bits */
    DGX_TCL_KINDS
} dgx_tcl_kind_t;

#define DGX_TCL_WORD_OPTIONAL 1u /**< It may be left out: a word with a value of its own, an option, a flag, args. */
#define DGX_TCL_WORD_OPTION   2u /**< -name value, anywhere among the words. */
#define DGX_TCL_WORD_FLAG     4u /**< -name alone, a bool. */
/**
 * Args whose words are each an integer, {xs args int}, or a member of an enum of numbers, {xs args color}, written by its
 * name: the function of the command gets them as an array, dgx_tcl_ints_t.
 */
#define DGX_TCL_WORD_INTS 8u

/** @brief The most words a command may describe. */
#define DGX_TCL_WORDS_MAX 64

struct dgx_tcl_type_t;
struct dgx_tcl_class_t;

/**
 * @brief A word of a description.
 *
 * The tables are made by dgx_tclc -H and lie in flash; they set @c data in order, as C++ initializes the first member
 * of a union, and a table written by hand may name @c values, @c type or @c cls.
 *
 * The words of the kinds DGX_TCL_SELF and DGX_TCL_GIVEN are not written by a script: the executor gives them. A
 * description has at most one of each, the first word of a subcommand of a class being DGX_TCL_SELF; one with a word
 * DGX_TCL_GIVEN has at most 32 options and flags.
 */
typedef struct
{
    const char *name; /**< Its name, without the - of an option. */
    const char *def;  /**< The value of a word that may be left out, as text; NULL for the zero of its kind. */
    union
    {
        const void                   *data;   /**< One of the three below, by the kind. */
        const char                   *values; /**< An enum: its words, each followed by a NUL. */
        const struct dgx_tcl_type_t  *type;   /**< A reference: the type of its objects. */
        const struct dgx_tcl_class_t *cls;    /**< DGX_TCL_NEW and DGX_TCL_SELF: the class of the instance. */
    };
    uint8_t kind;    /**< dgx_tcl_kind_t */
    uint8_t flags;   /**< DGX_TCL_WORD_* */
    uint8_t nvalues; /**< An enum: the number of its words. */
} dgx_tcl_word_t;

/**
 * @brief The adapter dgx_tclc -H makes for a command: it reads the words the executor laid out, one for each word of
 * the description in its order, with the dgx_tcl_word_*() calls at the end of this header, and calls the function of
 * the command.
 */
typedef dgx_tcl_status_t (*dgx_tcl_adapter_t)(dgx_tcl_call_t *call, const dgx_tcl_value_t *words);

/** @brief A command of a set. */
typedef struct
{
    const char           *name; /**< "gpio" */
    const char           *sub;  /**< "set", "scan start" for a command of three words, or NULL for a command without subcommands */
    const dgx_tcl_word_t *words;
    dgx_tcl_adapter_t     fn;
    uint32_t              sig;    /**< The signature of the description, which a module compiled with it keeps. */
    uint8_t               nwords; /**< At most DGX_TCL_WORDS_MAX. */
} dgx_tcl_command_t;

/**
 * @brief A class of instances: the objects of a type that commands of a set make under paths, and the subcommands
 * of the paths. dgx_tclc -H makes one of each line class, named by the prefix, the class and _class, as
 * ui_label_class.
 */
typedef struct dgx_tcl_class_t
{
    const char                  *name; /**< "label": letters, digits and _. */
    const struct dgx_tcl_type_t *type; /**< The type of its objects, which lets an instance destroyed go. */
    /**
     * Its subcommands in the order of their names, each with the name of the class and the subcommand, as
     * {"label", "configure", ...}, its first word of the kind DGX_TCL_SELF of this class.
     */
    const dgx_tcl_command_t *subs;
    uint32_t                 count;
    /**
     * The constructor of a class of objects, from its line constructor, NULL for a class of instances at paths: a
     * description named by the class alone, its first word of the kind DGX_TCL_NEW of this class, the name of the object,
     * which its function does not get. A table written by hand for a class of instances leaves it zero.
     */
    const dgx_tcl_command_t *ctor;
    /**
     * The methods C calls on the objects of a class of objects, from its lines callback, which a class of the scripts
     * below it defines; NULL for none, as in a table written by hand for a class whose methods C does not call.
     */
    const struct dgx_tcl_callback_line_t *callbacks;
    uint32_t                              ncallbacks;
} dgx_tcl_class_t;

/**
 * @brief A method C calls on an object of a class of objects in C, from a line callback of its file of descriptions,
 * callback meter on_limit reading: the name of the method and those of its words, which are texts.
 */
typedef struct dgx_tcl_callback_line_t
{
    const char        *name;   /**< "on_limit": letters, digits and _. */
    const char *const *words;  /**< The names of its words, {"reading"}. */
    uint32_t           nwords; /**< At most DGX_TCL_WORDS_MAX. */
} dgx_tcl_callback_line_t;

/** @brief A number given to a procedure called from C or taken from it, or a field of an owner: an integer or a float. */
typedef struct
{
    bool is_float; /**< which of the two it is */
    union
    {
        int32_t i; /**< the integer */
        float   f; /**< the float */
    };
} dgx_tcl_number_t;

/** @brief An integer as a number for dgx_tcl_proc_call(). */
static inline dgx_tcl_number_t dgx_tcl_number_int(int32_t i)
{
    dgx_tcl_number_t n;
    n.is_float = false;
    n.i        = i;
    return n;
}

/** @brief A float as a number for dgx_tcl_proc_call(). */
static inline dgx_tcl_number_t dgx_tcl_number_float(float f)
{
    dgx_tcl_number_t n;
    n.is_float = true;
    n.f        = f;
    return n;
}

/**
 * @brief The owner of the light contexts and of the procedures called from C of a program, the object of the classes, as
 * the set of its commands describes it, from the lines owner and field of its file of descriptions: where the variables
 * of a class lie in it, which the methods read and write, and the fields they read (Classes, below).
 */
typedef struct dgx_tcl_owner_t
{
    size_t             params;  /**< offsetof() the int32_t array of the variables in the structure of the owner; SIZE_MAX for none */
    uint8_t            nparams; /**< The variables it holds: a module whose class declares more is not loaded. */
    uint8_t            nfields; /**< The fields the scripts read. */
    const char *const *fields;  /**< Their names, by their numbers. */
    /** The value of field @p field of the owner. */
    dgx_tcl_number_t (*get)(void *owner, uint32_t field);
    /**
     * Writes parameter @p param of the owner, which tells the game of it, or, while the game only rehearses, writes
     * it and tells no one: DGX_TCL_OK, or DGX_TCL_ERROR for a value it refuses, an error of the script. NULL: the
     * interpreter writes the parameter itself.
     */
    dgx_tcl_status_t (*set)(void *owner, uint32_t param, int32_t value);
} dgx_tcl_owner_t;

/**
 * @brief A set of commands: the table a file of descriptions gives, named by its prefix, as lamp_commands. A table
 * written by hand for a set with no classes names its first two members and leaves the others zero.
 */
typedef struct
{
    const dgx_tcl_command_t      *commands;
    uint32_t                      count;
    const dgx_tcl_class_t *const *classes; /**< The classes of the instances its commands make, in any order. */
    uint32_t                      nclasses;
    const dgx_tcl_owner_t        *owner; /**< The owner its light contexts and calls from C run for; NULL for none. */
    /**
     * The descriptions its commands, the subcommands and the constructors of its classes had before, for modules compiled
     * with them, in any order, up to one whose name is NULL; NULL for none. The adapters are those dgx_tclc -H makes with -O.
     */
    const dgx_tcl_command_t *old;
} dgx_tcl_commands_t;

/**
 * @brief Add a set of commands to an interpreter, before the modules that call them are loaded.
 *
 * The interpreter keeps one record for the set and nothing for each command, which it finds by name in the table:
 * by halving when the table is in the order of names and subcommands, as dgx_tclc -H writes it, and with an order
 * of 2 bytes for each command when it is not.
 *
 * @param set The table, which must stay where it is as long as the interpreter lives.
 * @param ctx Passed to the commands of the set as call->ctx, those of its classes among them.
 * @return DGX_TCL_OK; DGX_TCL_ERROR without memory, when a command of the set is there already, from another set or
 *         as a procedure, or has the name of an object the scripts made, when a table out of that order has more than
 *         65535 commands, or when a class of the set has the name of a class of another set, or subcommands out of the
 *         order of their names or not of its own, which the error function of the configuration is told of. The set is
 *         then not added.
 */
dgx_tcl_status_t dgx_tcl_add_commands(dgx_tcl_t *tcl, const dgx_tcl_commands_t *set, void *ctx);

/*
 * Text from C. The calls that take text, a result, an error, an element of a list, a write to a variable, take a
 * pointer and a length, and copy the text, but for constant text: DGX_TCL_CONST(len) marks a text that lives as long
 * as the interpreter and has a NUL right after its len bytes, a literal or a static const array, which is then not
 * copied and takes no memory. DGX_TCL_LIT("ok") gives both for a literal. The NUL is part of the promise: the byte
 * after the text is read, so a text that ends with no NUL is read past its end. A length short of its text, with no
 * NUL at that place, and a text longer than 16 MB are copied. A buffer on the stack must never be marked so.
 */

/** @brief The top bit of a length, which marks a constant text. */
#define DGX_TCL_CONST_FLAG ((size_t)1u << 31)
/** @brief The length of a constant text, which lives as long as the interpreter and has a NUL after it. */
#define DGX_TCL_CONST(len) ((size_t)(len) | DGX_TCL_CONST_FLAG)
/** @brief A literal and its length, marked constant: two arguments. */
#define DGX_TCL_LIT(literal) (literal), DGX_TCL_CONST(sizeof(literal) - 1)

/*
 * The result of a command: the empty string unless one of these sets it, each in place of the result set before. Each
 * returns DGX_TCL_OK, or DGX_TCL_ERROR with the error out of memory set, so a command may return what it returns. The
 * errors below set their message in the same place, so a command that returns DGX_TCL_OK after one has the message for
 * its result; the calls that read values (Values below) set nothing there.
 */

/** @brief Make an integer the result. */
dgx_tcl_status_t dgx_tcl_return_int(dgx_tcl_call_t *call, int32_t value);
/** @brief Make an integer of 64 bits the result: an int64_t of the script, whatever its size. */
dgx_tcl_status_t dgx_tcl_return_int64(dgx_tcl_call_t *call, int64_t value);
/** @brief Make a float the result. */
dgx_tcl_status_t dgx_tcl_return_float(dgx_tcl_call_t *call, float value);
/** @brief Make a boolean the result, 1 or 0. */
dgx_tcl_status_t dgx_tcl_return_bool(dgx_tcl_call_t *call, bool value);
/** @brief Make a text the result: copied, unless its length is marked constant (Text from C above). */
dgx_tcl_status_t dgx_tcl_return_str(dgx_tcl_call_t *call, const char *text, size_t len);
/** @brief Make a value the result, a word given to the command or a value read, which the result then holds too. */
dgx_tcl_status_t dgx_tcl_return_value(dgx_tcl_call_t *call, dgx_tcl_value_t value);
/**
 * @brief Make bytes the result, copied: a value of bytes, each byte a character U+0000 to U+00FF, as binary format
 * makes. It takes about @p len bytes of memory, and its text only when a script reads it as text, a byte from 0x80 on
 * being two bytes of UTF-8 there; no bytes give the empty string.
 */
dgx_tcl_status_t dgx_tcl_return_bytes(dgx_tcl_call_t *call, const uint8_t *data, size_t len);
/**
 * @brief Add an integer to the result as an element: the result becomes a list. A result set as a text that is no
 * list cannot take one: that is the error of Tcl, set in the call.
 */
dgx_tcl_status_t dgx_tcl_append_int(dgx_tcl_call_t *call, int32_t value);
/** @brief Add an int64_t to the result as an element, as dgx_tcl_append_int() does. */
dgx_tcl_status_t dgx_tcl_append_int64(dgx_tcl_call_t *call, int64_t value);
/** @brief Add a float to the result as an element, as dgx_tcl_append_int() does. */
dgx_tcl_status_t dgx_tcl_append_float(dgx_tcl_call_t *call, float value);
/** @brief Add a text to the result as an element, as dgx_tcl_append_int() does; copied, unless marked constant. */
dgx_tcl_status_t dgx_tcl_append_str(dgx_tcl_call_t *call, const char *text, size_t len);
/** @brief Add a value to the result as an element, as dgx_tcl_append_int() does; the list holds it. */
dgx_tcl_status_t dgx_tcl_append_value(dgx_tcl_call_t *call, dgx_tcl_value_t value);
/** @brief Add bytes to the result as an element, a value of bytes as dgx_tcl_return_bytes() makes, as dgx_tcl_append_int() does. */
dgx_tcl_status_t dgx_tcl_append_bytes(dgx_tcl_call_t *call, const uint8_t *data, size_t len);

/**
 * @brief Raise an error with a message: catch intercepts it, and when nothing does the program gets it with the
 * place in the script. The text is copied, unless its length is marked constant.
 *
 * @return DGX_TCL_ERROR, for the command to return.
 */
dgx_tcl_status_t dgx_tcl_error(dgx_tcl_call_t *call, const char *text, size_t len);

/**
 * @brief Raise an error with a message made by a format of its own, without stdio.
 *
 * It takes the arguments of printf, flags, widths, precisions and lengths included: %d %i %u %x %X %o %s %p as printf
 * writes them, %c a character of Unicode, %f %e %g a float or a double as Tcl writes a float, which takes a precision
 * but does not use it, %%. The C compiler checks the arguments against the format; on the ESP32 an int32_t is a long,
 * so it goes to %d cast to int, or to "%" PRId32.
 *
 * @return DGX_TCL_ERROR, for the command to return.
 */
#ifdef __GNUC__
__attribute__((format(printf, 2, 3)))
#endif
dgx_tcl_status_t dgx_tcl_errorf(dgx_tcl_call_t *call, const char *format, ...);

/**
 * @brief Raise an error of a library: its message, and an -errorcode of three words, the class of the codes, the name
 * of this one and its number, as ESP_ERR ESP_ERR_TIMEOUT 263 for an esp_err_t.
 *
 * The errors of the system in Tcl give a message where this gives the number: POSIX ENOENT {no such file or
 * directory}; the codes of ESP-IDF have names but no messages. The message is @p message, or the name when it is NULL.
 *
 * @return DGX_TCL_ERROR, for the command to return.
 */
dgx_tcl_status_t dgx_tcl_error_code(dgx_tcl_call_t *call, const char *message, const char *cls, const char *name, int32_t number);

/*
 * Requests. A command returns one of these, and is called again with the same words when what it asked for is done:
 * after ms milliseconds; when the event comes, or after timeout_ms unless it is below 0, call->expired telling which;
 * at its next turn, the other scripts running first; when the body has run, or the expression has been evaluated,
 * call->code and call->result telling how they ended. A body runs in the variables of the caller of the command, and
 * may pause as any code may; break and continue in it come to the command as codes. The result of the command is the
 * one its last entry sets, the empty string without one: a result set before a request is dropped.
 */

/** @brief Ask to be called again in @p ms milliseconds. Returns DGX_TCL_OK. */
dgx_tcl_status_t dgx_tcl_wait_ms(dgx_tcl_call_t *call, int32_t ms);

/**
 * @brief Ask to be called again when the event comes, call->value then its value, or when @p timeout_ms have passed,
 * call->expired then true; a negative timeout waits for ever. Returns DGX_TCL_OK.
 */
dgx_tcl_status_t dgx_tcl_wait_event(dgx_tcl_call_t *call, uint32_t event, int32_t timeout_ms);

/** @brief Ask to be called again at the next turn, the other scripts that are ready running first. Returns DGX_TCL_OK. */
dgx_tcl_status_t dgx_tcl_yield(dgx_tcl_call_t *call);

/**
 * @brief Ask to run a body in the variables of the caller, and to be called again when it has run. A body a call left
 * out, of a word {body body {}}, runs nothing: the command is called again as after a body that ended at once.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR with the error set, for a body that is not one of the caller: one kept and given
 *         to another command, or one compiled in another procedure.
 */
dgx_tcl_status_t dgx_tcl_run(dgx_tcl_call_t *call, dgx_tcl_body_t body);

/** @brief Ask to evaluate an expression in the variables of the caller, and to be called again with its value, as dgx_tcl_run(). */
dgx_tcl_status_t dgx_tcl_eval(dgx_tcl_call_t *call, dgx_tcl_expr_t expr);

/**
 * @brief Make the callback the handler of an event, in place of the one it had; the empty list takes the handler
 * away. Each time the event comes and no script waits for it, the callback runs as a new script at the global level,
 * with the value of the event as its last word, and the stack of dgx_tcl_config_t::stack_cells.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR with the error set: a callback that is no list, no memory.
 */
dgx_tcl_status_t dgx_tcl_on_event(dgx_tcl_call_t *call, uint32_t event, dgx_tcl_callback_t callback);

/**
 * @brief Start a script, a word of the kind script that may have been kept, as a new script at the global level,
 * with the stack of dgx_tcl_config_t::stack_cells. It runs at the next turn, and an error in it goes to the error
 * function of the configuration.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR without memory, or for a body or an expression, which runs only where it is
 *         written.
 */
dgx_tcl_status_t dgx_tcl_script_start(dgx_tcl_t *tcl, dgx_tcl_script_t script);

/**
 * @brief Start a callback, a word of the kind callback that may have been kept, with a value as its last word, as a
 * new script at the global level, as the handler of an event starts: -command {keep brightness} of a slider runs
 * keep brightness 75. The empty list starts nothing. It runs at the next turn, and an error in it goes to the error
 * function of the configuration.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR without memory, or for a callback that is no list, which the error function of
 *         the configuration is told of.
 */
dgx_tcl_status_t dgx_tcl_callback_start(dgx_tcl_t *tcl, dgx_tcl_callback_t callback, int32_t value);
/** @brief The same with a float as the last word. */
dgx_tcl_status_t dgx_tcl_callback_start_float(dgx_tcl_t *tcl, dgx_tcl_callback_t callback, float value);
/** @brief The same with a text as the last word: copied, unless its length is marked constant (Text from C above). */
dgx_tcl_status_t dgx_tcl_callback_start_str(dgx_tcl_t *tcl, dgx_tcl_callback_t callback, const char *text, size_t len);

/*
 * Methods called from C. A class of objects in C names in its lines callback the methods it calls on its objects, and
 * a class of the scripts below it defines them, as a client of a broker in C tells its object of each message:
 *
 *     callback mqtt_client on_message topic payload
 *
 *     oo::class create sensor_link {
 *         superclass mqtt_client
 *         method on_message {topic payload} {puts "$topic: $payload"}
 *     }
 *
 * C names the object by the pointer its constructor gave to dgx_tcl_return_instance(), the method by its name, and
 * gives the words as texts, each of a length, copied: the method runs as `$object on_message topic payload` would,
 * as a new script at the global level with the stack of dgx_tcl_config_t::stack_cells, exported or not, as my calls
 * it, and an error in it goes to the error function of the configuration. The build checks that the method takes so
 * many words. An object whose class defines no such method in the scripts, an object of the class in C itself among
 * them, skips the call, as an event without a handler is dropped.
 */

/**
 * @brief Call a method on an object, from the task of the interpreter: it runs at the next turn.
 *
 * @param object The pointer the constructor in C gave to dgx_tcl_return_instance().
 * @param method The name of a line callback of the class of the object.
 * @param texts  The words, @p n of them, as many as the line names; copied.
 * @param lens   Their lengths; NULL when each ends with a NUL.
 * @return DGX_TCL_OK, the call skipped too; DGX_TCL_ERROR with the error function told why, for an object of no
 *         class in C of the interpreter, a method no line callback of its class names or a count of words other than
 *         that of the line, no memory, a build that leaves the methods called from C out, and a call from the function
 *         of a type, which may let an object go at the end of the interpreter, of a watch or a change, or from the output
 *         or the error function, as dgx_tcl_start() is refused there.
 */
dgx_tcl_status_t dgx_tcl_method_start(dgx_tcl_t *tcl, void *object, const char *method, const char *const *texts, const size_t *lens, uint32_t n);

/**
 * @brief Call a method on an object from any task, the task of the interpreter too, but not from an interrupt: the
 * message, the object, the method and the texts copied, goes in the ring of dgx_tcl_config_t::ring, and the task of the
 * interpreter takes it in dgx_tcl_step(), as dgx_tcl_method_start() would, one at a time: the method of the next
 * message starts once no method C called is ready to run, that of the one before having paused or ended. The first
 * message after the ring was found empty wakes the task, as an event does: it puts event 0, which is no event, in
 * dgx_tcl_config_t::queue, which dgx_tcl_step_wait() waits on.
 *
 * The call reads no record of the interpreter that its task changes, but the sets of commands added: they are added
 * before any task posts, and the tasks stop posting before dgx_tcl_deinit(). It checks the method and the count of the
 * words by the lines callback of the classes of the sets, which never change. The object is found when the message is
 * taken, and takes only the messages posted after its object in C was attached to it, when the constructor in C gave it
 * to dgx_tcl_return_instance(): a message posted before, while the constructor in C runs too, is dropped, and so is one
 * for an object destroyed meanwhile, which never reaches an object made later at the same address. A library that may
 * call back as soon as it makes its object starts that after the constructor, in a method such as connect.
 * dgx_tcl_deinit() drops the messages left; a function of a type it calls posts none, the sets being gone then.
 *
 * @return true when the message is in the ring; false when there is no ring, it is full, the method is named by no
 *         line callback of the sets with @p n words, or the build leaves the methods called from C out: the message is
 *         lost, as an event of dgx_tcl_post_from_isr() is.
 */
bool dgx_tcl_method_post(dgx_tcl_t *tcl, void *object, const char *method, const char *const *texts, const size_t *lens, uint32_t n);

/* ---- Light contexts ------------------------------------------------------------------------------------------ */

/*
 * A light context runs the steps of something a program keeps many of, the actors of a game, sprites, machines of
 * states: a procedure without parameters that runs until a command of the program pauses it, and goes on from there at
 * the next call, while the program keeps the time, the order and everything else. Its record is the program's
 * memory, a dgx_tcl_light_t followed by its cells, a few dozen bytes: which procedure runs, where it goes on, and a
 * cell for each of its local variables. While it runs it takes a working stack of the interpreter, one for each level
 * of light contexts run one inside another, made at its first need and kept until dgx_tcl_deinit(); between its runs it
 * holds nothing of the interpreter. A whole owner, with a command frame {image int} {ms int} of its set:
 *
 *     typedef struct
 *     {
 *         uint32_t due; // ms
 *         int32_t  image, y;
 *         DGX_TCL_LIGHT_OF(4) steps;
 *     } actor_t;
 *
 *     dgx_tcl_status_t act_frame(dgx_tcl_call_t *call, int32_t image, int32_t ms)
 *     {
 *         actor_t *a = call->owner;
 *         a->image   = image;
 *         return dgx_tcl_light_pause(call, ms); // the time of this step
 *     }
 *
 *     void actor_start(actor_t *a, uint32_t now)
 *     {
 *         dgx_tcl_light_init(&a->steps.light, 4);
 *         dgx_tcl_light_enter_proc(&tcl, &a->steps.light, dgx_tcl_proc_find(&tcl, &unit, "bot_hop", 7));
 *         a->due = now;
 *     }
 *
 *     void actor_advance(actor_t *a, uint32_t now)
 *     {
 *         int32_t ms;
 *         // an actor whose procedure has ended, or that an error ended, runs no more
 *         while (dgx_tcl_light_proc(&a->steps.light).id && (int32_t)(now - a->due) >= 0 &&
 *                dgx_tcl_light_resume(&tcl, &a->steps.light, a, 256, &ms) == DGX_TCL_LIGHT_PAUSED)
 *             a->due += (uint32_t)ms;
 *     }
 *
 * with the procedure, which pauses in its loop twelve times:
 *
 *     proc bot_hop {} {
 *         foreach d {-6 -5 -4 -3 -2 -1 1 2 3 4 5 6} {frame 7 35; dy $d}
 *     }
 *
 * The rules a light context keeps:
 *
 * - Its record holds numbers only, and the interpreter keeps no list of light contexts and no pointer to one: the
 *   program may copy it as it is, memcpy() to another place, and go on with the copy, or drop it while it pauses with no
 *   call at all. While dgx_tcl_light_resume() runs it, it stays where it is and the program does not write it; a copy
 *   taken then, by the function of one of its commands, is the light context at its last pause, which may go on apart:
 *   a game saves its actors so in the middle of a step.
 * - dgx_tcl_light_resume() refuses a record it finds spoiled, ending it, but its checks are cheap ones, made at every
 *   run: a cell of a string or a list that names none of the module, a place to go on at that follows no call of a
 *   command, at the start a place other than the start, more local variables than cells. A record the program reads
 *   back from elsewhere, a file or flash, may pass them and still break the interpreter, one of another build of the
 *   modules or one spoiled there: the program gives such a record to dgx_tcl_light_check() before it runs it.
 * - A command pauses it with dgx_tcl_light_pause(), only as a command of the procedure the light context runs, where the
 *   stack of that procedure holds nothing under the words of the command: between its commands, those of the bodies of
 *   if, while, for, foreach, switch and catch and of the body of try, which run in place, and in the first word of
 *   another command, set x [frame 7 35] or if {[frame 7 35] eq {}}. Not inside a procedure that one called other than
 *   by tailcall, not inside a body another command runs, not after other words of a command, as in list a [frame 7 35],
 *   not in the handlers and the finally of try, which keep the outcome of its body, nor in the body of lmap, which keeps
 *   the list it makes. Anywhere else, and in a context that is no light one, the pause is a Tcl error. When the light
 *   context goes on, the result of that command is the empty string, which the command whose word it was gets.
 * - At a pause each local variable of the procedure goes to a cell: an integer, a float, the empty string, none, or a
 *   string or a list that lies in the module of the procedure, a literal word or an element of a literal list. Any other
 *   value, a string or a list made while it runs, and a variable that stands for another, made by global or upvar, is a
 *   Tcl error at the pause that names the variable: such values belong in global variables, $::x, or in the owner, read
 *   and written by its commands. A list read from a variable is made when it is read, foreach x $l or lindex $l 1, even
 *   when the variable holds a word written in the script, and the variable holds that list from then on: write the
 *   list in the command, foreach x {p q r}.
 * - A loop foreach keeps its lists in locals of its own, so a loop over a literal list may pause in its body; so does
 *   dict for over a literal dictionary with no key twice, which is the list of its keys and values, but not over one
 *   from a variable. Those locals of a loop that an exception left keep nothing a pause needs. for, while, if and
 *   switch keep nothing while their bodies run, but for a switch Tcl would run uncompiled, whose arms keep the pattern
 *   that matched under them.
 * - tailcall, and dgx_tcl_jump() of a command, end the procedure that runs and run another in its place from its start:
 *   the record then names that one. A procedure with more local variables, those of its loops foreach among them,
 *   than the record has cells, or with a stack that the working stack does not hold, is a Tcl error at the call that
 *   would run it, as dgx_tcl_light_enter_proc() refuses one.
 * - A light context does not wait, as its owner runs it: after ms in it, and a command that asks to be called again
 *   later, are Tcl errors. A command may run a body in it.
 * - An error that nothing catches ends the light context, and so do the steps running out: the error function of the
 *   configuration is told, with the place and the chain of calls; it runs again only from dgx_tcl_light_enter_proc(),
 *   or dgx_tcl_light_enter() for a method. An exception that leaves the procedure, break outside a loop, or an error of
 *   a command tailcall ran in its place, is at the line the text of the procedure begins on, as nothing called it.
 * - The function of any command, of a light context or of another script, may resume another light context, up to
 *   dgx_tcl_config_t::light_depth of them one inside another: an actor that hits another runs the steps of the other at
 *   once, and so may the function of a command cancelled as the steps run out. Resuming the light context that runs,
 *   the record at the address it runs from, is refused.
 */

/**
 * @brief A procedure of a module, as dgx_tcl_proc_find() and dgx_tcl_proc_at() give it and a word of the kind proc
 * does: the number of its module, and its number in the module. An id of 0 is none.
 *
 * The modules are numbered from 0 in the order they are loaded: by dgx_tcl_load(), by dgx_tcl_compile(), and by a text
 * of eval or a line of a console that defines a struct, which stays as long as the interpreter and takes the next
 * number when it is compiled. A module the compiler on the chip makes for any other text of eval or line of a console
 * may go, and has no number, nor a procedure of it. So the same program that loads the same modules, and runs such
 * texts with structs in the same order, names the same procedures by the same numbers.
 */
typedef struct dgx_tcl_proc_t
{
    uint32_t id;
} dgx_tcl_proc_t;

/**
 * @brief The procedure of a name of a module, as it defines it, whether the script of the module has run or not;
 * none when the module has none of that name, and for a method, which no name defines. The procedures it calls by their
 * names are found among those defined, as any call finds them: the script of the module runs once before. A module
 * built for release, without its tables of lines, keeps the name of a procedure only when something may call it by
 * that name while the scripts run: KEEP of dgx_tcl_need() names one the program finds so, and dgx_tcl_proc_at() finds
 * any by its number.
 */
dgx_tcl_proc_t dgx_tcl_proc_find(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, const char *name, size_t len);

/**
 * @brief Procedure @p number of a module, in the order of its table, which dgx_tclc -p writes with the names and the
 * number of local variables of each, those of its loops foreach among them: the cells a light context needs to run it;
 * none past its end.
 */
dgx_tcl_proc_t dgx_tcl_proc_at(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, uint32_t number);

/**
 * @brief The record of a light context: its members are the interpreter's own. Its cells follow it in memory: the
 * program gives dgx_tcl_light_size() bytes at an address divisible by 4, as DGX_TCL_LIGHT_OF() declares them.
 */
typedef struct dgx_tcl_light_t
{
    uint16_t module; /* the number of the module of the procedure that runs */
    uint16_t proc;   /* the procedure in its module */
    uint16_t pc;     /* where its code goes on */
    uint8_t  state;  /* where it is: ended, at the start of the procedure, paused; while it runs, at its last pause */
    uint8_t  cells;  /* the cells that follow: 4 bytes each, then a byte each for what the cell holds */
    uint32_t cls;    /* the class of its object, the id of a dgx_tcl_ooclass_t; 0 for none */
} dgx_tcl_light_t;

/** @brief The most cells a light context has, as many as a procedure may have local variables. */
#define DGX_TCL_LIGHT_CELLS_MAX 255u

/** @brief The bytes of a light context with @p cells cells, a constant expression for a cells that is one. */
#define DGX_TCL_LIGHT_SIZE(cells) (sizeof(dgx_tcl_light_t) + ((size_t)(cells) * 5u + 3u) / 4u * 4u)

/** @brief A type of the storage of a light context with @p cells cells; its member light is the record. */
#define DGX_TCL_LIGHT_OF(cells)                                \
    union                                                      \
    {                                                          \
        dgx_tcl_light_t light;                                 \
        uint32_t        words[DGX_TCL_LIGHT_SIZE(cells) / 4u]; \
    }

/** @brief The bytes of a light context with @p cells cells, DGX_TCL_LIGHT_SIZE() for a number known when it runs. */
size_t dgx_tcl_light_size(uint32_t cells);

/**
 * @brief Make a light context of @p cells cells in the storage the program gives, ended: it runs once a procedure is
 * entered. It takes nothing of an interpreter.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR for more than DGX_TCL_LIGHT_CELLS_MAX cells, or a record at an address not divisible
 *         by 4, where an ESP32 cannot read the cells: nothing is written then.
 */
dgx_tcl_status_t dgx_tcl_light_init(dgx_tcl_light_t *light, uint32_t cells);

/**
 * @brief A class of a module (Classes below), as dgx_tcl_class_find() and dgx_tcl_class_at() give it: the number of its
 * module, numbered as for dgx_tcl_proc_t, and its number in the module. An id of 0 is none.
 */
typedef struct dgx_tcl_ooclass_t
{
    uint32_t id;
} dgx_tcl_ooclass_t;

/**
 * @brief Put a light context at the start of a method, for an object of class @p cls, the owner given to
 * dgx_tcl_light_resume(): its variables without values, to run at the next dgx_tcl_light_resume(). The method is one the
 * class exports, by the name it has there: its own, or one of a base the class does not define again (Classes below),
 * which a call without words may call, with no parameters or with a default value for each. The record keeps the class,
 * which the methods it calls by my are found in.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR, with the error function of the configuration told why, for each of these:
 *         - called from the functions that run inside the interpreter (Tasks above): the record is left as it was;
 *         - the light context that runs, the record at that address: left as it was;
 *         - none, or a procedure of no module loaded, "no such procedure": the light context ended;
 *         - no class, or one of no module loaded, "no such class": ended;
 *         - a class whose objects the scripts make, no owners: ended;
 *         - a procedure that is no method the class exports: ended;
 *         - a procedure with more local variables, those of its loops foreach among them, than the light context has
 *           cells: ended;
 *         - one whose stack the working stack of light contexts, dgx_tcl_config_t::light_cells, does not hold: ended;
 *         - one with parameters that need words: ended.
 */
dgx_tcl_status_t dgx_tcl_light_enter(dgx_tcl_t *tcl, dgx_tcl_light_t *light, dgx_tcl_ooclass_t cls, dgx_tcl_proc_t method);

/**
 * @brief The same for a procedure that is no method, for no object: a method is refused, as one entered only with its
 * class.
 */
dgx_tcl_status_t dgx_tcl_light_enter_proc(dgx_tcl_t *tcl, dgx_tcl_light_t *light, dgx_tcl_proc_t proc);

/** @brief The class of the object of a light context, as dgx_tcl_light_enter() gave it; none for one entered without. */
dgx_tcl_ooclass_t dgx_tcl_light_class(const dgx_tcl_light_t *light);

/**
 * @brief The procedure the light context runs: the one it paused in, or entered and has not started; none once it has
 * ended. While it runs, the one of its last pause, as the record says until the run ends.
 */
dgx_tcl_proc_t dgx_tcl_light_proc(const dgx_tcl_light_t *light);

/**
 * @brief Check a record the program reads back from elsewhere, a file or flash, before it runs it: whether it is one
 * a light context of the modules loaded could leave, so that it runs without breaking the interpreter. Its procedure
 * is in a module loaded, the record has @p cells cells, those its storage has, and a cell for each local variable of
 * the procedure, each holding what a pause writes; it is at the start of the procedure, or at a place a pause leaves,
 * right after the call of a command with nothing on the stack of the procedure under its words. An ended record
 * passes too. The place is found by the walk of the code the check of a module makes when it loads, over the code of
 * that procedure only, which takes four bytes of memory for each byte of its code for a while. A record of another
 * build of the modules may pass and then go on at some place of this build: the program that keeps records of a
 * build tells them by something of its own, a number of the build kept with them.
 * @return DGX_TCL_OK; DGX_TCL_ERROR, with the error function told why, for a record that fails, and out of memory.
 */
dgx_tcl_status_t dgx_tcl_light_check(dgx_tcl_t *tcl, const dgx_tcl_light_t *light, uint32_t cells);

/** @brief How dgx_tcl_light_resume() ended. */
typedef enum
{
    DGX_TCL_LIGHT_PAUSED, /**< a command paused it, with dgx_tcl_light_pause(): *value the value it gave */
    DGX_TCL_LIGHT_ENDED,  /**< its procedure ended: *value its result when that is an integer, else 0 */
    DGX_TCL_LIGHT_FAILED, /**< an error ended it, or the call was refused; the error function was told */
    DGX_TCL_LIGHT_SPENT,  /**< the steps ran out before it paused, which ended it; the error function was told */
} dgx_tcl_light_status_t;

/**
 * @brief Run a light context from where it paused, or from the start of its procedure, until a command pauses it, its
 * procedure ends, an error ends it, or @p steps steps have run, steps as dgx_tcl_step() counts them.
 *
 * Its commands find @p owner in call->owner. It may be called from the function of a command, of a light context or of
 * another script, up to dgx_tcl_config_t::light_depth light contexts one inside another; from the functions that run
 * inside the interpreter (Tasks above) it is refused, as it is for the light context that runs, one that has ended, and
 * past that depth, the light context then left as it was. A record found spoiled (the rules above), or whose procedure
 * the working stack does not hold, is refused and ended.
 *
 * @param value Where the value of the pause or the result goes; 0 otherwise.
 */
dgx_tcl_light_status_t dgx_tcl_light_resume(dgx_tcl_t *tcl, dgx_tcl_light_t *light, void *owner, uint32_t steps, int32_t *value);

/**
 * @brief Pause the light context that runs the command, giving @p value to its owner, which dgx_tcl_light_resume()
 * returns with: return dgx_tcl_light_pause(call, ms). The command is not called again: when the light context goes on,
 * its result is the empty string. Where no light context may pause (the rules above), on a later entry of a command
 * too, the command ends instead with the Tcl error that says why.
 *
 * @return DGX_TCL_OK, for the command to return.
 */
dgx_tcl_status_t dgx_tcl_light_pause(dgx_tcl_call_t *call, int32_t value);

/**
 * @brief End the procedure that called the command, and run @p proc in its place from its start, as tailcall proc
 * would: return dgx_tcl_jump(call, proc). The procedure is called with no words, its result becomes that of the one
 * that ended, and at the bottom of a light context the record names it from then on. Inside a catch, a try or a body
 * another command runs, and on a later entry of the command, the jump waits for the procedure to end, as tailcall does
 * there. Where no procedure runs, for none, for a procedure that needs words, and at the bottom of a light context for
 * one with more local variables than its cells or a stack the working stack does not hold, the command ends instead
 * with the Tcl error that says why.
 *
 * @return DGX_TCL_OK, for the command to return.
 */
dgx_tcl_status_t dgx_tcl_jump(dgx_tcl_call_t *call, dgx_tcl_proc_t proc);

/* ---- Procedures called from C -------------------------------------------------------------------------------- */

/*
 * A program calls a procedure of a script and takes its result at once, the procedure running to its end inside the
 * call: the rules of the keys of an actor, the mind of a guard, a movement by a formula, the condition of a dialog, the
 * expression of a tile. Its words are numbers, and so is the result the program takes: a call takes no memory of the
 * heap, but for what the procedure itself makes. It runs as a light context does, on the working stack of the level
 * it is called at, and holds nothing of the interpreter after it returns:
 *
 *     proc gate_pick {mod variant} {expr {$mod / 4}}
 *
 *     dgx_tcl_proc_t   pick = dgx_tcl_proc_find(&tcl, &unit, "gate_pick", 9);
 *     dgx_tcl_number_t words[2] = {dgx_tcl_number_int(33), dgx_tcl_number_int(1)}, part;
 *     if (dgx_tcl_proc_call(&tcl, pick, NULL, words, 2, 1000, &part) == DGX_TCL_CALLED_NUMBER)
 *         draw_part(part.i); // 8
 *
 * The rules a call keeps:
 *
 * - It runs the procedure the dgx_tcl_proc_t names, the one of its module, as dgx_tcl_light_enter_proc() does, though
 *   another of its name may have been defined since; the procedures it calls by their names are found as any call
 *   finds them.
 * - The words go to the parameters of the procedure, an integer or a float each, as a call with as many words gives
 *   them; a parameter left out takes its default value, and args the words past the others, as a list: that one is
 *   memory of the heap. A call with too many or too few words is the error of Tcl, wrong # args.
 * - The commands it runs, and those of the procedures it calls, find @p owner in call->owner; after the call it is
 *   what it was.
 * - It does not pause nor wait, as it runs to its end: dgx_tcl_light_pause(), after ms, and a command that asks to be
 *   called again later, are Tcl errors there. tailcall and dgx_tcl_jump() run another procedure in its place, whose
 *   result is that of the call. A command may run a body in it.
 * - The result the program takes is a number when the value the procedure ended with is an integer or a float, or a
 *   text that reads as one, "1", or a list of one such element, as Tcl reads a number; any other, the empty string, a
 *   text or a longer list, it does not take. Either way the value goes, and the call holds nothing after it.
 * - An error that nothing catches, and the steps running out, end the call: the error function of the configuration
 *   is told, with the place and the chain of calls; an exception that leaves the procedure, break outside a loop, is
 *   at the line the text of the procedure begins on, as nothing called it.
 * - It may be called from the function of any command, of a light context, of a procedure called from C or of another
 *   script, and the function may call or resume another, up to dgx_tcl_config_t::light_depth of light contexts and
 *   calls one inside another; it is refused from the functions that run inside the interpreter (Tasks above).
 */

/** @brief How dgx_tcl_proc_call() ended. */
typedef enum
{
    DGX_TCL_CALLED_NUMBER, /**< the procedure ended with a number: *result */
    DGX_TCL_CALLED_DONE,   /**< it ended with a value that is no number of 32 bits, the empty string, a text, a longer list: *result is 0 */
    DGX_TCL_CALLED_FAILED, /**< an error ended it, or the call was refused; the error function was told */
    DGX_TCL_CALLED_SPENT,  /**< the steps ran out before it ended, which ended it; the error function was told */
} dgx_tcl_called_t;

/**
 * @brief Call a procedure with numbers for its words, and run it to its end, or until @p steps steps have run, steps
 * as dgx_tcl_step() counts them (the rules above). A procedure that ended with its last step has ended: the end of
 * the call, which takes its result, is no step, nor is the end of a light context.
 *
 * @param owner  What its commands find in call->owner; NULL for none.
 * @param words  The words, @p n of them; NULL for none.
 * @param result Where the number it ended with goes, 0 when it ended otherwise; NULL when it is not wanted.
 * @return How it ended. DGX_TCL_CALLED_FAILED, with the error function told why, also when the call is refused: for
 *         none or a procedure of no module loaded, for a float word that is no number, past the depth of
 *         dgx_tcl_config_t::light_depth, without memory for the working stack of its level, and from the functions that
 *         run inside the interpreter.
 */
dgx_tcl_called_t dgx_tcl_proc_call(dgx_tcl_t *tcl, dgx_tcl_proc_t proc, void *owner, const dgx_tcl_number_t *words, uint32_t n, uint32_t steps,
                                   dgx_tcl_number_t *result);

/**
 * @brief Call a method with numbers for its words for an object of class @p cls, @p owner, as dgx_tcl_proc_call() calls
 * a procedure: the method is one the class exports, by the name it has there (Classes below), and the methods it calls
 * by my are those of the class. Refused, DGX_TCL_CALLED_FAILED with the error function told why, besides as
 * dgx_tcl_proc_call() is, for no class or one of no module loaded, for a class whose objects the scripts make, and for a
 * procedure that is no method the class exports.
 */
dgx_tcl_called_t dgx_tcl_method_call(dgx_tcl_t *tcl, dgx_tcl_ooclass_t cls, dgx_tcl_proc_t method, void *owner, const dgx_tcl_number_t *words,
                                     uint32_t n, uint32_t steps, dgx_tcl_number_t *result);

/* ---- Classes ------------------------------------------------------------------------------------------------- */

/*
 * The classes of TclOO 8.6 a module defines, with oo::class create and oo::define at the top level of its files: what an
 * object of a class does, whose object is the owner of a light context or of a call from C, the structure of the
 * program that dgx_tcl_light_resume() and dgx_tcl_method_call() give, and whose class dgx_tcl_light_enter() and
 * dgx_tcl_method_call() name:
 *
 *     oo::class create kid {
 *         variable mod hp
 *         constructor {} {set hp 3}
 *         method run {} {frame 1 80; tailcall my rest}
 *         method rest {} {frame 0 80; tailcall my run}
 *     }
 *     oo::class create guard {
 *         superclass kid
 *         method rest {} {frame 5 120; tailcall my run}
 *     }
 *
 * - The classes are made with the module: nothing of them runs, a class and its base are of one module, in any files
 *   and in any order. A method is a procedure of the module no name defines; my calls a method of the class of the
 *   object, which a class below takes from its base unless it defines it again: run of a guard goes on in rest of
 *   guard. A method whose name begins with a lower case letter is exported, any other is not, and export and unexport
 *   change it, as in TclOO; only an exported method is entered from C.
 * - The variables a class declares are fields of the owner, seen by the methods of the class alone: a name the owner
 *   reads, a line field of the description of the set, read only; any other an int32_t in the owner, at
 *   dgx_tcl_owner_t::params, numbered from 0, those of the base first under the same numbers. The constructor gives
 *   their first values, which dgx_tclc -p tells, for the program that makes the objects: the interpreter writes none.
 * - dgx_tcl_class_find() and dgx_tcl_class_at() find a class, a method is the procedure dgx_tclc -p tells for its name
 *   in the class, as dgx_tcl_proc_at() gives it, and a light context keeps the class of its object
 *   (dgx_tcl_light_class()). A word of the kind method, {target method}, names a method of the class of the object, as
 *   my does, for dgx_tcl_jump().
 * - An interpreter has one owner, of the one set added with it. A module whose class declares more variables than
 *   dgx_tcl_owner_t::nparams, or reads a field the owner has not under the same number, is not loaded.
 * - A build of scripts of dgx_tcl_need() keeps what runs the classes only when a module of it has them, and what runs
 *   the fields of an owner only when a file of descriptions of it has a line owner or a module of it has classes with
 *   variables or reads fields; a build that keeps every core command, as with the compiler on the chip, keeps both.
 *   Another loads no such module: module refused: it has classes this firmware leaves out, or spoiled ones; module
 *   refused: it uses fields of an owner this firmware leaves out.
 *
 * A class whose objects a script makes, by new or create written as it is anywhere in the module, is one of objects,
 * with its base and all the classes below them, as TclOO has them: each object a command by its name, counter#1 that
 * new gives or the one of create, whose variables are values of Tcl the object keeps, with a constructor of any words
 * and a destructor that destroy runs. The program enters no method of such a class, with dgx_tcl_light_enter() or
 * dgx_tcl_method_call(), which refuse it; dgx_tcl_ref_remove() destroys an object by its name, without its destructor,
 * and dgx_tcl_deinit() lets every object left go so, the last made first. A class in C with a line constructor makes
 * objects too (Commands in C above, dgx_tcl_class_t::ctor). A build of scripts of dgx_tcl_need() keeps what runs the
 * objects only when a module of it makes them, or KEEP names a class in C with a constructor; another loads no such
 * module: module refused: it makes objects this firmware leaves out.
 */

/**
 * @brief The class of a name of a module, or none. A module built for release, without its tables of lines, keeps the
 * name of a class only when KEEP of dgx_tcl_need() names it; dgx_tcl_class_at() finds any by its number.
 */
dgx_tcl_ooclass_t dgx_tcl_class_find(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, const char *name, size_t len);

/** @brief Class @p number of a module, in the order dgx_tclc -p tells, each after its base; none past the last. */
dgx_tcl_ooclass_t dgx_tcl_class_at(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, uint32_t number);

/* ---- Values -------------------------------------------------------------------------------------------------- */

/*
 * A value given to a command, a word or an element of a list, is valid while its command runs; dgx_tcl_value_keep()
 * holds it longer, until dgx_tcl_value_release(). The calls that take call are made from the function of a command:
 * they report a value that is not what they read with the error Tcl gives and return DGX_TCL_ERROR, for the command to
 * return as it is. They leave the result as it was: the error waits in the call, and is the message of the command,
 * with its -errorcode, when the command returns DGX_TCL_ERROR having set nothing since; a result set or appended to,
 * an error of its own, or any other code returned, and it is gone. So a command may try a value one way and go on
 * another. dgx_tcl_value_ref() and the calls on variables made inside a command read the same way. A value they make,
 * the text of a number or a list made of a text, is the call's, valid until the entry of the command ends.
 */

/** @brief The number of the elements of a list; 0 for a value that is no list. */
size_t dgx_tcl_list_count(dgx_tcl_list_t list);
/** @brief Element @p i of a list, valid as long as the list; the empty string past its end. */
dgx_tcl_value_t dgx_tcl_list_item(dgx_tcl_list_t list, size_t i);
/** @brief Element @p i of a list read as an integer: a text that is no integer is the error `expected integer but got "x"`. */
dgx_tcl_status_t dgx_tcl_list_int(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t i, int32_t *value);
/** @brief Element @p i of a list read as an integer of 64 bits, as dgx_tcl_value_int64() reads a value. */
dgx_tcl_status_t dgx_tcl_list_int64(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t i, int64_t *value);
/** @brief Element @p i of a list read as a float, as dgx_tcl_list_int() reads an integer. */
dgx_tcl_status_t dgx_tcl_list_float(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t i, float *value);
/** @brief Element @p i of a list read as a boolean, as Tcl reads one: a number, true, no, on and the like. */
dgx_tcl_status_t dgx_tcl_list_bool(dgx_tcl_call_t *call, dgx_tcl_list_t list, size_t i, bool *value);
/** @brief A value read as an integer, as a word of the kind int is. */
dgx_tcl_status_t dgx_tcl_value_int(dgx_tcl_call_t *call, dgx_tcl_value_t v, int32_t *value);
/** @brief A value read as an integer of 64 bits, as a word of the kind int64 is: an int64_t, an int, or the text of either. */
dgx_tcl_status_t dgx_tcl_value_int64(dgx_tcl_call_t *call, dgx_tcl_value_t v, int64_t *value);
/** @brief A value read as a float, as a word of the kind float is. */
dgx_tcl_status_t dgx_tcl_value_float(dgx_tcl_call_t *call, dgx_tcl_value_t v, float *value);
/** @brief A value read as a boolean, as a word of the kind bool is. */
dgx_tcl_status_t dgx_tcl_value_bool(dgx_tcl_call_t *call, dgx_tcl_value_t v, bool *value);
/** @brief The text of a value, valid as long as the value, or, for a text made of a number or a list, until the entry ends. */
dgx_tcl_status_t dgx_tcl_value_str(dgx_tcl_call_t *call, dgx_tcl_value_t v, dgx_tcl_str_t *str);
/**
 * @brief A value read as bytes, as a word of the kind bytes is: those of a value of bytes, or of a text whose
 * characters are all below U+0080, where they lie, valid as long as the value; bytes made of any other value are the
 * call's, valid until the entry ends. A character above U+00FF is the error
 * `expected byte sequence but character 3 was 'Ā' (U+000100)`.
 */
dgx_tcl_status_t dgx_tcl_value_bytes(dgx_tcl_call_t *call, dgx_tcl_value_t v, dgx_tcl_bytes_t *bytes);

/**
 * @brief A value read as a list: a value that is a list already is read where it lies, and the list is valid as long
 * as the value; a list made of the text of the value is the call's, valid until the entry of the command ends. A text
 * that is no list is the error of Tcl, such as `unmatched open brace in list`.
 */
dgx_tcl_status_t dgx_tcl_value_list(dgx_tcl_call_t *call, dgx_tcl_value_t v, dgx_tcl_list_t *list);

/**
 * @brief The value of a key of a dictionary, or of a field of a structure, which is read as one: a key not there is
 * the error `key "x" not known in dictionary`, a value that is no dictionary the error of Tcl for one.
 */
dgx_tcl_status_t dgx_tcl_dict_get(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key, dgx_tcl_value_t *value);
/** @brief The value of a key read as an integer, as dgx_tcl_dict_get() and dgx_tcl_value_int() read them. */
dgx_tcl_status_t dgx_tcl_dict_int(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key, int32_t *value);
/** @brief The value of a key read as an integer of 64 bits, as dgx_tcl_dict_get() and dgx_tcl_value_int64() read them. */
dgx_tcl_status_t dgx_tcl_dict_int64(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key, int64_t *value);
/** @brief The value of a key read as a float, as dgx_tcl_dict_get() and dgx_tcl_value_float() read them. */
dgx_tcl_status_t dgx_tcl_dict_float(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key, float *value);
/** @brief Whether the key is there; false too for a value that is no dictionary, which sets no error. */
bool dgx_tcl_dict_exists(dgx_tcl_call_t *call, dgx_tcl_value_t dict, const char *key);

/**
 * @brief Hold a value past its command, a word or a value read: the value returned is valid until
 * dgx_tcl_value_release(). A body, a script and a callback are held by their member value. Called in the task of
 * the interpreter, as all its calls are.
 */
dgx_tcl_value_t dgx_tcl_value_keep(dgx_tcl_t *tcl, dgx_tcl_value_t v);

/**
 * @brief Let go of a value held, leaving the empty string in its place, so that letting it go twice does nothing. When
 * it was the last to refer to an object, the object is let go by its type.
 */
void dgx_tcl_value_release(dgx_tcl_t *tcl, dgx_tcl_value_t *v);

/* ---- Variables ----------------------------------------------------------------------------------------------- */

/*
 * A word of the kind var, read and written as Tcl's set reads and writes it. A command passes call->tcl: the variable
 * is found in the variables of its caller, a local or a global one or a field of a structure, and an error is set in
 * the call, as the calls above set theirs. dgx_tcl_var_keep() holds a global variable, or a field of one, past its
 * command: the program then reads and writes it with the same calls at any time, in the task of the interpreter, and
 * outside a command an error is only returned. A local variable cannot be held.
 *
 * A value read is valid until the entry of the command ends, whatever writes the variable meanwhile; outside a command,
 * until the function of the watch that read it returns, or else until the next dgx_tcl_step().
 */

/** @brief The value of a variable, with the errors of Tcl's set: `can't read "x": no such variable`. */
dgx_tcl_status_t dgx_tcl_var_get(dgx_tcl_t *tcl, dgx_tcl_var_t var, dgx_tcl_value_t *value);
/** @brief The value of a variable read as an integer. */
dgx_tcl_status_t dgx_tcl_var_int(dgx_tcl_t *tcl, dgx_tcl_var_t var, int32_t *value);
/** @brief The value of a variable read as an integer of 64 bits. */
dgx_tcl_status_t dgx_tcl_var_int64(dgx_tcl_t *tcl, dgx_tcl_var_t var, int64_t *value);
/** @brief The value of a variable read as a float. */
dgx_tcl_status_t dgx_tcl_var_float(dgx_tcl_t *tcl, dgx_tcl_var_t var, float *value);
/** @brief The value of a variable read as a boolean. */
dgx_tcl_status_t dgx_tcl_var_bool(dgx_tcl_t *tcl, dgx_tcl_var_t var, bool *value);
/** @brief The text of the value of a variable, valid as long as a value read. */
dgx_tcl_status_t dgx_tcl_var_str(dgx_tcl_t *tcl, dgx_tcl_var_t var, dgx_tcl_str_t *str);
/** @brief Write a variable, with the errors of Tcl's set; a watch of it is told, a linked one checks the value. */
dgx_tcl_status_t dgx_tcl_var_set(dgx_tcl_t *tcl, dgx_tcl_var_t var, dgx_tcl_value_t value);
/** @brief Write an integer to a variable. */
dgx_tcl_status_t dgx_tcl_var_set_int(dgx_tcl_t *tcl, dgx_tcl_var_t var, int32_t value);
/** @brief Write an int64_t to a variable. */
dgx_tcl_status_t dgx_tcl_var_set_int64(dgx_tcl_t *tcl, dgx_tcl_var_t var, int64_t value);
/** @brief Write a float to a variable. */
dgx_tcl_status_t dgx_tcl_var_set_float(dgx_tcl_t *tcl, dgx_tcl_var_t var, float value);
/** @brief Write a text to a variable: copied, unless its length is marked constant. */
dgx_tcl_status_t dgx_tcl_var_set_str(dgx_tcl_t *tcl, dgx_tcl_var_t var, const char *text, size_t len);

/**
 * @brief Hold the variable a command was given, a global one or a field of one, past the command.
 *
 * @return DGX_TCL_OK, the handle in *var then kept; or DGX_TCL_ERROR with the error set in the call, for a local
 *         variable among others.
 */
dgx_tcl_status_t dgx_tcl_var_keep(dgx_tcl_call_t *call, dgx_tcl_var_t *var);

/**
 * @brief Let go of a variable kept: its watch ends, and *var is left a handle of nothing, which letting go again leaves
 * as it is. Those still held when the interpreter ends go with it, and letting them go afterwards does nothing.
 */
void dgx_tcl_var_release(dgx_tcl_t *tcl, dgx_tcl_var_t *var);

/**
 * @brief The function of a watch: a script, or a command in C, has written the variable watched.
 *
 * @param tcl The interpreter, in whose task the function runs, right after the write.
 * @param var The variable kept, which the function may read and write; a write it makes does not call it again.
 * @param ctx The pointer given to dgx_tcl_watch().
 *
 * It may read and write variables and post events. It runs inside the interpreter, which it must not run, load or start
 * a module into, or end: dgx_tcl_step() returns -1 then, dgx_tcl_load() and dgx_tcl_start() DGX_TCL_ERROR, and
 * dgx_tcl_deinit() does nothing, each telling the error function of the configuration why; nor may it add or remove
 * the name of a reference.
 */
typedef void (*dgx_tcl_watch_func_t)(dgx_tcl_t *tcl, dgx_tcl_var_t var, void *ctx);

/**
 * @brief Watch a variable kept: fn is called after each write of it, by set, incr, append, lappend, the commands of
 * dict and of lists that write a variable, a variable that stands for it through global or upvar, a command in C, or
 * the program through dgx_tcl_var_set(). What the program writes itself in the memory of a linked variable is no write.
 * A field is written by a write of the field and by a write of the whole structure; a variable is written by a write
 * of any of its fields. unset is a write too, after which the variable reads as none.
 *
 * Writing a variable that no program watches costs a test of one bit. A variable kept has one watch: watching it again
 * replaces the function, and a NULL function ends the watch. A variable watched does not become a link through upvar
 * afterwards, which is the error Tcl gives for a variable with traces.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR for a variable that is not kept.
 */
dgx_tcl_status_t dgx_tcl_watch(dgx_tcl_t *tcl, dgx_tcl_var_t var, dgx_tcl_watch_func_t fn, void *ctx);

/* ---- References to objects ----------------------------------------------------------------------------------- */

/*
 * A library gives its objects to the scripts, a screen in memory, a sensor, a bus, as references: values whose text
 * is & and a name. A line type of a file of descriptions describes a type of them, and a word of that type comes to
 * the function of its command as the pointer to the object: a text that leads to no object of the type is the error
 * of Tcl, raised before the function is called, never a pointer to memory that holds something else.
 *
 * A reference a command makes with dgx_tcl_return_ref() has no name: its text is the type and the address of its
 * record in the memory of the interpreter, &vscreen.0x3ffb1234, and the interpreter holds the object while a value
 * refers to it, letting it go by the function of its type when the last one goes. A text kept as text after that may
 * lead to an object of the same type made later in the same place, as file5 does in Tcl after close. A reference with
 * a name, &back, holds its object until it is destroyed: a command makes one with dgx_tcl_return_named_ref() and
 * destroys it with dgx_tcl_ref_destroy(); the program lends an object of its own with dgx_tcl_ref_add() and takes it
 * back with dgx_tcl_ref_remove(). A name is & and parts of letters, digits and _ joined by dots, no part beginning
 * with 0x, which only the text of a reference without a name has. All the references of an interpreter share one set
 * of names, whatever their types. dgx_tcl_deinit() lets go of every object the interpreter holds, the last made first,
 * so that a bus made before a device on it outlives the device; an object that needs another one holds it itself, as
 * the interpreter does not know of it.
 *
 * The function of a type runs inside the interpreter, when the last value of a reference goes, at any command, or when
 * its object is destroyed, as the function of a watch does: it must not run, load, start or end the interpreter, nor
 * add or remove a name, which are refused, the error function told why. It may let go of values the program holds.
 *
 * An instance of a class (Commands in C above) is a reference whose name is its path, .status or .f.ok: a dot, then
 * parts of letters, digits and _ joined by dots; . alone is the root, which no script makes. A command makes one with
 * dgx_tcl_return_instance(), and holds the object until it is destroyed: a word of the type of its class takes the
 * path, dgx_tcl_value_ref() reads it, and dgx_tcl_ref_destroy() or dgx_tcl_ref_remove(tcl, ".f.ok") destroy it, the
 * program taking away so the instances under one it destroys. A call of the path after that is the error invalid
 * command name ".f.ok", and a path made again, of any class, is a new instance. dgx_tcl_return_named_ref() and
 * dgx_tcl_ref_add() take no path. An object a script makes, of a class in C with a constructor or of a class of a
 * module, is a reference with a name of letters, digits and _, or of its class, # and a number. Paths, objects and
 * names with & share the set of names without meeting.
 */

/** @brief A type of objects the scripts hold by reference. dgx_tclc -H makes one of each line type; a program may write its own. */
typedef struct dgx_tcl_type_t
{
    const char *name;              /**< "vscreen": letters, digits and _; the text of a reference without a name begins with it. */
    void (*release)(void *object); /**< Lets go of an object the interpreter held; NULL when there is nothing to do. */
    const struct dgxt_elements *elements; /**< Of the vectors of DGX itself, dgx_tcl_vector.h: what $v(3) reads; left out in any other. */
} dgx_tcl_type_t;

/* The record of a reference: its members are the interpreter's own. It is here for dgx_tcl_word_ref() below. */
struct dgxt_object
{
    uint32_t               refs;  /* the values that refer to it, and its name while it is among the names */
    uint32_t               made;  /* its number in the order the references of its interpreter were made; of a path not made yet, the call */
    uint8_t                flags; /* DGXT_OBJECT_* */
    const dgx_tcl_type_t  *type;
    void                  *ptr; /* the object; NULL once it is destroyed */
    struct dgx_tcl_t      *tcl;
    dgx_tcl_value_t        text; /* its name, or its text once made */
    const dgx_tcl_class_t *cls;  /* an instance: its class; NULL for a reference */
};

/**
 * @brief Make the result of a command a new reference without a name to an object, whose ownership the interpreter
 * takes: it holds the object from then on, and when no reference can be made, without memory, it lets the object go
 * by its type at once and sets the error. NULL is no object, and a type must be named by letters, digits and _: both
 * are errors.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR with the error set.
 */
dgx_tcl_status_t dgx_tcl_return_ref(dgx_tcl_call_t *call, const dgx_tcl_type_t *type, void *object);

/**
 * @brief The same with the name a script gave, as &back: the object is held until it is destroyed. A bad name, one
 * that another reference has, and no memory are errors, and the object is then let go by its type. A name marked
 * constant, DGX_TCL_LIT("&back"), is not copied.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR with the error set.
 */
dgx_tcl_status_t dgx_tcl_return_named_ref(dgx_tcl_call_t *call, const char *name, size_t len, const dgx_tcl_type_t *type, void *object);

/**
 * @brief Make the result of a command of a word DGX_TCL_NEW an instance of its class, at the path of that word, for an
 * object whose ownership the interpreter takes, as dgx_tcl_return_named_ref() takes it; the result is the path. The
 * executor has checked the path before the call: an instance is made only by this call, on any entry, once, and an
 * error the function returns after it leaves the instance made, so it is called last. NULL is no object, and a path
 * some instance took meanwhile is taken: each an error, and the object is then let go by its type. A command without
 * such a word, or that made its instance already, has none to make: an error too, which leaves the object to the
 * function. A call that left out a path that may be left out, {path {new label} {}}, makes
 * no instance either: this call then sets the empty result and returns DGX_TCL_OK, the object staying the function's,
 * so that the function is written the same way for both.
 *
 * A command that makes a box, whose body makes the widgets in it, {body body {}}, makes its instance first, then asks
 * for the body with dgx_tcl_run(); on its next entry its result is its path again, dgx_tcl_word_path() of its word,
 * as dgx_tcl_run() takes the result of the entry that asked. A body left out runs nothing.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR with the error set.
 */
dgx_tcl_status_t dgx_tcl_return_instance(dgx_tcl_call_t *call, void *object);

/**
 * @brief The object of a value read as a reference of a type, a name, a path or the text of one without a name, the
 * error of Tcl for one that leads to none, kept in the call as the reads of values keep theirs (Values above). The
 * object is held until the entry of the command ends.
 */
dgx_tcl_status_t dgx_tcl_value_ref(dgx_tcl_call_t *call, dgx_tcl_value_t value, const dgx_tcl_type_t *type, void **object);

/**
 * @brief Destroy the object a value refers to, of a type, or of any type when @p type is NULL: it is let go by its
 * type now, its name is free again, and the references still held lead nowhere. An object the program lent cannot be
 * destroyed by a script.
 *
 * @return DGX_TCL_OK, or DGX_TCL_ERROR with the error set.
 */
dgx_tcl_status_t dgx_tcl_ref_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t ref, const dgx_tcl_type_t *type);

/**
 * @brief Lend the scripts an object of the program under a name, as &screen. The interpreter never lets it go; it
 * leads nowhere after dgx_tcl_ref_remove() and after the interpreter ends.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR without memory, for a bad name, a name taken, no object, or a type not named by
 *         letters, digits and _, which the error function of the configuration is told of.
 */
dgx_tcl_status_t dgx_tcl_ref_add(dgx_tcl_t *tcl, const char *name, const dgx_tcl_type_t *type, void *object);

/**
 * @brief Take a name away: the references still held lead nowhere, and an object the scripts made is let go by its
 * type.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR for a name no reference has, which the error function is told of.
 */
dgx_tcl_status_t dgx_tcl_ref_remove(dgx_tcl_t *tcl, const char *name);

/* ---- Variables in the memory of the program ------------------------------------------------------------------ */

/*
 * A global variable of the scripts may live in a variable of the program, or in a structure of it, which dgx_tclc -H
 * describes from a line struct of a file of descriptions:
 *
 *     include app.h
 *     struct settings settings_t {volume int8} {brightness uint8} {name string 16}
 *
 * A script then reads and writes the memory itself, with no copy: $settings(volume) reads the int8_t, set
 * settings(brightness) 200 writes the uint8_t. A value that does not fit the field, 300 for a uint8, a text of 16
 * bytes or more, or one with a NUL in it, for a string 16, or a text that is no number for a number, is an error, and
 * the memory stays as it was. A string the program has filled with no NUL reads as its first 15 bytes, as many as a
 * write leaves. $settings is a structure with the values of the fields at the moment it is read, whose text is a
 * dictionary; setting settings to a structure of the same description, or to a dictionary of the same fields, writes
 * every field, all or none. The variable and its fields cannot be unset.
 *
 * The memory must stay where it is as long as the interpreter lives, and is read and written in the task of the
 * interpreter. A name that is a global variable with a value already, linked or not, is not linked: the program links
 * its variables before the scripts that use them run.
 */

/** @brief The kinds of the fields of a structure in C, as a file of descriptions names them. */
typedef enum
{
    DGX_TCL_FIELD_INT8,   /**< int8_t */
    DGX_TCL_FIELD_INT16,  /**< int16_t */
    DGX_TCL_FIELD_INT32,  /**< int32_t */
    DGX_TCL_FIELD_UINT8,  /**< uint8_t */
    DGX_TCL_FIELD_UINT16, /**< uint16_t */
    DGX_TCL_FIELD_UINT32, /**< uint32_t, read as the 32 bits of an integer, as a word of the kind uint32 is */
    DGX_TCL_FIELD_FLOAT,  /**< float */
    DGX_TCL_FIELD_BOOL,   /**< bool: written as Tcl reads a boolean, read as 0 or 1 */
    DGX_TCL_FIELD_STRING, /**< char[size]: up to size - 1 bytes of text and a NUL */
    DGX_TCL_FIELD_INT64,  /**< int64_t, read as an int64_t of the script; a chip reads and writes it in two halves */
    DGX_TCL_FIELD_KINDS
} dgx_tcl_field_kind_t;

/** @brief A field of a structure in C. The tables are made by dgx_tclc -H and lie in flash. */
typedef struct
{
    const char *name;   /**< As scripts name it, and the member of the structure in C. */
    uint32_t    offset; /**< offsetof() the member. */
    uint16_t    size;   /**< Its bytes: the n of a string n. */
    uint8_t     kind;   /**< dgx_tcl_field_kind_t */
} dgx_tcl_field_t;

/** @brief A structure in C: the table dgx_tclc -H makes, named by the name of the variable, settings_desc. */
typedef struct
{
    const char            *name; /**< The variable the description names. */
    const dgx_tcl_field_t *fields;
    uint16_t               count;
} dgx_tcl_struct_t;

/**
 * @brief What dgx_tcl_link_struct() calls after a write through the interpreter has changed a field of the memory.
 *
 * @param ctx   The pointer given to dgx_tcl_link_struct().
 * @param field The number of the field in its description, from the enum dgx_tclc -H makes: SETTINGS_FIELD_VOLUME.
 *
 * It is called once for each field whose bytes the write has changed, in the task of the interpreter, and inside it,
 * as the function of a watch is: it must not run, load, start or end the interpreter either, nor add or remove the
 * name of a reference.
 */
typedef void (*dgx_tcl_changed_func_t)(void *ctx, int field);

/**
 * @brief Make the global variable name of the scripts live in a structure of the program.
 *
 * @param memory  The structure.
 * @param desc    Its description, made by dgx_tclc -H; it must stay where it is.
 * @param changed Called after a field changes; NULL for none.
 * @param ctx     Passed to @p changed.
 * @return DGX_TCL_OK; DGX_TCL_ERROR without memory, for a bad name, or for a name taken already, which the error
 *         function of the configuration is told of.
 */
dgx_tcl_status_t dgx_tcl_link_struct(dgx_tcl_t *tcl, const char *name, void *memory, const dgx_tcl_struct_t *desc, dgx_tcl_changed_func_t changed,
                                     void *ctx);

/**
 * @brief Make a structure the result of a command, as dgx_tcl_return_int() makes an integer: a structure of the script
 * with the values the fields of @p memory hold now, which has nothing to do with that memory afterwards.
 *
 * @param memory The structure in C, on the stack of the command too.
 * @param desc   Its description, made by dgx_tclc -H or written by hand; it must stay where it is.
 * @return DGX_TCL_OK, or DGX_TCL_ERROR with the error out of memory set.
 */
dgx_tcl_status_t dgx_tcl_return_struct(dgx_tcl_call_t *call, const void *memory, const dgx_tcl_struct_t *desc);

/** @brief What the function before a write of a variable in the memory of the program decides. */
typedef enum
{
    DGX_TCL_WRITE_IT,     /**< the field is written */
    DGX_TCL_WRITE_SKIP,   /**< it is left as it is, and the script goes on as though it had been written */
    DGX_TCL_WRITE_REFUSE, /**< the write is the error `can't set "name(field)": the program refuses the value` */
} dgx_tcl_write_t;

/**
 * @brief The value a write through the interpreter gives a field of the memory of the program, converted as the field
 * takes it, which dgx_tcl_link_before() shows the function before the write.
 */
typedef struct
{
    dgx_tcl_number_t number; /**< A field of a number: the integer, 0 or 1 for a bool, the 32 bits of a uint32; or the float. */
    const char      *text;   /**< A string field: its text, @p len bytes and no NUL among them; NULL for a field of a number. */
    size_t           len;    /**< The bytes of @p text. */
    int64_t          int64;  /**< An int64 field: the integer, @p number being 0. */
} dgx_tcl_field_value_t;

/**
 * @brief What dgx_tcl_link_before() calls before a write through the interpreter changes a field of the memory: the
 * value fits the field, and the function decides whether it is written.
 *
 * @param ctx   The pointer given to dgx_tcl_link_struct(), NULL for the other links.
 * @param owner The owner of the light context or of the call from C that writes, NULL for any other script: a game
 *              that rehearses the steps of an actor refuses its writes, or skips them.
 * @param field The number of the field in its description, -1 for a variable of one value.
 * @param value The value to be written, valid during the call.
 *
 * It runs inside the interpreter, as the function of a watch does, under the same rules. A write it makes itself, of
 * this variable or another, is not asked of it again: it is written as it is. A write of the whole structure checks
 * every field first, and asks of none when one does not fit or a field is missing; then it asks for each field, and
 * writes none when any is refused.
 */
typedef dgx_tcl_write_t (*dgx_tcl_before_func_t)(void *ctx, void *owner, int field, const dgx_tcl_field_value_t *value);

/**
 * @brief Give the variable @p name, linked to the memory of the program, a function called before each write; NULL
 * takes it away.
 *
 * @return DGX_TCL_OK; DGX_TCL_ERROR for a name that is no variable linked so, which the error function is told of.
 */
dgx_tcl_status_t dgx_tcl_link_before(dgx_tcl_t *tcl, const char *name, dgx_tcl_before_func_t before);

/** @brief Make the global variable name live in an int32_t of the program; returns as dgx_tcl_link_struct() does. */
dgx_tcl_status_t dgx_tcl_link_int(dgx_tcl_t *tcl, const char *name, int32_t *memory);
/**
 * @brief Make the global variable name live in an int64_t of the program; returns as dgx_tcl_link_struct() does.
 *
 * A chip reads and writes 64 bits in two halves: a task or an interrupt that writes the memory while a script reads it
 * may give the script a half of each value.
 */
dgx_tcl_status_t dgx_tcl_link_int64(dgx_tcl_t *tcl, const char *name, int64_t *memory);
/** @brief Make the global variable name live in a float of the program; returns as dgx_tcl_link_struct() does. */
dgx_tcl_status_t dgx_tcl_link_float(dgx_tcl_t *tcl, const char *name, float *memory);
/** @brief Make the global variable name live in a bool of the program; returns as dgx_tcl_link_struct() does. */
dgx_tcl_status_t dgx_tcl_link_bool(dgx_tcl_t *tcl, const char *name, bool *memory);
/**
 * @brief Make the global variable name live in a char array of @p size bytes, 1 to 65535, which holds up to size - 1
 * bytes of text and a NUL; returns as dgx_tcl_link_struct() does.
 */
dgx_tcl_status_t dgx_tcl_link_str(dgx_tcl_t *tcl, const char *name, char *memory, size_t size);

/* ---- Words, for the adapters dgx_tclc -H makes ------------------------------------------------------------- */

/*
 * An adapter reads each word the executor laid out by the kind its description gives, and passes it to the function
 * of the command. These calls are for the adapters made, and for one written by hand, not for a program.
 */

/** @brief A word of the kind int. */
static inline int32_t dgx_tcl_word_int(const dgx_tcl_value_t *w)
{
    return w->i;
}

/** @brief A word of the kind int64. */
int64_t dgx_tcl_word_int64(const dgx_tcl_value_t *w);

/** @brief A word of the kind float. */
static inline float dgx_tcl_word_float(const dgx_tcl_value_t *w)
{
    return w->f;
}

/** @brief A word of the kind bool, and a flag. */
static inline bool dgx_tcl_word_bool(const dgx_tcl_value_t *w)
{
    return w->i != 0;
}

/** @brief A word of the kind uint32. */
static inline uint32_t dgx_tcl_word_uint32(const dgx_tcl_value_t *w)
{
    return (uint32_t)w->i;
}

/** @brief A word of the kind enum: the number of the word in its list. */
static inline int dgx_tcl_word_enum(const dgx_tcl_value_t *w)
{
    return w->i;
}

/** @brief A word of the kind any: its text. */
dgx_tcl_str_t dgx_tcl_word_str(const dgx_tcl_value_t *w);
/** @brief A word of the kind bytes. */
dgx_tcl_bytes_t dgx_tcl_word_bytes(const dgx_tcl_value_t *w);
/** @brief A word of the kind new: the path of the instance to make. */
dgx_tcl_str_t dgx_tcl_word_path(const dgx_tcl_value_t *w);
/** @brief A word of the kind var, which the call it was given to finds in the variables of its caller. */
dgx_tcl_var_t dgx_tcl_word_var(const dgx_tcl_call_t *call, const dgx_tcl_value_t *w);

/** @brief A word of the kind list or args. */
static inline dgx_tcl_list_t dgx_tcl_word_list(const dgx_tcl_value_t *w)
{
    dgx_tcl_list_t l = {*w};
    return l;
}

/** @brief The words left over as integers, a word of the kind args with DGX_TCL_WORD_INTS. */
dgx_tcl_ints_t dgx_tcl_word_ints(const dgx_tcl_value_t *w);

/** @brief A word of the kind body. */
static inline dgx_tcl_body_t dgx_tcl_word_body(const dgx_tcl_value_t *w)
{
    dgx_tcl_body_t b = {*w};
    return b;
}

/** @brief A word of the kind expr. */
static inline dgx_tcl_expr_t dgx_tcl_word_expr(const dgx_tcl_value_t *w)
{
    dgx_tcl_expr_t e = {*w};
    return e;
}

/** @brief A word of the kind script. */
static inline dgx_tcl_script_t dgx_tcl_word_script(const dgx_tcl_value_t *w)
{
    dgx_tcl_script_t s = {*w};
    return s;
}

/** @brief A word of the kind callback. */
static inline dgx_tcl_callback_t dgx_tcl_word_callback(const dgx_tcl_value_t *w)
{
    dgx_tcl_callback_t c = {*w};
    return c;
}

/** @brief A word of the kind value. */
static inline dgx_tcl_value_t dgx_tcl_word_value(const dgx_tcl_value_t *w)
{
    return *w;
}

/**
 * @brief A word of the kind proc: the procedure in *proc, none when it may be left out and is, or given as the empty
 * string. The name is found as a call of it finds it when the command runs, among the procedures defined then, so a
 * procedure defined again is the one found; a name written in the script was checked when it was compiled. A name that
 * no procedure has is the error `"x" isn't a procedure`, set in the call, for the adapter to return DGX_TCL_ERROR before
 * it calls the function of the command; on the entry that cancels the command the adapter calls the function anyway,
 * with none.
 */
dgx_tcl_status_t dgx_tcl_word_proc(dgx_tcl_call_t *call, const dgx_tcl_value_t *w, dgx_tcl_proc_t *proc);

/**
 * @brief The object of a word of a reference, and of a word of the kind self: NULL for one that may be left out and is
 * left out, or given as the empty string, and on a later entry of a command whose instance was destroyed meanwhile.
 */
static inline void *dgx_tcl_word_ref(const dgx_tcl_value_t *w)
{
    return w->ref ? w->ref->ptr : NULL;
}

/** @brief In the @p from of dgx_tcl_call_old(), a word the old description does not have. */
#define DGX_TCL_WORD_ADDED 255u

/**
 * @brief Call a command with the words laid out by an old description of it, for a module compiled with that one: what an
 * adapter dgx_tclc -H makes with -O does.
 *
 * Each word of the description now goes to its place: an int where it is a float now is made one, a word of an enum gets
 * the number it has now, and a word the old description does not have gets its value of its own. In the word of the kind
 * given an option the old description has counts as given when its value differs from its default there, unless the old
 * one has a word given too.
 *
 * @param words The words, laid out by @p old.
 * @param old   The words of the old description.
 * @param nold  Their number.
 * @param now   The command as it is described now.
 * @param from  For each word of @p now its number in @p old, or DGX_TCL_WORD_ADDED.
 * @param laid  Room for the words of @p now.
 * @return What the adapter of @p now returns.
 */
dgx_tcl_status_t dgx_tcl_call_old(dgx_tcl_call_t *call, const dgx_tcl_value_t *words, const dgx_tcl_word_t *old, uint32_t nold,
                                  const dgx_tcl_command_t *now, const uint8_t *from, dgx_tcl_value_t *laid);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

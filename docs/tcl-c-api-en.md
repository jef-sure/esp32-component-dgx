# Tcl C API

[Русская версия](tcl-c-api-ru.md)

*For: a C programmer who runs Tcl scripts in a firmware, or in a program
on the computer, and adds commands of their own. The language itself is in
the [Tcl reference](tcl-reference-en.md); a first firmware is in
[Getting started](tcl-start-en.md).*

## Contents

- [Overview](#overview)
- [The interpreter](#the-interpreter)
- [Modules](#modules)
- [Running scripts](#running-scripts)
- [Commands in C](#commands-in-c)
- [Values in C](#values-in-c)
- [Pauses and bodies](#pauses-and-bodies)
- [Events of a set](#events-of-a-set)
- [Watching a variable](#watching-a-variable)
- [Structures in C](#structures-in-c)
- [References to objects](#references-to-objects)
- [Instances](#instances)
- [Linked variables](#linked-variables)
- [Light contexts](#light-contexts)
- [Procedures called from C](#procedures-called-from-c)
- [Classes and objects from C](#classes-and-objects-from-c)
- [Classes in C](#classes-in-c)
- [The compiler on the chip](#the-compiler-on-the-chip)
- [Tools on the computer](#tools-on-the-computer)
- [Library functions](#library-functions)
- [The gpio, dgx, romfs and vector sets](#the-gpio-dgx-romfs-and-vector-sets)
- [An extension](#an-extension)
- [A whole example](#a-whole-example)

## Overview

The Tcl interpreter is part of the DGX component. A program uses two
headers:

- `include/dgx_tcl.h`: the interpreter, modules, the compiler on the chip,
  running scripts, events, linked variables, light contexts, procedures
  and methods called from C, and everything a command written in C needs.
  It builds on a chip and on the computer.
- `include/dgx_tcl_freertos.h`: the parts that need FreeRTOS and are built
  only with ESP-IDF: the ready-made configuration, the ready-made event
  queue, the ring of messages from other tasks, `dgx_tcl_step_wait()` and
  `dgx_tcl_console_step()`.

The command sets of DGX have headers of their own, `dgx_tcl_gpio.h`,
`dgx_tcl_draw.h`, `dgx_tcl_romfs.h` and `dgx_tcl_vector.h`; see
[The gpio, dgx, romfs and vector sets](#the-gpio-dgx-romfs-and-vector-sets).

The interpreter is off by default. `DGX_ENABLE_TCL`, "Enable the Tcl
interpreter" in the DGX menu of `menuconfig`, turns it on, as does
`CONFIG_DGX_ENABLE_TCL=y` in `sdkconfig.defaults`.

### How a program runs scripts

Scripts are compiled to bytecode when the firmware is built. The compiler
turns `.tcl` files into a module, a `.dgxt` file, which is embedded in the
firmware and runs where it lies in flash. RAM holds only what the scripts
create while they run: variables, strings, lists. With `DGX_TCL_COMPILER`
the firmware also compiles text that arrives while it runs; see
[The compiler on the chip](#the-compiler-on-the-chip).

The interpreter has no task, no clock and no locks of its own. A program:

1. sets it up with `dgx_tcl_init()`, giving it memory and the functions
   that receive the output and the errors of the scripts;
2. adds what the scripts may use besides the built-in commands: command
   sets written in C, its own variables and structures, references to its
   objects;
3. loads modules with `dgx_tcl_load()` and starts their scripts with
   `dgx_tcl_start()`;
4. calls `dgx_tcl_step()` in the loop of its task, giving it the time.

A script that runs is a context: the top-level script of a module, the
script of `after` when its time comes, the handler of an event.
`dgx_tcl_step()` runs the contexts that are ready until each of them
pauses or ends. A script that waits for a time or an event pauses only
itself, and the task goes on with its own work.

A firmware that runs one module, with
[the ready-made configuration](#the-ready-made-configuration-dgx_tcl_config_default);
[Getting started](tcl-start-en.md#what-mainc-does) explains each line:

```c
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024);
    static dgx_tcl_t        tcl;
    static dgx_tcl_unit_t   hello;

    const dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    if (dgx_tcl_load(&tcl, dgx_asset_hello, dgx_asset_hello_size, &hello) != DGX_TCL_OK) return;
    if (dgx_tcl_start(&tcl, &hello, 0) != DGX_TCL_OK) return;
    for (;;)
        dgx_tcl_step_wait(&tcl, 1000, -1);
}
```

A program on the computer, with commands, a structure, a reference and
events of its own and a made-up clock, is
[examples/tcl_host/thermostat.c](../examples/tcl_host/thermostat.c).

### Tasks

All calls for one interpreter come from one task, the one that calls
`dgx_tcl_step()`. There are two exceptions:

- `dgx_tcl_post_from_isr()` may be called from an interrupt or from any
  task; the event goes through a queue.
- `dgx_tcl_method_post()` may be called from any task; the message goes
  through a ring.

The functions a program gives the interpreter run inside it, in its task:
the output and error functions of the configuration, the functions that
watch variables, that learn of changed fields, and that release objects.
From them the interpreter refuses the calls that would run, load, start or
end it, or add or remove the name of a reference: `dgx_tcl_step()`,
`dgx_tcl_light_resume()`, `dgx_tcl_proc_call()`, `dgx_tcl_method_call()`,
`dgx_tcl_light_enter()`, `dgx_tcl_light_enter_proc()`,
`dgx_tcl_light_check()`, `dgx_tcl_load()`, `dgx_tcl_compile()`,
`dgx_tcl_start()`, `dgx_tcl_method_start()`, `dgx_tcl_deinit()`,
`dgx_tcl_ref_add()`, `dgx_tcl_ref_remove()`, and the console calls
`dgx_tcl_console_line()`, `dgx_tcl_console_cancel()` and
`dgx_tcl_console_deinit()`. The function of a command written in C may not
call `dgx_tcl_step()`, `dgx_tcl_deinit()` or those console calls either. A
refused call returns -1 from `dgx_tcl_step()`, `DGX_TCL_ERROR` from most
others, or does nothing, and the error function is told why:

```
dgx_tcl_step() refused: called from the function of a command
dgx_tcl_load() refused: called from the output or the error function
```

The whole state of an interpreter is in its `dgx_tcl_t`, so a program may
run several of them.

### Size

The firmware keeps the commands its scripts call, and the rest of the
interpreter whole: the executor, which runs every instruction, and the
check of a module. A program that calls every function of `dgx_tcl.h` and
`dgx_tcl_freertos.h` is 26 to 38 KB larger than one that loads a module and
runs it with every command.

Flash that `DGX_ENABLE_TCL` adds to three programs, in KB, built with
ESP-IDF 6.1 optimized for size (`CONFIG_COMPILER_OPTIMIZATION_SIZE`,
`-Os`) and for speed (`CONFIG_COMPILER_OPTIMIZATION_PERF`, `-O2`); each
is the program of [test/tcl_firmware](../test/tcl_firmware), the size
of its firmware less that of a program built the same way which does the
same without Tcl: writes to `stdout`, logs, reads the timer and waits.

| Chip | `-Os`, a script | `-Os`, every command | `-Os`, every function | `-O2`, a script | `-O2`, every command | `-O2`, every function |
| --- | --- | --- | --- | --- | --- | --- |
| ESP32 | 129 | 327 | 354 | 157 | 380 | 412 |
| ESP32-S3 | 130 | 326 | 352 | 145 | 378 | 409 |
| ESP32-P4 | 151 | 370 | 402 | 164 | 417 | 455 |

On an ESP32 a firmware not built with `-Os` holds the executor's table of
instructions 16 times, see
[Speed and the instruction cache](#speed-and-the-instruction-cache). They
come on top of the figures of its row for `-O2`, 15 KB.

- "A script" runs a module compiled with the firmware. The module calls
  `puts`, two commands of an extension, the command that makes an instance
  of a class of it and one subcommand of that class, and the firmware
  keeps only those; see [Modules](#modules).
- "Every command" is the same program with `KEEP ALL` in its need: the
  firmware keeps every command, the built-in ones, those of the extension
  and the sets `gpio`, `dgx` and `romfs` with the functions of DGX they
  call, as a build without needs keeps them.
- "Every function" is the program "every command" that also calls every
  function of the two headers, but those of
  [the compiler on the chip](#the-compiler-on-the-chip).

What makes up the figures:

- The commands are more than half of it: with every command kept, the
  program "a script" is 198 KB larger on an ESP32 with `-Os`, 196 KB on an
  ESP32-S3 and 219 KB on an ESP32-P4, and 223 to 253 KB larger with `-O2`.
  Some 85 KB of it on an ESP32 with `-Os` are the sets `dgx` and `romfs`
  with the drawing, the charts, the pictures and the fonts they call.
- About 11 KB are functions of the C library, mostly the float functions
  that `expr` calls, `powf`, `sinf` and others. Message texts and command
  names take about 10 KB in the program "a script", 20 KB with every
  command kept. A firmware that already has those functions pays less.
- [`DGX_TCL_PAGES`](#memory) adds 1.3 KB with `-Os` and 2 KB with `-O2`.
- [`DGX_TCL_RELEASE`](#debug-and-release) leaves the line tables out of the
  modules, 7 to 30 % of their size, and adds no code.
- [`DGX_TCL_IN_IRAM`](#code-in-iram) moves the code that runs the scripts
  from flash to internal RAM, 34 to 40 KB with `-Os` and 41 to 48 KB with
  `-O2` on an ESP32.
- [The compiler on the chip](#the-compiler-on-the-chip),
  `DGX_TCL_COMPILER`, adds 110 KB on an ESP32 with `-Os` to a firmware that
  keeps every command. In a firmware that compiles its scripts at build
  time it also keeps every built-in command; see
  [What it costs](#what-it-costs).
- The [`gpio` commands](#the-gpio-dgx-romfs-and-vector-sets), in a
  firmware whose scripts call them, take 1.4 KB of flash, 134 bytes of IRAM
  for their interrupt handler, and 128 bytes of RAM on an ESP32 with
  `-Os`, besides the functions of the ESP-IDF GPIO driver they call.
- The [`vector` commands](#the-vector-set) take 25 KB of flash on an ESP32
  with `-Os`, all ten of them; 17 KB of that is `vector for` and
  `vector reduce`. On an ESP32-S3, an ESP32-P4 and an ESP32-S31 these two take
  9 KB more for the [vector instructions](tcl-reference-en.md#vector-for) of the
  chip. For calls that repeat they keep up to 4 KB of RAM in an interpreter.
- The [`dgx` commands](#the-gpio-dgx-romfs-and-vector-sets) take 1.8 KB of flash on
  an ESP32 with `-Os` in a firmware whose scripts call one of them, `dgx
  line`, and 16 KB with thirty-five; the screens in memory add 4 bytes
  of RAM. The commands `dgx display` take 1.4 KB more. The five
  commands of pictures, `dgx image`, take 2.3 KB more, besides the functions
  of DGX that read the files and draw the pictures.
  The commands of charts take 8.3 KB, besides the 8.4 KB of the charts of
  DGX they call. The four commands `dgx writing` take 2.8 KB, besides the
  handwriting of DGX, `dgx stroke` 2.1 KB, `dgx morph` 4.5 KB, besides its morphs, and `dgx glow`
  4 KB with the glow of DGX. `dgx overlay` takes 3.5 KB with the layer of
  DGX, and `dgx jpeg` 1.4 KB, besides the 26 KB of the decoder. `dgx qr`
  takes 9 KB with the encoder of QR codes. A
  command's frame of the stack is at most 352 bytes, 496
  for `dgx quad`, 560 for `dgx vscreen copy` with `-mask` and 768 for `dgx chart pie`. The DGX functions they call cost the same as when
  called from C. A command keeps every function its options may call: `dgx
  line` brings the strokes of a pen and the shapes of DGX for `-width` and
  paint, 19 KB more, though its script gives neither.
- [Byte strings](#bytes-from-c) take 1.6 KB of flash on an ESP32 with
  `-Os` in every firmware: their kind of value, words of the kind
  `bytes`, `append` and `puts` of bytes. `binary`, in a firmware whose
  scripts call it, takes 9 KB more.

RAM and IRAM:

- The interpreter has two static variables, 4 bytes each: the counters
  that number the variables a program holds, `dgx_tcl_var_keep()`, and
  the traces of `trace add`. A firmware keeps each only with the code
  that uses it.
- The program keeps its `dgx_tcl_t`, 344 bytes on a chip, wherever it
  likes.
- In IRAM the interpreter takes 70 bytes on an ESP32 or an ESP32-S3 and
  86 on an ESP32-P4: the function with which an interrupt puts an event in
  the ready-made queue. It brings in the FreeRTOS function that sends to a
  queue from an interrupt, 0.25 KB of IRAM, if the firmware does not
  already have it.

### Speed and the instruction cache

On the ESP32-S3 and the ESP32-P4 the code that every step of a script
runs lies in flash in one piece with the hot code of drawing: the
executor's loop, calls of commands and procedures, the pause and
resumption of a light context, releasing values, small memory pieces. Its
cache lines then spread evenly over the sets of the instruction cache,
instead of colliding wherever the linker would have put them. On an
ESP32-P4 the steps of actors are 4 % faster with it. On the ESP32 that
piece is left to drawing: its cache has two ways in each set, and the
interpreter's code would push the drawing code out. There only the
executor's loop and the functions it calls most lie together, in a piece
of their own of about 21 KB, so that they do not push each other out: the
instructions scripts seldom run lie at its end. The executor's table of
instructions, 1 KB, is in the firmware 16 times, one after another, and the
executor reads the one that shares its cache sets with code run less often.
So the time of a script depends less on what else the firmware holds. The
tables take 16 KB of flash; a firmware built with `-Os` has one.

The ESP32-S3 has a 16 KB instruction cache by default. A step of an actor
uses 4.5 to 6.6 KB of cache lines, and a script that does a lot of work with
strings and lists about 15 KB. This code is spread over dozens of
functions, so with 16 KB it depends on the layout whether it fits. On an
ESP32-S3-Zero (240 MHz, ESP-IDF 5.5.4, `-O2`) with a 32 KB cache such
scripts ran 30 to 45 % faster, and single operations 1.5 % faster.
`CONFIG_ESP32S3_INSTRUCTION_CACHE_32KB` selects the 32 KB cache, which
takes 16 KB of RAM. A program that both draws and runs scripts needs it
even more: the piece of drawing code alone takes about 12 KB.

## The interpreter

### Setting up: dgx_tcl_init

```c
dgx_tcl_status_t dgx_tcl_init(dgx_tcl_t *tcl, const dgx_tcl_config_t *config);
```

Sets up an interpreter in the storage the program gives, static or its
own, and keeps a copy of the configuration. In a build that compiles
scripts with `dgx_tcl_need()`, it also adds the command sets whose
commands the scripts call, each by the function its `INIT` names or with
no `ctx`; see
[Commands in C](#commands-in-c). Otherwise it takes no
memory yet.

Returns `DGX_TCL_OK`, or `DGX_TCL_ERROR` when such a set cannot be added;
the error function is told why, and the interpreter is ended.

```c
static dgx_tcl_t        tcl;
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(48 * 1024);
static dgx_tcl_queue_t  events;

static void tcl_output(void *arg, const char *text, size_t len)
{
    fwrite(text, 1, len, stdout);
}

static void tcl_failed(void *arg, const char *message, const char *file, int line, const char *info)
{
    ESP_LOGE("tcl", "%s:%d: %s", file, line, info);
}

dgx_tcl_queue_init(&events, 32);
const dgx_tcl_config_t config = {
    .memory      = &memory,
    .queue       = &events,
    .stack_cells = 128,
    .uptime_us   = esp_timer_get_time,
    .output      = tcl_output,
    .error       = tcl_failed,
};
dgx_tcl_init(&tcl, &config);
```

### The configuration

`dgx_tcl_config_t` has these members; a member left 0 or `NULL` takes the
default.

| Member | What it is | Default |
| --- | --- | --- |
| `memory` | where the memory comes from, see [Memory](#memory); it must live as long as the interpreter | required |
| `queue` | where events from interrupts and other tasks wait, see [Events](#events) | none |
| `stack_cells` | the stack of every script that `after` and event handlers start, and of a module started with a size of 0, in cells of 8 bytes on a chip; at most `DGX_TCL_STACK_MAX`, 65535 | 256 |
| `uptime_us` | the time since the start in microseconds, which `uptime` reads and by which a step tells the time that passes in it, see [dgx_tcl_step](#dgx_tcl_step): `esp_timer_get_time()` on a chip, a made-up time in tests | none |
| `output` | receives the text of `puts` | the text is dropped |
| `error` | receives the errors that no script caught, and the reasons for refused calls | they are dropped |
| `arg` | passed to `output` and `error` | `NULL` |
| `light_cells` | the working stack of light contexts and of procedures called from C, in cells, see [Light contexts](#light-contexts) | 64 |
| `light_depth` | how many light contexts and calls from C may run one inside another | 4 |
| `ring` | where the messages of `dgx_tcl_method_post()` wait, see [Messages from other tasks](#messages-from-other-tasks) | none |

Without `uptime_us`, `uptime` gives the time of the last `dgx_tcl_step()`,
and the time stands still while a step runs. The same clock seeds
`rand()`. A chip starts its program at nearly the same moment every time,
so the seeds differ little: numbers that must differ between runs need
`srand()` with a value from a hardware source.

The 64 cells of `light_cells`, 512 bytes on a chip, hold the procedure of
an actor of a few dozen commands together with a few short procedures it
calls. Each level of `light_depth` gets its own working stack, made the
first time something runs at that level.

### The ready-made configuration: dgx_tcl_config_default

```c
#include "dgx_tcl_freertos.h"

dgx_tcl_config_t dgx_tcl_config_default(dgx_tcl_memory_t *memory);
```

Returns the configuration most firmware on a chip gives:

- `memory` is the record given;
- `uptime_us` is `esp_timer_get_time()`;
- `output` writes the text of `puts` to the standard output, the serial
  port that `idf.py monitor` opens;
- `error` writes an error that no script caught to the log with
  `ESP_LOGE()` and the tag `tcl`, as `file:line:` followed by `info`, the
  message with the chain of calls; the reason for a refused call, whose
  file is `""`, goes alone;
- the other members are 0 or `NULL` and take their defaults: a stack of
  256 cells, no queue of events, no ring of messages.

The configuration is returned by value. The program changes in it what it
needs otherwise, then gives it to `dgx_tcl_init()`, which keeps a copy:

```c
static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024);
static dgx_tcl_queue_t  events;
static dgx_tcl_t        tcl;

ESP_ERROR_CHECK(gpio_install_isr_service(0)); /* for gpio wait and gpio on */
dgx_tcl_queue_init(&events, 16);
dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
config.queue            = &events;
dgx_tcl_init(&tcl, &config);
```

The queue of events, the ring of messages and the GPIO interrupt service
are left to the program. How many events may wait, how much room the
messages from other tasks get, and the flags of
`gpio_install_isr_service()`, which serves the whole chip, are its
decisions, and a firmware without events needs none of them.

The memory is a record of the program, and the configuration points to
it, so it must live as long as the interpreter: a static one, as above.
A function that took only a limit would have to keep the record itself,
one for every interpreter in the firmware. A macro that wrote the record
in place, `&(dgx_tcl_memory_t)DGX_TCL_MEMORY_HEAP(...)`, would give one
that ends with the block it is written in, while the interpreter goes on
using it.

### Memory

The interpreter takes and returns memory all the time: strings, lists,
dictionaries, structures, the stacks of contexts, tables of names. It gets
it through two functions the program gives in a `dgx_tcl_memory_t`,
together with an upper bound in bytes. Nothing is reserved in advance.

```c
typedef struct dgx_tcl_memory_t
{
    dgx_tcl_alloc_func_t alloc; /* void *alloc(void *arg, size_t size) */
    dgx_tcl_free_func_t  free;  /* void free(void *arg, void *ptr, size_t size) */
    void                *arg;   /* passed to alloc and free */
    size_t               limit; /* the most bytes held at once; 0 for no limit */
    size_t               used;  /* bytes held now, kept by the interpreter */
    size_t               peak;  /* the most bytes held at once so far, kept by the interpreter */
    void                *pages; /* the interpreter's own */
} dgx_tcl_memory_t;
```

The program fills in the first four members, and the record must live as
long as the interpreter. DGX has two ready-made allocators:

```c
/* the common heap, at most 48 KB: malloc() on a computer, heap_caps_malloc() on a chip */
dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(48 * 1024);

/* the common heap in PSRAM, at most 256 KB */
static const uint32_t psram = MALLOC_CAP_SPIRAM;
dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(256 * 1024);
memory.arg = (void *)&psram;

/* a block of 32 KB with an allocator of its own */
static uint8_t scripts[32 * 1024];
dgx_tcl_block_t *block = dgx_tcl_block_init(scripts, sizeof scripts);
dgx_tcl_memory_t memory = DGX_TCL_MEMORY_BLOCK(block, 0);
```

- `DGX_TCL_MEMORY_HEAP(limit)` is the common heap, the default. `arg` is
  `NULL`, or points to a `uint32_t` with the `MALLOC_CAP_` flags for
  `heap_caps_malloc()`; `NULL` means `MALLOC_CAP_8BIT`. On the computer it
  is ignored. The interpreter holds only what its scripts need at the
  moment, and the limit keeps a script from exhausting the heap that the
  rest of the firmware depends on.
- `dgx_tcl_block_init(memory, size)` sets up an allocator in a block of
  memory at any alignment, and `DGX_TCL_MEMORY_BLOCK(block, limit)` gives
  it to the interpreter. The block keeps the memory of the scripts apart
  from the rest of the firmware, but its whole size is taken up front. The
  allocator lives at the start of the block, with a map of one bit for
  every 8 bytes. Free pieces are kept in lists by size, and a freed piece
  is merged with its free neighbours. A piece carries no header: it takes
  its size rounded up to 8 bytes, and at least 16. `dgx_tcl_block_init()`
  returns `NULL` when the block is too small for one piece of 16 bytes.
  The allocator is the same on a computer and on a chip.
- A program may give functions of its own: `alloc(arg, size)` returns
  memory aligned at least to the size of a pointer, as `malloc()` does, or
  `NULL`; `free(arg, ptr, size)` gets the size the piece was taken with,
  so an allocator needs no header on its pieces.
- The two macros fill in the functions below, which functions of the
  program's own may call too, to count or log what the scripts take:

  | Function | What it is |
  | --- | --- |
  | `void *dgx_tcl_heap_alloc(void *arg, size_t size)`, `void dgx_tcl_heap_free(void *arg, void *ptr, size_t size)` | the common heap of `DGX_TCL_MEMORY_HEAP`, `arg` as above; the heap keeps a header of its own on each piece, which the counters do not include |
  | `void *dgx_tcl_block_alloc(void *block, size_t size)`, `void dgx_tcl_block_free(void *block, void *ptr, size_t size)` | the allocator of `DGX_TCL_MEMORY_BLOCK`, `arg` being the block `dgx_tcl_block_init()` returned |
- When the memory runs out or the limit is reached, the script gets the
  error `out of memory`, which `catch` can intercept. The interpreter
  stays usable.
- `used` is the number of bytes held now of what `alloc` gave; `peak` is
  the most held at once so far. They leave out what an allocator adds to each piece
  for itself, such as the header the common heap keeps. The peak after a
  typical run is the limit to give.
- Values are counted by references and freed when the last reference
  goes. There is no garbage collector, since Tcl values never form cycles.
  A list, a dictionary or a structure with one owner is changed in place;
  a shared one is copied first.

#### Pages of small pieces

Most of what the interpreter allocates are pieces of up to 64 bytes. It
cuts them from pages of 192 and 256 bytes on a chip, taken through the
same functions. The option `DGX_TCL_PAGES`, "Faster memory for Tcl
scripts, for about 1 KB more RAM" under `DGX_ENABLE_TCL` in the DGX menu,
is on by default; turned off, the interpreter takes each piece on its own.
On the computer `-DDGXT_PAGES=0` in the build flags turns them off. With
pages, `used` counts a page whole while it holds a piece.

Measured on an ESP32 (CYD), an ESP32-S3 and an ESP32-P4: a piece is taken
and freed in about 0.5 µs instead of 6 µs on the common heap, and scripts
that allocate and free a lot run 1.4 to 1.5 times faster. The price is
memory: without pages a small script peaks at 1.4 KB and holds 0.65 KB at
rest; pages add about 1.1 KB and cut up the common heap slightly more.
Turn the option off when the program is short of that kilobyte, as one on
an ESP32 without PSRAM may be.

#### Code in IRAM

The interpreter runs from flash, through the instruction cache of the
chip. When scripts wake for a few instructions between frames, as the
actors of a game do, the drawing has filled the cache meanwhile, and the
processor waits for flash at every step of the script. The option
`DGX_TCL_IN_IRAM`, "Keep the code that runs Tcl scripts in IRAM" under
`DGX_ENABLE_TCL` in the DGX menu, keeps in internal RAM the code that
steps run: the executor, variables, calls of procedures, values, lists
and dictionaries, light contexts. The commands a script calls, such as
`format` or `lsort`, and the modules stay in flash.

The time of one wake on an ESP32 (CYD, ESP32-2432S028R) at 240 MHz, with
`-O2` and QIO flash at 80 MHz:

| Script | Off | On |
|---|---:|---:|
| an actor: two comparisons, `incr`, `expr`, `after`; after the drawing of a frame | 166 µs | 38 µs |
| the same, nothing drawn between the wakes | 62 µs | 28 µs |
| a longer procedure: lists, a dictionary, `format`, loops; after the drawing of a frame | 770 µs | 274 µs |
| the same, nothing drawn between the wakes | 470 µs | 151 µs |

It is off by default, for its price: 34 to 40 KB of IRAM on an ESP32 with
`-Os`, 41 to 48 KB with `-O2`, by what the scripts use. On an ESP32 IRAM is no
part of the common heap; a program with Wi-Fi may have less of it left,
and then the linker says `IRAM0 segment data does not fit`. On the other
chips the memory comes from the heap. Scripts that wake once a second, as
those of a clock, gain nothing worth the memory.

### Output and errors

```c
typedef void (*dgx_tcl_output_func_t)(void *arg, const char *text, size_t len);
typedef void (*dgx_tcl_error_func_t)(void *arg, const char *message, const char *file, int line, const char *info);
```

`output` receives the text of `puts`, from both `stdout` and `stderr` of
the scripts, with its newline. The text is not NUL-terminated. A long text
may come in two calls, the newline in the second.

`error` receives an error that no script caught; the script it happened
in has ended. Its arguments:

- `message`: the message of the error;
- `file`: the file of the script, `""` when not known;
- `line`: the line in that file where the error happened, 0 when not
  known, as in a module without line tables;
- `info`: the message and the chain of calls that led to it, in the form
  of Tcl's `errorInfo`. It already begins with the message, so an error
  function prints `info` alone.

The texts are valid only while the function runs. How the chain looks
depends on how the module was compiled. The procedure `mean` divides by
the length of an empty list:

```tcl
proc mean {values} {
    set sum 0
    foreach v $values {incr sum $v}
    expr {$sum / [llength $values]}
}
puts "mean [mean {}]"
```

A module that keeps the text of its scripts, `dgx_tclc -g`, quotes each
command, as Tcl does:

```
divide by zero
    while executing
"expr {$sum / [llength $values]}"
    (procedure "mean" line 4)
    invoked from within
"mean {}"
    invoked from within
"puts "mean [mean {}]""
    (file "main/main.tcl" line 6)
```

A module of a firmware build, which never keeps the text, names the
procedures and the lines:

```
divide by zero
    (procedure "mean" line 4)
    (file "main/main.tcl" line 6)
```

In both cases the error function gets the file `main/main.tcl` and line
4. A module without line tables names places in the module instead;
see [Debug and release](#debug-and-release). When memory runs out while
the chain grows, the chain ends with the line `(out of memory)`, or is
that message alone.

The error function is also told why the interpreter refused a call of the
program: a module `dgx_tcl_load()` refuses, a command set, a link or a
name already taken, a call made where it is not allowed. Then `message`
is the reason, `file` is `""` and `line` is 0.

Both functions run inside the interpreter, under the rules of
[Tasks](#tasks).

### Ending: dgx_tcl_deinit

```c
void dgx_tcl_deinit(dgx_tcl_t *tcl);
```

Ends the interpreter: its scripts stop, and all the memory it holds goes
back.

- A command written in C that waits is called one last time with the
  entry `DGX_TCL_ENTRY_CANCEL`, to release what it holds; see
  [Pauses and bodies](#pauses-and-bodies).
- The objects the interpreter holds by reference are released by their
  types, the last made first, with names and without, wherever their
  values lie: in variables, lists, dictionaries or the locals of a
  procedure that waits. They are held from the start, and released once
  everything else has gone; with no memory left for the list of them, an
  object without a name goes with its last value instead. Objects the program only lent to the scripts
  stay the program's. Objects the scripts made are released without their
  destructors, since no script can run any more.
- The consoles left are ended, and the messages left in the ring are
  dropped.
- The modules stay where they lie, and the program may free them after
  this. Their units end with the interpreter: `dgx_tcl_start()` refuses
  such a unit, telling the error function, and `dgx_tcl_proc_find()` and
  the other calls that take a unit find nothing in it, even after
  `dgx_tcl_init()` sets the same storage up again. A unit keeps the
  number of the life of the interpreter that loaded it, which
  `dgx_tcl_init()` gives anew each time; a unit of another interpreter is
  refused the same way. The modules are loaded again after
  `dgx_tcl_init()`.

The interpreter may be set up again with `dgx_tcl_init()`.

## Modules

A module is the bytecode of one or more `.tcl` files. The build compiles
it, embeds it in the firmware, and the program loads it with
`dgx_tcl_load()`.

### Needs: dgx_tcl_need

A program asks for a module with a need in its `CMakeLists.txt`, after
`idf_component_register()`:

```cmake
dgx_tcl_need(lamp.tcl menu.tcl)                # one module of both files: dgx_asset_lamp
dgx_tcl_need(menu.tcl lamp.tcl NAME lamp)      # menu.tcl runs first, and the module is dgx_asset_lamp all the same
dgx_tcl_need(blink.tcl)                        # a library of procedures: dgx_asset_blink
dgx_tcl_need(lamp.tcl LIBRARIES blink)         # calls the procedures of the library blink
dgx_tcl_need(guard.tcl CONSTANTS level1.tcmd)  # sees the constants and enum members of level1.tcmd
dgx_tcl_need(menu.tcl KEEP lsort pressed)      # commands the files may call by a name made at run time
dgx_tcl_need(console.tcl KEEP ALL)             # every command, for scripts that come while the program runs
dgx_tcl_need(pages.tcl ROMFS res)              # into the pack of the partition res, not into the firmware
```

- The files of one need are compiled together into one module, and a
  procedure of one file may call a procedure of another. The files run in the
  order they are given, so a script that calls a procedure of another file, or
  reads a variable it sets, while it starts comes after that file.
- They are compiled with the description files of DGX and of every
  extension in the build, see
  [Commands in C](#commands-in-c), and with the files that
  `CONSTANTS` names; see
  [Constants and enums](tcl-reference-en.md#constants-and-enums).
- An error in a script stops the build with its file and line.
- The module is named after its first file, or by `NAME`, and embedded as
  `dgx_asset_lamp`, its length in `dgx_asset_lamp_size`, both declared in
  `dgx_assets.h`, as [pictures](pictures-en.md#drawing-the-pictures) and
  [fonts](fonts-en.md) are. Two modules of one name, or a module and a
  picture of one name, stop the build.
- With `ROMFS <partition>` the module is not embedded: it goes into the
  pack of that partition as `tcl/pages.dgxt`, and `dgx_assets.h` has its
  path, `DGX_ROMFS_pages`; see [A module from a pack](#a-module-from-a-pack).
- Beside each module, of a pack too, the build writes the list of its
  procedures and classes, `build/dgx_tcl/lamp.procs`; see
  [The list of a module](#the-list-of-a-module).
- `dgx_tcl_need()` works with `DGX_ENABLE_TCL` on, and needs CMake 3.19 or
  later.

The compiler, `dgx_tclc`, is built on the computer while the firmware is
built, from the sources of DGX, into `build/dgx_tcl/`, with the C compiler
of the computer: `cc`, or the one `CC` names, and `gcc` on Windows, which
a plain installation of ESP-IDF does not have (MinGW-w64, as MSYS2
installs it, gives one). A firmware with `DGX_ENABLE_TCL` builds
`dgx_tclc` even with no `dgx_tcl_need()`, as the commands `gpio` and
`dgx` of DGX are made from their description files, so it needs that
compiler too. A changed script, description file or library compiles its
module again, and the firmware is linked again. The generated C files
change only when the set of commands the scripts call changes.

### Scripts run on the computer

`dgx_tclc -r` compiles files into one module and runs it on the computer
in place of writing it, after the modules `-m` names. A build may so
compute a table, or a header in C, with the procedures the firmware has:

```tcl
for {set n 0} {$n < 100} {incr n} { lappend t [form $n] }
puts "static const uint8_t forms\[\] = {[join $t ,]};"
```

```bash
dgx_tclc -r plural.tcl table.tcl > forms.h
```

`puts` writes to the standard output. The program ends when no script is
ready and none waits for a time, with the exit code 0; an error that no
script intercepts goes to the standard error with its file and line, and
the exit code is 1. The scripts have up to 256 MB of memory, and no limit
of time. The commands in C are not in `dgx_tclc`: with `-c` the scripts
see the constants and the enums of a description file, and a call of one
of its commands is an error.

### What the firmware keeps

The firmware keeps only the commands the scripts of its build call, those
of the modules in packs among them: the built-in commands a module calls,
and in each command set written in C, the commands a module calls or names
as a callback. The linker leaves out
the functions of the others (see [Size](#size)), and `dgx_tcl_init()` adds
the sets whose commands the scripts call; see
[Commands in C](#commands-in-c).

The build cannot know a command that a script names only when it runs:
`$cmd ...`, a callback or a script for later built at run time, or the
text of `eval` or `uplevel` built so. It warns of each such call with its
file and line, and `KEEP` names the commands that call may reach:

```cmake
dgx_tcl_need(menu.tcl KEEP lsort pressed)  # $sort is lsort or the procedure pressed
```

- `KEEP` takes built-in commands and commands written in C. A command
  with subcommands keeps all of them.
- It takes procedures too. They are always there, and naming one only
  tells the build that the call needs nothing more. In a
  [release build](#debug-and-release) a procedure `KEEP` names also keeps
  its name, so that the program can find it by that name.
- A class of [instances](#instances) is kept by its name,
  with all its subcommands and the command of that name; one subcommand
  of it is kept as `"label configure"`.
- `ALL` keeps every command.
- A name that is none of these stops the build.
- A subcommand made at run time, `gpio $how 2`, keeps every subcommand of
  its command with no `KEEP`, and `.status $how` every subcommand of the
  class of the path `.status`.
- What the `KEEP` of any need names, the whole firmware keeps.
- The same word is for a module that will be replaced later, from a pack,
  a file or the network: `KEEP` names the commands its next version may
  call.

A firmware with [the compiler on the chip](#the-compiler-on-the-chip)
keeps every built-in command, since a text that arrives while it runs may
call any of them. A build without needs keeps every built-in command too.

### Loading a module: dgx_tcl_load

```c
dgx_tcl_status_t dgx_tcl_load(dgx_tcl_t *tcl, const void *bytes, size_t size, dgx_tcl_unit_t *unit);
```

Loads a module made by `dgx_tclc`. `unit` is where the module is kept,
which `dgx_tcl_start()` takes; the program gives the storage. Returns
`DGX_TCL_OK`, or `DGX_TCL_ERROR` for a module refused or no memory, with
the reason given to the error function.

```c
#include "dgx_assets.h"

static dgx_tcl_unit_t lamp;
if (dgx_tcl_load(&tcl, dgx_asset_lamp, dgx_asset_lamp_size, &lamp) != DGX_TCL_OK) return;
dgx_tcl_start(&tcl, &lamp, 256);
```

- The whole module is checked before anything runs: the bounds of its
  parts, every instruction and its operands, the targets of jumps, the
  depth of the stack. A module from a file or from the network is safe to
  load: a damaged one is refused. The time of the check grows with the
  size of the module and with the procedures of the modules loaded before
  it, never with their product: no module, damaged or large, makes the
  loading take long.
- The module is read where it lies, at an address divisible by 4. A module
  is never unloaded: it stays loaded until `dgx_tcl_deinit()`, and its
  bytes must stay in place until then. An embedded module lies in flash.
- Command sets written in C are added before the modules that call them
  are loaded. A module keeps a signature of the description of each
  command it calls. A module that calls a command no set added has, or one
  described differently from the description it was compiled with, is
  refused; the error names the command and its signature. A set may keep
  the descriptions its commands had before, see
  [Changing the commands of a set](#changing-the-commands-of-a-set).
- A module from elsewhere, a file or the network, that calls a built-in
  command the firmware leaves out is refused too:

  ```
  module refused: it calls the command "lsort", which this firmware leaves out
  ```

  A name made at run time that names such a command gives the error
  `invalid command name "lsort": the firmware leaves it out, as no script of
  its build calls it`.
- Several modules may be loaded into one interpreter. They share its
  global variables, procedures and structs: what the script of one module
  defines, the others see from then on.

### A module from a pack

A module of a need with `ROMFS` lies in [a pack](romfs-en.md), a partition of
the flash that `idf.py res-flash` writes without the program:

```cmake
dgx_tcl_need(pages.tcl ROMFS res)
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)
```

The program opens the pack, finds the module and loads it where it lies:

```c
#include "dgx_assets.h"
#include "dgx_romfs.h"

static dgx_romfs_t    res;
static dgx_tcl_unit_t pages;

dgx_romfs_file_t file;
if (dgx_romfs_open_partition("res", &res) != ESP_OK || dgx_romfs_find(&res, DGX_ROMFS_pages, &file) != ESP_OK) return;
const void *bytes = dgx_romfs_data(&res, &file);
if (!bytes) return;   /* the pack is not mapped, the log says why */
if (dgx_tcl_load(&tcl, bytes, file.size, &pages) != DGX_TCL_OK) return;
dgx_tcl_start(&tcl, &pages, 0);
```

- The data of a file of a pack lies at a multiple of 16, so the module may be
  read there. The pack stays open until `dgx_tcl_deinit()`.
- A pack that is not mapped, a file of an SD card for example, gives no
  pointer. The program reads the module by `dgx_romfs_read()` into memory of
  its own, from `malloc()`, which lives as long as the interpreter.
- [A library](#libraries) may lie in the firmware and the module that calls it
  in the pack, or the other way round. The library is loaded first.

A script changed later is written with the pack, and the program in the flash
stays as it was, with the commands the modules of its build called. The new
script may call any of these. One that calls another is refused by
`dgx_tcl_load()`, and the error names the command, a built-in one or one
written in C:

```
module refused: it calls the command "lsort", which this firmware leaves out
module refused: it calls the command "dgx circle", which is not added (signature 3c062c8d)
```

Write the program too then, with `idf.py flash`, or let it keep more from the
start:

```cmake
dgx_tcl_need(pages.tcl ROMFS res KEEP dgx romfs lsort format)   # all of dgx and romfs, lsort and format
```

A script also relies on the rest of the program: on the names it lends, such as
`&screen`, and on its own commands in C, whose descriptions the module was
compiled with. When these change, give the pack a new version, see
[The version and the check](romfs-en.md#the-version-and-the-check), or the
program a new number, see the next section.

### A firmware of two parts

The firmware of a device with a display can be split in two. The program is
flashed once: the interpreter with every command, the drivers, the commands of
the device in C. All that the display shows is a pack: the scripts, their
pictures, fonts and texts. An update is then a pack alone, by cable or from an SD
card, and is made without a line of C.

```cmake
set(PANEL_NAME cyd_panel)
set(PANEL_NUMBER 1)
target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_NAME="${PANEL_NAME}" PANEL_NUMBER=${PANEL_NUMBER})
dgx_tcl_need(../pack/main.tcl KEEP ALL ROMFS res)
dgx_romfs_create_partition_image(res ../pack/files FLASH_IN_PROJECT PROGRAM ${PANEL_NAME} ${PANEL_NUMBER})
```

`KEEP ALL` leaves every command in the program, as nobody knows which ones the
later scripts call. On the ESP32 the program of
[romfs_demo](../examples/romfs_demo) takes 482,304 bytes with the commands its
script calls, and 663,200 with every command.

The program and its packs are made at different times, so they agree on a few
things:

- **The name of the module.** The program looks for the script under one path,
  `tcl/main.dgxt` for a need whose first file is `main.tcl`, and every pack has
  it.
- **What the scripts are given**: the names lent by `dgx_tcl_ref_add()`, such as
  `&screen` and `&res`, and the commands in C with their arguments.
- **The version of DGX.** A module is bytecode of a numbered format. Before
  DGX 1.0 the format may change in any version, so build the packs with the
  version of DGX the program was built with. `dgx_tcl_load()` refuses a module
  of a format the program does not take, and the error says what to do: compile
  the script again when the module is too old, build the program with a newer
  DGX when the module is too new.

The name and the number of `PROGRAM` stand for all of that: the program compares
those of the pack with its own and does not start a script made for something
else. When the number grows and when the name changes is told in
[The program a pack is made for](romfs-en.md#the-program-a-pack-is-made-for).

There is no console beside such a device, so the program tells the errors on its
display, with a font of its own, as the pack may be what is wrong. The function
`error` of the configuration gets those of a script that nothing caught, and the
reasons why `dgx_tcl_load()` refused a module.

[tcl_panel](../examples/tcl_panel) is such a firmware for the CYD
(ESP32-2432S028R). It takes a new pack from an SD card at its start; how a pack
is written safely is in
[Updating the pack from the program](romfs-en.md#updating-the-pack-from-the-program).
For those who write the scripts of such a device and have no ESP-IDF the build
makes a zip with the compiler and all the rest a pack takes:
[A kit for making packs](romfs-en.md#a-kit-for-making-packs).

### Starting a module: dgx_tcl_start

```c
dgx_tcl_status_t dgx_tcl_start(dgx_tcl_t *tcl, dgx_tcl_unit_t *unit, uint32_t stack_cells);
```

Starts the top-level scripts of a module, those of its files one after
another, as a new context, which runs at the next `dgx_tcl_step()`.
`stack_cells` is the size of its stack, at most `DGX_TCL_STACK_MAX`; 0
takes `stack_cells` of the configuration. A stack that runs out is the
error `too many nested evaluations (infinite loop?)`. Returns `DGX_TCL_OK`,
or `DGX_TCL_ERROR` when there is no memory for it or the stack is too
large.

### Libraries

A module may call the procedures of another module: a library of
procedures that several programs share. The library is a need of its own,
and the need that calls it names it:

```cmake
dgx_tcl_need(blink.tcl)                 # the library: dgx_asset_blink
dgx_tcl_need(lamp.tcl LIBRARIES blink)  # calls its procedures: dgx_asset_lamp
```

The library is compiled first, and its module is given to the compiler of
the need that names it, as `dgx_tclc -m blink.dgxt` gives it. The compiler
then knows the procedures of the library with their parameters, and its
structs. The procedures of a library keep their names in a release build
too, for the modules that call them.

- A call of a procedure of the library is checked as a call of a
  procedure of the same files: a name that neither defines is a build
  error, and so is a wrong number of the words a callback would give it.
  The number of words of a plain call is checked when it runs, as in Tcl,
  since a procedure may be defined again.
- The module records each procedure of the library it calls, with its
  parameters: how many, how many may be left out, and whether the last is
  `args`.
- A procedure of the module named as a struct of the library, or a struct
  named as a procedure of the library, is a build error, as in one module.
- A procedure of the library that the module defines again is the
  module's own: when its `proc` runs, it replaces the library's procedure
  for every module, as in Tcl.
- A struct of the library is known by its name, and the module records
  nothing of it. A struct is declared when its `struct` command runs, and
  a call of it before that is the error `invalid command name`.
- Global variables need nothing: the modules read and write them by name.
- A library may itself call another library, which is named in its own
  need and loaded before it.

The library is loaded and started before the module that calls it:

```c
static dgx_tcl_unit_t blink, lamp;
if (dgx_tcl_load(&tcl, dgx_asset_blink, dgx_asset_blink_size, &blink) != DGX_TCL_OK) return;
dgx_tcl_start(&tcl, &blink, 64);
if (dgx_tcl_load(&tcl, dgx_asset_lamp, dgx_asset_lamp_size, &lamp) != DGX_TCL_OK) return;
dgx_tcl_start(&tcl, &lamp, 256);
```

`dgx_tcl_load()` refuses a module that calls a procedure of a library when
no module loaded before it defines the procedure, or when the last loaded
module that defines it gives it other parameters:

```
module refused: it calls the procedure "blink", which no module loaded before it defines
module refused: it was compiled against the procedure "blink" of 2 parameters, 1 optional, and the one loaded has 1 parameter
```

A procedure exists once the `proc` command of its module has run.
Contexts take turns, so a module started together with its library may
reach a call before a long library script has defined the procedure. The
`proc` commands of a library go at the top of its script, or the program
calls `dgx_tcl_step()` before it starts the module that calls them.

### Debug and release

Each module keeps a table of the lines of its scripts, by which an error
names the lines it passed through: 4 bytes for each line that has code,
and 20 bytes for each procedure and each body of code. A firmware built
for release leaves these tables out of the modules of its needs: the
option `DGX_TCL_RELEASE`, "Leave line numbers out of Tcl modules
(release build)" under `DGX_ENABLE_TCL` in the DGX menu. It is off by
default, and the build is then a debug build. The code of a module is the
same either way, and the build writes the tables beside each module, in
`build/dgx_tcl/<name>.lines`, for use on the computer.

Sizes of the example modules in bytes, as `dgx_tclc` compiles them: with
the text of the scripts (`-g`), as a debug build compiles them (with
lines), and as a release build compiles them (without lines). A module
keeps the name of each of its files as the build gives it, for its
errors, so a longer path makes it larger, by a byte for each character,
rounded up to 4. `dgx_tcl_need()` gives the path in the project, here
`main/hello.tcl` and `main/draw.tcl`, and the Makefile of
`examples/tcl_host` gives `thermostat.tcl`:

| Script | Lines | With the text | With lines | Without lines |
| --- | --- | --- | --- | --- |
| `examples/tcl_hello/main/hello.tcl` | 65 | 5056 | 2152 | 1900 |
| `examples/tcl_draw/main/draw.tcl` | 93 | 8392 | 3632 | 3356 |
| `examples/tcl_host/thermostat.tcl` | 45 | 3888 | 1792 | 1592 |

The tables are 7 to 12 % of these modules, and up to 30 % of a module of
many short scripts and procedures. The modules of a firmware build never
keep the text of the scripts.

Where a module with lines names a line, a module without them names the
place of the instruction in the module, its offset in hex. The script
`main/main.tcl` of [Output and errors](#output-and-errors) fails in a
release build with

```
divide by zero
    (procedure 0 of "main/main.tcl" at 0x124)
    (file "main/main.tcl" at 0xfa)
```

and the error function gets the file and line 0.

A release module also leaves out the names of the procedures that nothing
calls by name while the scripts run. It calls them by their numbers, and
an error names such a procedure by its number and the file that defines
it, as `mean` above. `-errorline` in the options that `catch` stores is a
place too, a number, and a `-errorline` given to `return` in such a module
is taken for a place.

On the computer, `dgx_tclc -w` with the tables of the build that made the
firmware turns the text back into the chain with lines, then shows each
place in its file with the text of that line:

```
$ build/dgx_tcl/dgx_tclc -w build/dgx_tcl/main.lines error.txt
divide by zero
    (procedure "mean" line 4)
    (file "main/main.tcl" line 6)
main/main.tcl:4: expr {$sum / [llength $values]}
main/main.tcl:6: puts "mean [mean {}]"
```

- The text may be a whole log, read from a file or the standard input.
  Everything except the places is copied as it is.
- A firmware of several modules has a table for each. Given all of them,
  `-w build/dgx_tcl/lamp.lines -w build/dgx_tcl/blink.lines`, each place
  is looked up in the table of the module whose procedure or file it
  names.
- The tables belong to the build that made the firmware. A build of
  changed scripts moves the places, so the tables of an older firmware
  are kept with it.

A procedure keeps its name in a release module when something may call it
by that name while the scripts run:

- `KEEP` of `dgx_tcl_need()` names it. A procedure the program finds by
  name with `dgx_tcl_proc_find()` needs that; `dgx_tcl_proc_at()` finds
  any procedure by the number `dgx_tclc -p` gives it.
- Its name appears in the module as a literal word, as in `info args mean`.
- It has the name of a procedure of a library the module calls, which it
  defines again for every module.
- The module defines it twice.

Every procedure of a module keeps its name when the module:

- calls commands by names it builds at run time, `$cmd`;
- names a procedure so for a command written in C, `jump on_$event`, or
  for `rename $old new`;
- lists procedures or levels, with `info procs`, `info commands` or
  `info level`;
- is a library of another need, or keeps the text of its scripts;
- or when the firmware has the compiler on the chip.

A procedure without a name is not a command: `info procs` does not list
it. As with a named procedure, a script can call it only after its `proc`
has run; before that the call is the error `invalid command name "0"`. A
message that would quote its name gives its number instead, as
`wrong # args: should be "0 values"`. A procedure without a name belongs
to its module: a procedure that another module later defines under the
same name does not replace it for this module, as it would in a build
with lines.

In a release build the compiler on the chip leaves the tables out of what
it compiles too, and keeps them nowhere. An error there names neither a
line nor a place, `(procedure "f")`, and its `-errorline` is 0. Such a
module keeps its text, and the commands the chain quotes from it show
where the error was.

### The list of a module

A program that enters procedures and methods from C by their numbers can
have a tool of its own make a table of them at build time. The build
writes what such a tool reads, `build/dgx_tcl/<name>.procs`, with every
module of a need, in a debug and in a release build, embedded or in a
pack. It holds the lines of `dgx_tclc -p`: the procedures, then the
classes with their methods, variables and fields, the declarations and
the members of the enums the files give. A release build lists the
procedures whose names the module leaves out too. For the form of the
lines see [Light contexts](#light-contexts) and
[Classes and objects from C](#classes-and-objects-from-c).

A rule that reads the list depends on the file and on the target
`dgx_tcl_modules_made`, which makes the modules. Here a script of the
program, `kinds.py`, turns the list of a module into a C file of the
component:

```cmake
dgx_tcl_need(level1.tcl ROMFS res)

idf_build_get_property(build_dir BUILD_DIR)
idf_build_get_property(python PYTHON)
set(procs "${build_dir}/dgx_tcl/level1.procs")
set(kinds "${CMAKE_CURRENT_BINARY_DIR}/kinds.c")
add_custom_command(OUTPUT "${kinds}"
    COMMAND ${python} "${CMAKE_CURRENT_LIST_DIR}/kinds.py" "${procs}" "${kinds}"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/kinds.py" "${procs}" dgx_tcl_modules_made
    VERBATIM)
target_sources(${COMPONENT_LIB} PRIVATE "${kinds}")
```

A changed script then makes the module, the list and the C file in one
build. The numbers are those of the module compiled with the list. When
the module lies in a pack and the table in the firmware, a pack written
alone, with `idf.py res-flash`, may bring other numbers: give the pack a
`VERSION` that the program checks at start, see
[The version and the check](romfs-en.md#the-version-and-the-check), or keep
the table in the pack beside the module.

## Running scripts

### dgx_tcl_step

```c
int32_t dgx_tcl_step(dgx_tcl_t *tcl, uint32_t now_ms, uint32_t steps);
```

Runs the contexts that are ready until each of them pauses or ends, or
`steps` steps have run.

- A step is a jump back in a loop, a call of a command or a procedure, or
  an exception raised. Between two steps the code of a script only goes
  forward.
- `steps` limits the number of steps, not the time one step takes: a
  command is one step however long it runs. A command on long strings,
  such as `string match`, `split`, `scan` or `string map`, may run for
  seconds by itself, its time growing as the square of the length, which
  only the memory of the interpreter limits.
- The steps are shared among the ready contexts, and the turns go round: a
  call with fewer steps than there are contexts begins where the last one
  stopped. A script with an endless loop takes neither the task nor the
  turn of the others.
- A context is ready when its pause has ended, when the time of a script
  of `after` has come, or when the event of a handler has come. Scripts of
  `after` that are due at once start one at a time, the next when the one
  before has paused or ended.
- Values the program read outside a command are released first; see
  [Values in C](#values-in-c).
- `now_ms` is the time of the program in milliseconds. The interpreter has
  no clock of its own, so tests on the computer run with made-up time.
  The time may pass through 0: times are compared by their difference, so
  a pause lasts at most 24.8 days.

Time passes while a step runs: a script may work 30 ms before it pauses,
or pause while another works 30 ms after it. With `uptime_us` in the
configuration a pause counts from the moment it is made: the step reads
that clock at its start, then at each pause and at its end,
and adds the time passed to `now_ms`. The wait it returns counts from the
end of the step, so a program that sleeps it after the step, as
`dgx_tcl_step_wait()` does, wakes when the script is due: `after 200` made
after 30 ms of work wakes 200 ms after it was made, and `after next` keeps
its even step whatever each turn took. A pause is never shorter than asked:
the time it ends at is kept to the microsecond, and the wait returned is
rounded up. For that `now_ms` must be `uptime_us` divided by 1000, as
in the loop below; with `now_ms` of another clock a pause is up to two
milliseconds longer. `uptime_us` is read only then, not at each command.
Without `uptime_us` the time of a step stands at `now_ms`:
a pause counts from it, and so does the wait returned, so a script wakes
late by the time the step took.

It returns:

- 0 when a context is still ready because the steps ran out; it goes on at
  the next call;
- the milliseconds until the nearest paused context or script of `after`
  is due;
- -1 when no context waits for a time.

From the function of a command written in C, and from the functions that
run inside the interpreter (see [Tasks](#tasks)), the call is refused and
returns -1, and the error function is told why.

A loop on a chip:

```c
for (;;) {
    int32_t wait = dgx_tcl_step(&tcl, esp_timer_get_time() / 1000, 1000);
    /* ... the work of the task, then sleep for at most wait ms ... */
}
```

A loop on the computer with a made-up clock moves the clock on to the
moment the next script is due, so a script's seconds pass at once, as in
[tcl_host](../examples/tcl_host/thermostat.c):

```c
for (;;) {
    int32_t wait = dgx_tcl_step(&tcl, now_ms, 1000);
    if (wait == 0) continue; /* a script is still ready: the steps ran out */
    if (wait < 0) break;     /* no script waits for a time */
    now_ms += (uint32_t)wait;
}
```

### dgx_tcl_step_wait

```c
#include "dgx_tcl_freertos.h"

int32_t dgx_tcl_step_wait(dgx_tcl_t *tcl, uint32_t steps, int32_t max_ms);
```

The whole body of the loop of a task on a chip. It calls
`dgx_tcl_step()` with the time of `esp_timer`, then waits on the
ready-made queue of the configuration until an event comes or the nearest
paused context is due, but no longer than `max_ms`, and hands the events
that came to `dgx_tcl_post()`. It returns what `dgx_tcl_step()` returned.

- `max_ms` of 0 means no wait; a negative `max_ms` sets no limit.
- The wait counts from the end of the step when the configuration has
  `uptime_us`, so a script wakes on time however long the step ran;
  without it, late by the time the step took, see
  [dgx_tcl_step](#dgx_tcl_step).
- A timer of `esp_timer` wakes the task when a script is due, so a pause does
  not depend on the tick of FreeRTOS. The interpreter makes the timer at its
  first wait and deletes it in `dgx_tcl_deinit()`. A wait that `max_ms` ends
  takes whole ticks, and so does every wait on the `linux` target.
- A script still ready is not waited for.
- Without the ready-made queue it only waits for the time, and for one
  tick when nothing limits the wait, so that the loop of the program can
  post its events.
- The task sleeps while every script waits. A script that never pauses
  keeps the task busy, as a loop in C would, though the steps it runs in
  each call are limited.

A task that only runs scripts:

```c
for (;;) dgx_tcl_step_wait(&tcl, 1000, -1);
```

A task that also draws gives the time of its frame:

```c
for (;;) {
    dgx_tcl_step_wait(&tcl, 1000, 20);
    draw_frame(); /* the program's own */
}
```

### Events

An event is a number and an `int32_t` value. A script waits for one
through a command written in C, or has a handler run at each; see
[Events of a set](#events-of-a-set). The program hands
events to the scripts from its task, or from an interrupt through the
queue of the configuration.

```c
uint32_t dgx_tcl_events(dgx_tcl_t *tcl, uint32_t count);
```

Reserves `count` event numbers and returns the first; the others follow
it. Returns 0, which is never an event, when `count` is 0 or the numbers
have run out. A command set takes its numbers when it is added, so two
sets never share one.

```c
bool dgx_tcl_post(dgx_tcl_t *tcl, uint32_t event, int32_t value);
```

Hands an event to the scripts, from the task of the interpreter; it takes
effect at once.

- Every context that waits for the event goes on, with its value.
- When none waits and the event has a handler, the handler runs at the
  next `dgx_tcl_step()` as a new context, with the value as the last word
  of its command.
- While a handler runs, events for it are kept as one, the last, which
  starts it again when it ends.
- Otherwise the event is dropped.

Returns true when a context waited for the event or it has a handler.

```c
static inline bool dgx_tcl_post_from_isr(const dgx_tcl_t *tcl, uint32_t event, int32_t value);
```

Hands an event to the scripts from an interrupt or from any other task.
It puts the event in the queue of the configuration, and the task of the
interpreter takes it from there; `dgx_tcl_step_wait()` does that. Returns
false when there is no queue, or the queue is full and the event is lost.

The function is inline at every level of optimization and reads only the
configuration of the interpreter, so it runs where its caller runs. An
interrupt kept in IRAM may call it while the flash is busy, since the put
function of the ready-made queue is in IRAM too; the `dgx_tcl_t` must then
lie in internal RAM.

The queue is a `dgx_tcl_queue_t` in the configuration: a function that
puts an event in it, safe in an interrupt and in any task, and the
argument of that function.

```c
typedef struct dgx_tcl_queue_t
{
    bool (*put)(void *arg, uint32_t event, int32_t value); /* false when the queue is full */
    void *arg;
} dgx_tcl_queue_t;
```

On a chip, `dgx_tcl_freertos.h` makes the ready-made queue:

```c
dgx_tcl_status_t dgx_tcl_queue_init(dgx_tcl_queue_t *queue, uint32_t length);
void dgx_tcl_queue_deinit(dgx_tcl_queue_t *queue);
```

`dgx_tcl_queue_init()` makes a FreeRTOS queue of `length` events; its put
function tells an interrupt from a task by itself. It returns
`DGX_TCL_ERROR` when there is no memory. `dgx_tcl_queue_deinit()` deletes
the queue once no interrupt and no task puts events in it. The record must
live as long as the interpreter.

A program on the computer gives a put function of its own and passes the
events it collects to `dgx_tcl_post()`.

So the loop of the program knows nothing of the command sets: a set posts
from its own interrupt, and one `dgx_tcl_step_wait()` serves them all.

### Messages from other tasks

`dgx_tcl_method_post()` calls a method of an object from any task; see
[Classes in C](#classes-in-c). Its messages wait for the
task of the interpreter in a ring, `ring` of the configuration, and
`dgx_tcl_step()` takes them from there. Each message lies in the ring as
bytes of its own length, with the texts of its words copied in.

```c
typedef struct dgx_tcl_ring_t
{
    void *(*reserve)(void *arg, size_t len);             /* any task: room for a message, aligned to 4, or NULL */
    bool (*send)(void *arg, void *message);              /* the same task: the message is sent; true to wake the interpreter */
    const void *(*take)(void *arg, size_t *len);         /* the interpreter's task: the oldest message, or NULL */
    void (*done)(void *arg, const void *message);        /* the interpreter's task: its room goes back to the ring */
    void *arg;
} dgx_tcl_ring_t;
```

`send` returns true when the message is the first since `take` last found
the ring empty, and the task of the interpreter has to be woken.

On a chip, `dgx_tcl_freertos.h` makes the ready-made ring on a ring buffer
of ESP-IDF whose items are not split:

```c
dgx_tcl_status_t dgx_tcl_ring_init(dgx_tcl_ring_t *ring, size_t bytes);
void dgx_tcl_ring_deinit(dgx_tcl_ring_t *ring);
```

- A message takes 16 bytes, 4 for each word, and the texts of its words,
  rounded up to 4, plus the 8-byte header of an item of the ring buffer:
  a message of two texts of 20 bytes takes 72. A ring of 2048 bytes holds
  some thirty such messages.
- Tasks post to it, interrupts do not.
- The first message after the ring was found empty wakes the task as an
  event does: it puts event 0, which is never a real event, in the event
  queue of the configuration. This works when that queue is the ready-made
  one too, so a task that waits in `dgx_tcl_step_wait()` is given both.
- `dgx_tcl_ring_init()` returns `DGX_TCL_ERROR` when there is no memory.
  `dgx_tcl_ring_deinit()` deletes the ring once the interpreter is ended
  and no task posts to it. The record must live as long as the
  interpreter.

```c
static dgx_tcl_queue_t events;
static dgx_tcl_ring_t  messages;

dgx_tcl_queue_init(&events, 32);
dgx_tcl_ring_init(&messages, 2048);
const dgx_tcl_config_t config = {.memory = &memory, .queue = &events, .ring = &messages, /* ... */};
```

On the computer `host/tcl/dgx_tcl_host_ring.h` gives a ring with a
pthreads lock; see [Tools on the computer](#tools-on-the-computer). A
program may give ring functions of its own.

## Commands in C

A command set is a description file and ordinary C functions with typed
arguments. Everything between the script and the function is generated
from the descriptions: parsing the words, checking numbers and options,
the error messages, the `wrong # args` usage and the checks of the
scripts at build time. The author of a command writes none of it.

DGX ships four sets: `gpio` for the pins of the chip, `dgx` for drawing on
its screens, `romfs` for the files of a pack and `vector` for arrays of
numbers, see
[The gpio, dgx, romfs and vector sets](#the-gpio-dgx-romfs-and-vector-sets).
Other hardware, such as an ADC, PWM, I2C or the network, comes in
extensions: components of their own that depend only on `dgx_tcl.h` and
bring their own descriptions and functions. [An extension](#an-extension)
shows one, the `adc` commands, as a pattern for others.

### The description file

A description file is written as Tcl lists. This is `adc.tcmd`:

```tcl
prefix tcl_adc_
command adc atten {channel int} {atten enum db0 db2_5 db6 db12}
command adc read  {channel int} {-samples int 1}
```

and these are the `gpio` commands as `src/tcl/gpio.tcmd` describes them:

```tcl
prefix dgx_tcl_gpio_
command gpio mode {pin int} {mode enum input output pullup opendrain}
command gpio set  {pin int} {level bool}
command gpio get  {pin int}
command gpio wait {pin int} {edge enum rising falling any} {-timeout int -1}
command gpio on   {pin int} {edge enum rising falling any} {handler callback}
```

- Each line is a Tcl command. `#` starts a comment, and braces or a
  backslash continue a line on the next one.
- `prefix` is the start of the names of the C functions, and the
  subcommand completes them: `adc read` calls `tcl_adc_read()`. A command
  without subcommands, such as `stats` under `prefix tcl_util_`, calls
  `tcl_util_stats()`. A file without a `prefix` line uses `tcl_`, the
  file name and `_`, so `stats` in `board.tcmd` calls `tcl_board_stats()`.
  Two commands whose functions would get the same name, `adc read` and
  `temp read` under one prefix, stop the build: name them by a `functions`
  line.
- `functions` is a template of the names of the C functions of the whole
  file, for a set with more than one command:

  ```
  prefix tcl_
  functions %p%c_%s_%ss

  command stats
  command adc read {pin int}
  command temp read
  subcommand adc scan start {ms int}
  ```

  These call `tcl_stats()`, `tcl_adc_read()`, `tcl_temp_read()` and
  `tcl_adc_scan_start()`.

  | In the template | Becomes |
  | --- | --- |
  | `%p` | the prefix |
  | `%c` | the command, or the class of a method |
  | `%s` | the subcommand |
  | `%ss` | the subcommand of the second level, `start` of `adc scan start` |

  What a command does not have is left out together with the `_` before it,
  so one line serves commands of one, two and three words. A subcommand the
  template has no place for stops the build. Before a letter write `%{s}`,
  as in `%{s}s`. The line comes before all the commands of the file. The
  table of the commands, the types and the constants are named by `prefix`
  with or without it.
- `command name` is followed by the words of the command. A second word
  without braces is a subcommand, as `read` is in `adc read`. A call of a
  subcommand that is not described is a build error. A subcommand that
  comes from a variable is checked when the call runs:
  `unknown or ambiguous subcommand "x": must be atten, or read`. As in
  Tcl, any unambiguous prefix of a subcommand will do: `adc rea 6`.
- `subcommand name group subcommand` is followed by the words of a command
  of three words, as [`dgx morph new`](tcl-reference-en.md#dgx-morph): the
  line `subcommand adc scan start {ms int}` describes `adc scan start 20`.
  The third word is checked as the second is, and the function has all the
  words in its name, `tcl_adc_scan_start()`. A command may have groups and
  subcommands of one word side by side, but one word cannot be both.
- `{name}` is a word of the kind `any`. `{name kind}` is a word that must
  be given. `{name kind value}` is a word that may be left out, and then
  has that value. The words that may be left out come after those that
  must be given, or the build stops with
  `word "z" must be given but follows one that may be left out`. The name
  of a word is the name of its argument in C. A command describes at most
  64 words; this and the other limits of a build are in
  [Limits](tcl-reference-en.md#limits) of the reference.
- `{name enum a b c}` is one of the words after `enum`. A word of an enum
  with a value of its own writes the kind as a list:
  `{mode {enum a b c} b}`. A script may cut such a word to any
  unambiguous prefix, as it may the options of the built-in commands:
  `adc atten 6 db2` is `db2_5`.
- `{-name kind value}` is an option, a pair `-name value` anywhere among
  the words. `{-name}` is a flag, an option without a value, which C gets
  as a `bool`. An option without a value of its own gets the zero of its
  kind: 0, the empty string, the first word of an enum.
  [Options of a command](#options-of-a-command) tells what counts as an
  option.
- `{args}` or `{name args}`, after the positional words, takes the rest
  of the words as a list. `{name args int}` takes them as integers, and
  `{name args color}`, with an enum of numbers described before, as
  members of the enum, each written by its name or as a number; C gets
  them as an array of `int32_t`. After `enum color {RED 1} {GREEN 2} {BLUE 4}`
  and `command paint {cs args color}`, the call `paint RED BLUE` gives
  the function the integers 1 and 4. A name written in the script
  becomes its number at build time, and a word that is no integer or no
  member stops the build: `bad color "PINK": must be RED, GREEN, or BLUE`.
- A body, a script and an expression are compiled where the command is
  written, so none of them can have a value of its own. The one exception
  is a body that may be left out, `{body body {}}`, which then runs
  nothing; any other value is the build error
  `word "b" of the kind body may have only the empty value, which runs nothing: {b body {}}`.
  A script and a callback may be options, as `-command` is in Tk. A body
  and an expression may not (`an option cannot be of the kind body`), as
  they run where the command is written.

The other lines of a description file:

| Line | What it describes | Where |
| --- | --- | --- |
| `include header` | a header the generated header and C file include for the C types the lines name; a name in `<>` is included as a system header | [What the build generates](#what-the-build-generates) |
| `type name ctype ?release?` | a type of references to C objects: `type lamp {lamp_t *} lamp_free`. A word `{l lamp}`, written after the `type` line in the same file, gives the function the object as a `lamp_t *` | [References to objects](#references-to-objects) |
| `struct name ctype {field kind} ...` | a C structure the scripts see as a global variable | [Structures in C](#structures-in-c) |
| `bind name ?subcommand? function ?word ...?` and `errors ...` | a command that calls a library function itself, with no function written for it, and how such functions report a failure | [Library functions](#library-functions) |
| `class name type`, `options name option ...`, `instance class subcommand ?word ...?` | instances at paths, as the widgets of Tk are, with the word kinds `new`, `given` and `@group` | [Instances](#instances) |
| `constructor class ?word ...?` | makes a class one of objects, which scripts make with `new` and `create` and script classes may derive from | [Objects of a class in C](#objects-of-a-class-in-c) |
| `callback class method ?word ...?` | a method C calls on the objects of the class | [Methods called from C](#methods-called-from-c) |
| `owner ctype ?member count? ?set?` and `field name ...` | the owner of the light contexts and of the calls from C, the object of the classes: where the variables of a class lie in it, which the methods read and write, and the fields they read | [Classes and objects from C](#classes-and-objects-from-c) |
| `declare name ?word ...?` | a declaration: a command a script file writes at its top level after a class, which tells a packing tool something about the class and never runs | [Declarations](#declarations) |
| `const name value` | a constant every file of a module compiled with the description sees. The value is a literal, or `$(...)` or `[expr {...}]` of numbers and the constants declared before it. The header has it as a macro, `TCL_ADC_NAME` for the prefix `tcl_adc_` | the reference, [Constants and enums](tcl-reference-en.md#constants-and-enums) |
| `enum name`, `enum name file`, `enum name {member number} ...` | an enum of numbers, a word kind C reads as `int32_t`, and its members. Members given to an enum declared before are constants too | the reference, [Constants and enums](tcl-reference-en.md#constants-and-enums) |

### Kinds of words

What each kind of word gives the C function:

| Kind | C type | What the function gets |
| --- | --- | --- |
| `any`, or no kind | `dgx_tcl_str_t` | the text: a pointer to the bytes of the value itself, its length, and a NUL after it. Nothing is copied; for a literal word of the script the bytes lie in flash. Valid until the command finishes, over all its entries |
| `bytes` | `dgx_tcl_bytes_t` | bytes: a pointer to them, their count, and a NUL after them, as `binary format` makes them or as a text gives them, each character from U+0000 to U+00FF one byte. Bytes and a text of ASCII are read where they lie; any other text gets bytes made for the call. A character above U+00FF is an error before the call, and in a literal word at build time. Valid until the command finishes, over all its entries; see [Bytes from C](#bytes-from-c) |
| `phrase` | `int32_t` | the number of a phrase in the module: a text the call has written as it is, which a program shows in the language it is set to. -1 for the empty text and for a word left out; see [Phrases](#phrases) |
| `int`, `float`, `bool` | `int32_t`, `float`, `bool` | the number, checked before the call; a literal word is checked at build time |
| `uint32` | `uint32_t` | an integer from -2147483648 to 4294967295 taken as 32 bits, as the operands of `<<<` and `>>>` are: a register, a mask |
| `int64` | `int64_t` | an integer of 64 bits: an `int64_t` of the script or any integer, see [Integers of 64 bits](tcl-reference-en.md#integers-of-64-bits) |
| `enum a b c` | an `enum` generated from the description | the number of the word in its list. A literal word is checked at build time; a wrong word is `bad atten "db7": must be db0, db2_5, db6, or db12` |
| `list` | `dgx_tcl_list_t` | a list, whose count and elements are read through calls, see [Values in C](#values-in-c). A literal word is parsed at build time, so `{a {b}c}` written in the script stops the build |
| `var` | `dgx_tcl_var_t` | a variable or a field of the caller, read by `dgx_tcl_var_get()` and written by `dgx_tcl_var_set()`. A global one may be kept and watched, see [Watching a variable](#watching-a-variable) |
| `body` | `dgx_tcl_body_t` | code the command asks to run in the variables of its caller, see [Pauses and bodies](#pauses-and-bodies). It is written in braces or has no substitution: `repeat 2 $b` is the build error `body of "repeat" must be in braces or have no substitution` |
| `script` | `dgx_tcl_script_t` | code for later, which `dgx_tcl_script_start()` runs as a new script at the global level. It lies in flash and may be kept |
| `callback` | `dgx_tcl_callback_t` | a command with words of its own, run later as a new script at the global level with one more word added at the end: the value of an event (`dgx_tcl_on_event()`) or a value the program gives (`dgx_tcl_callback_start()`, `_float()`, `_str()`). A slider with `-command {keep brightness}` runs `keep brightness 75`. The compiler checks that the command exists and takes that extra word, laying the words out as they will be laid out when it runs: each in its place, options only after `-options`. A callback cannot give a command its body or expression |
| `expr` | `dgx_tcl_expr_t` | an expression the command asks to evaluate in the variables of its caller, see [Pauses and bodies](#pauses-and-bodies); in braces or with no substitution, as a body |
| `value` | `dgx_tcl_value_t` | the value as it is. `dgx_tcl_value_keep()` keeps it past the call, `dgx_tcl_value_release()` releases it |
| `args` | `dgx_tcl_list_t` | the rest of the words, as a list |
| `args` of integers, `{xs args int}`, or of an enum of numbers, `{cs args color}` | `dgx_tcl_ints_t` | the rest of the words as integers: `items`, an array of `count` values of `int32_t`, `NULL` when there are none. A member name written as a literal becomes its number at build time; a word that comes from a substitution or from `{*}` is checked as an integer before the call. Valid until the command finishes, over all its entries |
| a type of the file, `lamp` | its C type, `lamp_t *` | the object of a reference, see [References to objects](#references-to-objects). A word that leads to no object of the type is an error before the call; a literal one stops the build: `expected reference to lamp but got "nothing"`. A word that may be left out gives `NULL` when it is left out or given as the empty string; its value of its own is a name, `{l lamp &porch}`. The path of an instance whose class has this type is accepted too |
| `new` and a class, `{path new label}` | `dgx_tcl_str_t` | the path of the instance the command makes, see [Instances](#instances); `{path {new label} {}}` may be left out |
| `given`, `{given given}` | `uint32_t` | which options and flags the call gave, one bit each. The call has no such word, see [Instances](#instances) |
| `proc` | `dgx_tcl_proc_t` | a procedure. A name written in the script is checked at build time against the procedures of the module and of its libraries. When the command runs, it is the procedure a call of that name would find then: a written name through its link, a substituted one by a search. `{target proc {}}` may be left out and then gives none. `dgx_tcl_jump()` runs the procedure in place of the one that called the command, `dgx_tcl_light_enter_proc()` runs it in a light context, and `dgx_tcl_proc_call()` calls it from C, see [Light contexts](#light-contexts) and [Procedures called from C](#procedures-called-from-c) |
| `method` | `dgx_tcl_proc_t` | a method of the class of the object. The name is written as it is, inside a method only, and is checked at build time as a method of that method's class or of a base class. When the command runs it leads to the method of the object's class, as `my` does. It is never left out, never an option, and the call has no `{*}`. `dgx_tcl_jump()` runs it, see [Classes and objects from C](#classes-and-objects-from-c) |
| `@` and an option group, `{option @label}` | an `enum` generated from the description | one of the option names of the group, `-text` or `-align`, as `cget` takes it |
| an enum of numbers, `{img image}` | `int32_t` | an integer; a member name written as a literal becomes its number at build time, see [Constants and enums](tcl-reference-en.md#constants-and-enums) in the reference |

Two files that describe the same command stop the build, and the error
names both files.

### Options of a command

An option is a word written literally in the script that matches an
option the description declares. A word that comes from a substitution
is always a value, and the words of `{*}` take the places of positional
words. So the compiler sorts the words out at build time, and nothing is
left to do when the script runs.

Only the words of `{*}` find their places when the script runs. A body,
an expression, a script and a callback are compiled where they are
written, so `{*}` may come before one only when that word of code is the
last word of the call and fills the last place of the command, as in
`repeat {*}$count {puts hi}`. Anywhere else the build stops with
`{*} cannot come before the body of "repeat" unless it is the last word`.

This removes a trap of Tcl. A command that looks for its options while
the script runs cannot tell an option from a value that happens to look
like one. In `tclsh`:

```tcl
set x -exact
switch $x a {puts A} default {puts D}    ;# error: extra switch pattern with no body
```

`switch` took the value of `x` for its option `-exact`, which is why Tcl
code writes `switch -- $x`. A command written in C and described as

```tcl
command label {text any} {-pad int 0} {-color any white}
```

shows the text in `label $text` even when the text is `-pad`.

Options kept in a variable go after the word `-options`. Every word after
it is a pair of an option and its value, sorted out when the script runs:

```tcl
set style {-pad 4 -color red}
label "Hello" -options {*}$style
```

- A flag takes a value there, true or false, so that the pairs form a
  dictionary: `-bold yes`.
- No command may have an option named `-options`; the description
  `{-options int 0}` stops the build.
- A command called by a name known only when the script runs has its
  words laid out then: each in its place, except those after `-options`,
  which are pairs. So `$cmd hi -options -pad 4` sets the option, and
  `$cmd hi -pad` is `wrong # args`.
- A path of an instance called that way, `$w configure -text hi`, takes
  its options as Tk does, see [Instances](#instances).
- The built-in commands keep the rules of Tcl 8.6: `puts -nonewline`,
  `lsort -integer`, and `switch -- $x` still needs its `--`.

### Declarations

A declaration tells a tool that packs the modules of a game something
about a class, in Tcl words that the compiler checks: what an event of an
actor leads to, or which methods the keys run on each turn. A `declare`
line describes it, with words written as for a command:

```tcl
enum event file
declare group {name new group} {args method}
declare on {event event} {from method group} {to method} {when enum now branch end}
declare pockets {n int}
```

A script file writes the declaration at its top level, after the class it
belongs to, which is the class made by the last `oo::class create` above
it:

```tcl
enum event hit fall
oo::class create kid {
    method run {} {}
    method rest {} {}
    method land {} {}
}
group runs run rest
on hit runs land now
pockets 4
```

Nothing of a declaration runs, and no C function has it: `dgx_tclc -H`
declares nothing for it. `dgx_tclc -p` writes a line for each declaration:
`declare`, the class, the name and the words, with a method as the number
of its procedure, a member of an enum and a word of `enum` as their
numbers, a number as it is and any other word as written. For the file
above:

```
declare kid group runs 0 1
declare kid on 0 runs 2 0
declare kid pockets 4
```

The kinds of the words of a declaration:

| Kind | What it is |
| --- | --- |
| `any`, or no kind | a word as written |
| `int` | a 32-bit integer |
| `enum a b c` | one of the words after `enum`, given as its number among them |
| an enum of numbers, `{e event}` | a member, given as its number |
| `method` | a method the class exports, its own or a base class's, given as its procedure |
| `{w method set}` | such a method, or a name of the set that a word of the kind `new` gave earlier in the file |
| `{w new set}` | a new name of the set, which the file gives once; not a name of a method of the class and not a number |
| a set, `{w group}` | a name of the set that the file gave earlier |
| `args`, `{args kind}` | the last word: the words left, each of its kind |

Rules, each checked at build time:

- A declaration stands only at the top level of a file
  (`pockets stands only at the top level of a file`), after a class
  (`pockets: a declaration is of the class oo::class create makes above it in the file, and there is none`).
- Its words are written literally:
  `a word of a declaration is written as it is, with no substitution`.
- The name of a declaration is not a command and not another
  declaration: `declare puts {n int}` stops the build with
  `"puts" is a core command and cannot be redefined`.
- In the description file, a set is introduced by a word of the kind
  `new` of a `declare` line that comes before the line that uses the set:
  `declare group` above comes before `declare on`, and the other order is
  `no word {name new group} of a declaration is described before`.
- In a script file, a name of the set is given once, by a word of the
  kind `new`, before the declarations that use it:
  `group "g" is given twice in the file`. A word that is neither a method
  nor a name of the set given earlier is
  `"nope" is no method of class "k" and no group of the file`.

### What the build generates

From each description file the build generates a header and a C file in
`build/dgx_tcl/<component>/`, and compiles the C file with the component
that declared the description file. `dgx_tclc -H adc.tcmd` does the same
by hand and writes `adc_tcl.h` and `adc_tcl.c`; `-o name` gives other
names. One command described in two description files of a build stops
it, and the error names both files.

The description files of a build share their enums of numbers and their
constants: a word of a command may be of an enum another file declares,
and a `const` may be computed from a constant of another file. The files
may come in any order. An engine describes its events, and the program
uses them in a command of its own:

```tcl
# engine.tcmd
prefix tcl_eng_
enum event {HIT 1} {FALL 2}
command send {e event}
```

```tcl
# game.tcmd
prefix game_
command strike {who enum kid guard} {e event}
```

`strike kid FALL` gives the function `game_strike()` the number 2, an
`int32_t`; the C enum with `TCL_ENG_EVENT_FALL` is in the header of
`engine.tcmd`. `dgx_tclc -H game.tcmd -c engine.tcmd` makes the files by
hand. Types, classes and option groups belong to their own file.

The header holds an `enum` for each word of the kind `enum`, the bits of
each word of the kind `given`, the classes of [instances](#instances), the
table of the commands, and a prototype for each command with its usage
above it:

```c
/* adc_tcl.h, made from adc.tcmd */
typedef enum
{
    TCL_ADC_ATTEN_DB0,
    TCL_ADC_ATTEN_DB2_5,
    TCL_ADC_ATTEN_DB6,
    TCL_ADC_ATTEN_DB12,
} tcl_adc_atten_t;

extern const dgx_tcl_commands_t tcl_adc_commands;

/* adc atten channel atten */
dgx_tcl_status_t tcl_adc_atten(dgx_tcl_call_t *call, int32_t channel, tcl_adc_atten_t atten);

/* adc read channel ?-samples value? */
dgx_tcl_status_t tcl_adc_read(dgx_tcl_call_t *call, int32_t channel, int32_t samples);
```

- The header includes the headers the `include` lines name, because its
  prototypes and the C file need the types declared there. A header of the
  program named in an `include` line that also includes the generated
  header therefore needs an include guard, `#pragma once`.
- For each `type` line the header declares the `dgx_tcl_type_t` of its
  references, named by the prefix, the type name and `_type`:
  `tcl_lamp_lamp_type`. The build checks that the C type is a pointer:
  `type h nvs_handle_t`, an integer on the ESP32, stops it with
  `the objects of the references &h, nvs_handle_t in nvs.tcmd, must be pointers`.
- Words of one name whose `enum` lists are all the same share one C
  `enum`, named by the prefix and the word name: `{m enum x y}` in two
  commands under `prefix u_` is `u_m_t`. When the lists differ, each
  word gets its own, named by its function and the word name:
  `u_a_m_t`, `u_c_m_t`, or `tcl_adc_atten_atten_t` for the word `atten`
  of `tcl_adc_atten()`.
- A parameter of a prototype is named as its word, with `_` after a name
  the headers it includes may take as a macro or a type: a keyword of C or
  C++ (`if_`, `while_`), a name that begins with `_`, which C keeps for
  itself, one that ends in `_t` (`int32_t_`), one without a lowercase
  letter (`NULL_`, `EOF_`), and `assert`, `errno`, `offsetof` and the
  `va_` macros. A lowercase macro of a header of the program that an
  `include` line names is the program's to keep clear of the names of its
  words.

The C file holds the table, `tcl_adc_commands`, which stays in flash, and
a small adapter for each command that lays out the words by their kinds
and calls the function. In a build that compiles scripts, the table holds
only the commands the scripts call or `KEEP` names, see
[Modules](#modules): the adapters of the others are
not generated, and the linker leaves their functions out. The header
still declares them all. The table keeps the signature of each
description, and a module compiled against it keeps the same signature.

### Command functions

A function gets the words in the order of the description, already
checked, and returns a status:

```c
dgx_tcl_status_t tcl_adc_read(dgx_tcl_call_t *call, int32_t channel, int32_t samples)
{
    adc_t *adc = call->ctx;
    ...
    return dgx_tcl_return_int(call, sum / samples);
}
```

- `call->tcl` is the interpreter, and `call->ctx` is the pointer given
  when the set was added: a screen for drawing commands, a bus, the state
  of a driver. `call->owner` is the owner of a light context that runs
  the command, `NULL` otherwise, see
  [Light contexts](#light-contexts). The other
  members are for [Pauses and bodies](#pauses-and-bodies).
- `dgx_tcl_return_int()`, `_int64()`, `_float()`, `_bool()`, `_str()`, `_bytes()`,
  `_value()` and `_struct()` set the result, each replacing the result set before. A
  list is built element by element, see [Values in C](#values-in-c).
  Without a result, the result is the empty string. Each of these calls
  returns `DGX_TCL_OK`, or `DGX_TCL_ERROR` with the error `out of memory`
  set, so a command may return what they return.
- `dgx_tcl_error(call, text, len)` raises an error. `catch` intercepts
  it; when nothing does, the program gets the message with the place in
  the script.
- `dgx_tcl_errorf(call, "no such channel %d", (int)channel)` formats the
  message itself, without stdio. It takes what `printf` takes: flags,
  widths, precisions, `*`, and length modifiers such as `l` and `z`.
  `%d %i %u %x %X %o %s %p %%` come out as `printf` writes them, `%c` is a
  Unicode character, and `%f %e %g` write a float as Tcl writes one: the
  precision is accepted but not used. The C compiler checks the arguments
  against the format, as it does for `printf`. On the ESP32 `int32_t` is a
  `long`, so an `int32_t` goes to `%d` cast to `int`, as `(int)channel`
  above, or to `"%" PRId32`.
- `dgx_tcl_error_code(call, message, "ESP_ERR", "ESP_ERR_TIMEOUT", 263)`
  raises an error of a library whose `-errorcode` is three words: the
  class of the codes, the name of this code and its number,
  `ESP_ERR ESP_ERR_TIMEOUT 263`. Tcl's system errors give a message where
  this gives the number, `POSIX ENOENT {no such file or directory}`; the
  codes of ESP-IDF have names but no messages. With `message` NULL the
  message of the error is the name.

All three error calls return `DGX_TCL_ERROR`, for the command to return.
They set the message where the result goes: a command that returns
`DGX_TCL_OK` after one of them has the message for its result. The calls
that read values, [Values in C](#values-in-c), set nothing there.

### Text from C

The calls that take text from C, such as `dgx_tcl_return_str()`,
`dgx_tcl_error()`, an element added to a list or a write to a variable,
take a pointer and a length. `DGX_TCL_LIT()` gives both for a string
literal and marks the text as constant:

```c
return dgx_tcl_return_str(call, DGX_TCL_LIT("ok"));
return dgx_tcl_error(call, DGX_TCL_LIT("no such channel"));
```

`DGX_TCL_LIT("ok")` expands to `"ok", DGX_TCL_CONST(sizeof("ok") - 1)`,
and `DGX_TCL_CONST(len)` sets the top bit of the length. Constant text is
not copied and takes no memory: the value holds the pointer and the
length in its own cell.

The mark is a promise:

- The text lives as long as the interpreter: a string literal or a
  `static const` array.
- A NUL follows the text. The byte after the text is read, so a text with
  no NUL after it is read past its end. The interpreter notices only a
  length shorter than the text, where the byte at that place is not a
  NUL; such a text is copied like any other, and so is a text longer than
  16 MB.
- A buffer on the stack must never be marked. It is gone when the
  function returns while the value still points to it, and the script
  then reads whatever the stack holds there later.

Text that is not constant is passed with its plain length and copied:
`dgx_tcl_return_str(call, buf, len)`.

Text that comes into C the other way, a word of the kind `any`, is not
copied either: `dgx_tcl_str_t` points to the bytes of the value, which
for a literal word of the script lie in flash.

### Bytes from C

A text is UTF-8: `\xff` in a script is the character U+00FF, two bytes
`C3 BF`, and a word of the kind `any` gets those two. A bus, a radio or a
file of data trades in bytes, and for them there are values of bytes, as
the byte arrays of Tcl 8.6: each character from U+0000 to U+00FF is one
byte. `binary format` makes them, `binary scan` reads them, and
`binary encode` and `binary decode` turn them into hex or base64 and back,
see [binary](tcl-reference-en.md#binary) in the reference.

A word of the kind `bytes` gets them as a `dgx_tcl_bytes_t`, a pointer and
a count, with a NUL after them. Bytes are read where they lie, and so is
a text whose characters are all below U+0080, which is its own bytes: a
literal `{AT+GMR}` in flash. A text with a character from U+0080 to
U+00FF, `\xe9`, gets bytes made of it for the call; a character above,
`€`, is the error
`expected byte sequence but character 0 was '€' (U+0020AC)`, with the
`-errorcode` `TCL VALUE BYTES`.

`dgx_tcl_return_bytes(call, data, len)` makes bytes the result, copied,
and `dgx_tcl_append_bytes()` adds them to the result as an element. A
value of N bytes takes about N bytes of memory, a header of 24 bytes on
a chip besides. Its text is made only when a script reads it as text, as
`string toupper` does, and is kept then: one or two bytes
for each byte, two from `0x80` on. `string length`, `index`, `range`,
`equal`, `compare`, `puts` and `append` of bytes to bytes read the bytes
themselves and make no text.

A temperature sensor on an I2C bus, whose device the program gives as
the `ctx` of the set:

```tcl
prefix tcl_sensor_
command sensor write {data bytes}
command sensor read {count int}
```

```c
dgx_tcl_status_t tcl_sensor_write(dgx_tcl_call_t *call, dgx_tcl_bytes_t data)
{
    esp_err_t err = i2c_master_transmit(call->ctx, data.data, data.len, 50);
    return err == ESP_OK ? DGX_TCL_OK : dgx_tcl_error_code(call, NULL, "ESP_ERR", esp_err_to_name(err), err);
}

dgx_tcl_status_t tcl_sensor_read(dgx_tcl_call_t *call, int32_t count)
{
    uint8_t buf[32];
    if (count < 0 || count > (int32_t)sizeof buf) return dgx_tcl_errorf(call, "bad count %d", (int)count);
    esp_err_t err = i2c_master_receive(call->ctx, buf, (size_t)count, 50);
    if (err != ESP_OK) return dgx_tcl_error_code(call, NULL, "ESP_ERR", esp_err_to_name(err), err);
    return dgx_tcl_return_bytes(call, buf, (size_t)count);
}
```

```tcl
sensor write [binary format c 0]
binary scan [sensor read 2] S raw
puts [expr {($raw >> 4) * 0.0625}]
```

### Phrases

A word of the kind `phrase` is a text for people that the program
translates. A call has it written as it is, the function gets its number
in the module, and `dgx_tclc` lists the phrases, for a tool of the build
to find their translations:

```tcl
prefix tcl_talk_
command say {text phrase} {-hint phrase}
```

```tcl
oo::class create guard {
    method greet {} { say "Halt!" -hint "Put the sword away" }
}
```

```c
dgx_tcl_status_t tcl_talk_say(dgx_tcl_call_t *call, int32_t text, int32_t hint);
```

`dgx_tclc -P phrases.txt`, with the other options of the module, writes a
line for each phrase, a Tcl list of five elements: its number, the class,
the text, and the file and the line of the first call that has it:

```
0 guard Halt! main/guard.tcl 2
1 guard {Put the sword away} main/guard.tcl 2
call guard say main/guard.tcl 2 {text 0 hint 1} {}
```

After the phrases comes a line for each call that has one, a list of
seven elements: `call`, the class, the command, the file, the line, and
two lists of names and values. The first has the words of the kind
`phrase` and their numbers, so a tool knows which phrases go together, as
the singular and the plural of a text do. The second has the other words
that are written as they are, but for scripts, bodies, expressions and
callbacks:

```tcl
command tell {who role} {text phrase} {plural phrase {}} {-loud}
```

```tcl
tell guard "{hp} minute" "{hp} minutes" -loud
```

```
call {} tell main/guard.tcl 7 {text 2 plural 3} {who 1 loud 1}
```

- A command with a subcommand is one element, `{actor tell}`. An option
  has its name without the `-`, a flag the value 1, a member of an enum of
  numbers its number, and `args` a list of its words.
- A word left out, or one known only when the script runs, is in neither
  list. A call whose phrases are all the empty text has no line.
- Each call has a line of its own, in the order they are compiled.

- The class is that whose method or constructor has the call, a script
  for later in it included; the empty string outside of classes. The same
  text in one class is one phrase, and in two classes it is two, as a
  translation may differ by who says it.
- The numbers go from 0 in the order the compiler meets the phrases, so
  they may change with any change of the scripts: the list and the module
  come from one run of `dgx_tclc`.
- A call has the number and not the text. The program keeps the texts
  itself, as many languages as it needs.
- -1 is the empty text and a word left out, `{yes phrase {}}` or an
  option. No other value of its own can be given to the word.

A text the build cannot list is an error of the build: one with a
substitution, `say "Halt, $name!"`, and any call of such a command with
`{*}` or `-options`. A callback and `tailcall` cannot call such a
command. A command named only when the script runs, `$cmd "Halt!"`, gives
the error as it runs, and so does a text compiled on the chip. A phrase
with a value in it is given in parts: the phrase with a mark for the
value, and the value as a word of its own.

### Adding a set

A component declares its description file in its `CMakeLists.txt`, after
`idf_component_register()`, and says who adds its set:

```cmake
dgx_tcl_commands(lamp.tcmd)                         # dgx_tcl_init() adds it, with no ctx
dgx_tcl_commands(gpio.tcmd INIT dgx_tcl_gpio_init)  # dgx_tcl_init() calls the function, which adds it
dgx_tcl_commands(adc.tcmd MANUAL)                   # the program adds it
```

In a build that compiles scripts, `dgx_tcl_init()` adds each set whose
commands the scripts call, from a list the build makes.

- A set with no `ctx` needs nothing more.
- The function `INIT` names, `dgx_tcl_status_t function(dgx_tcl_t *tcl)`,
  sets up what the set needs and adds it with a `ctx` of its own. Every
  `dgx_tcl_init()` of the program calls it, once for each interpreter.
- A `MANUAL` set is for the program to add, as a set that needs a pointer
  of the program must be, with one call per set:

  ```c
  dgx_tcl_add_commands(&tcl, &tcl_adc_commands, ctx);
  ```

- A set none of whose commands the scripts call is not added, and its
  function is not called: the firmware holds nothing of it.
- A set added twice, by the build and by the program, is refused the
  second time, and the error function of the configuration is told:
  `commands not added: there is already the command "adc atten"`.
- A program without needs, which loads its modules from elsewhere, adds
  every set itself.

`dgx_tcl_add_commands()` returns `DGX_TCL_ERROR` and adds nothing when
there is no memory, when a command of the set already exists, from
another set or as a procedure, when it has the name of an object the
scripts made, when a class of the set has the name of a
class of another set, when the subcommands of a class are out of the
order of their names or not its own, or when a table out of the order of
names has more than 65535 commands. The error function is told which.
The table must stay where it is as long as the interpreter lives.

`dgx_tcl_commands()` needs CMake 3.19 or later and `DGX_ENABLE_TCL`,
comes after `idf_component_register()`, and takes `INIT function` or
`MANUAL`, not both, and `OLD` with files, see
[Changing the commands of a set](#changing-the-commands-of-a-set); each of these mistakes stops the configure step with
a message that says so.

An extension may give a function of its own that adds its set and sets up
what it needs, as `adc_tcl_init()` does in [An extension](#an-extension).
A set that waits for events takes its event numbers there, with
`dgx_tcl_events()`. The scripts are compiled against the same
descriptions, so a misspelt command, a wrong number of words, or a
literal word that is not a number or not a word of the enum stops the
build with the file and the line:

```
t.tcl:1: unknown or ambiguous subcommand "reed": must be atten, or read
t.tcl:1: wrong # args: should be "adc read channel ?-samples value?"
t.tcl:1: expected integer but got "x"
t.tcl:1: bad atten "db7": must be db0, db2_5, db6, or db12
```

A set takes no RAM for each of its commands. The interpreter finds a
command by its name in the table of the set, which stays in flash, and
keeps one record of 24 bytes for the whole set. A loaded module keeps
8 bytes for each command written in C that it calls. The table
`dgx_tclc -H` generates is in the order of the names, and a command is
found in it by binary search; a table written by hand in another order
costs 2 more bytes for each command.

### Changing the commands of a set

A module holds the words of its calls already laid out by the descriptions
it was compiled with, so a program whose descriptions have changed since
refuses it. When modules come apart from the program, in a
[pack](#a-module-from-a-pack) or from a file, keep the description file of
each version whose modules are to go on running, and name them all after
`OLD`:

```cmake
dgx_tcl_commands(adc.tcmd OLD 1.0/adc.tcmd 1.2/adc.tcmd)
```

The table of the set then also holds the old description of each command
that has changed. A module compiled with it is loaded, and at each call its
words are laid out anew for the function as it is now: the function knows
nothing of the old description. A call compiled with the present
description takes no more time than before.

These changes keep the old modules running:

- a new command, subcommand, class, type, structure or field of a
  structure;
- a new option, and a new word that may be left out after the others in
  their places, but not in a command that ends with `args`. An old module
  gets the default of the new word;
- a word that had to be given and may now be left out;
- a new word of an enum, and its words in another order;
- a new default: an old module keeps the default it was compiled with;
- the options in another order, and another name of a word in its place;
- a word of the kind `int` that is a `float` now, and one of the kinds
  `any`, `int`, `float`, `list`, `bytes` or a reference that is a `value`
  now;
- a word of the kind `given` added or taken away. A module compiled without
  it does not tell which options its call gives: an option then counts as
  given when its value differs from its default;
- a new member of an enum of numbers, and a new field of the owner after
  the others.

Any other change stops the build with the names of the command and of the
word, as here for a word that has become an integer:

```
adc.tcmd:4: the command "adc read" does not take the calls of modules compiled with 1.0/adc.tcmd:4: the word "samples" was float and is int now
```

Give the command with the other words a new name, and leave the old one.
What the function does with its words is not checked.

- The old descriptions take flash only in a firmware that may get modules
  from elsewhere: one with a need that has `KEEP` or `ROMFS`, or with no
  needs at all. Only the commands the firmware keeps have them. A changed
  command takes 24 bytes there, 16 for each word it had, its texts and a
  small adapter, and an old call needs 8 bytes of the stack for each word
  the command has now.
- An old file is read alone and needs nothing but the lines it had; it
  makes no header, and its `include`, `prefix` and `functions` are not used.
- A command waiting for something is entered with the words laid out anew
  each time, so a function keeps no pointer to them between its entries, as
  in any other call.

### Tables written by hand

`dgx_tclc -H` writes the tables of a set from its description file, see
[What the build generates](#what-the-build-generates). A program may
write one by hand with the types of `dgx_tcl.h`; the tables lie in flash.

| Type | What it holds |
| --- | --- |
| `dgx_tcl_commands_t` | the set: `commands` and `count`, the classes of its instances, `classes` and `nclasses`, its `owner`, and `old`, the descriptions its commands had before, up to one whose name is `NULL`; what a set does not have it leaves zero |
| `dgx_tcl_command_t` | a command: `name`, `sub`, the subcommand or `NULL` for none, its words, `words` and `nwords`, at most `DGX_TCL_WORDS_MAX` (64), `fn`, its adapter, and `sig`, the signature of the description, which a module compiled against the description keeps |
| `dgx_tcl_word_t` | a word: `name`, without the `-` of an option; `def`, the value of a word that may be left out, as text, `NULL` for the zero of its kind; `kind`; `flags`; and by the kind `values` and `nvalues`, the words of an enum, each followed by a NUL, `type`, the type of a reference, or `cls`, the class of the kinds `DGX_TCL_NEW` and `DGX_TCL_SELF` |
| `DGX_TCL_WORD_OPTIONAL`, `DGX_TCL_WORD_OPTION`, `DGX_TCL_WORD_FLAG`, `DGX_TCL_WORD_INTS` | the bits of `flags`: the word may be left out; it is `-name value`, anywhere among the words; it is `-name` alone, a bool; a word of the kind `args` whose words are integers, given to the function as `dgx_tcl_ints_t` |
| `dgx_tcl_adapter_t` | `dgx_tcl_status_t fn(dgx_tcl_call_t *call, const dgx_tcl_value_t *words)`: reads the words the executor laid out, one for each word of the description in its order, and calls the function of the command |
| `dgx_tcl_class_t`, `dgx_tcl_callback_line_t` | a class of instances or of objects, see [Instances](#instances) and [Classes in C](#classes-in-c) |
| `dgx_tcl_struct_t`, `dgx_tcl_field_t`, `dgx_tcl_field_kind_t` | a structure in C and its fields, `DGX_TCL_FIELD_INT8` to `DGX_TCL_FIELD_STRING`, see [Structures in C](#structures-in-c) |

`dgx_tcl_kind_t`, the kind of a word, is named as in the description file,
see [Kinds of words](#kinds-of-words):

| Kind | In the description file |
| --- | --- |
| `DGX_TCL_ANY`, `DGX_TCL_INT`, `DGX_TCL_FLOAT`, `DGX_TCL_BOOL`, `DGX_TCL_UINT32`, `DGX_TCL_INT64` | `any` or no kind, `int`, `float`, `bool` and a flag, `uint32`, `int64` |
| `DGX_TCL_ENUM`, `DGX_TCL_LIST`, `DGX_TCL_ARGS`, `DGX_TCL_VALUE`, `DGX_TCL_VAR` | `enum`, `list`, `args`, `value`, `var` |
| `DGX_TCL_BODY`, `DGX_TCL_SCRIPT`, `DGX_TCL_EXPR`, `DGX_TCL_CALLBACK` | `body`, `script`, `expr`, `callback` |
| `DGX_TCL_REF`, `DGX_TCL_NEW`, `DGX_TCL_SELF` | a type of the file, `new` and a class, the first word of a subcommand of a class |
| `DGX_TCL_GIVEN`, `DGX_TCL_PROC`, `DGX_TCL_METHOD`, `DGX_TCL_BYTES`, `DGX_TCL_PHRASE` | `given`, `proc`, `method`, `bytes`, `phrase` |

An adapter reads each word by its kind with the calls below and passes it
to the function of the command. They are for adapters, generated or
written by hand, not for a program:

| Call | Gives |
| --- | --- |
| `dgx_tcl_word_int(w)`, `_uint32(w)`, `_int64(w)`, `_float(w)`, `_bool(w)` | the number of a word of the kind `int`, `uint32`, `int64`, `float`, `bool` or a flag; `dgx_tcl_word_int(w)` also the number of a word of the kind `phrase` |
| `dgx_tcl_word_enum(w)` | the number of the word of an enum in its list, an `int` |
| `dgx_tcl_word_str(w)`, `dgx_tcl_word_path(w)` | the text of a word of the kind `any`; the path of the instance a word of the kind `new` makes, both `dgx_tcl_str_t` |
| `dgx_tcl_word_bytes(w)` | a word of the kind `bytes`, `dgx_tcl_bytes_t` |
| `dgx_tcl_word_list(w)` | a word of the kind `list` or `args`, `dgx_tcl_list_t` |
| `dgx_tcl_word_ints(w)` | a word of the kind `args` of integers, `dgx_tcl_ints_t` |
| `dgx_tcl_word_value(w)`, `_body(w)`, `_script(w)`, `_expr(w)`, `_callback(w)` | a word of the kind `value`, `body`, `script`, `expr`, `callback`, as its C type |
| `dgx_tcl_word_var(call, w)` | a word of the kind `var`, `dgx_tcl_var_t`, which the call finds in the variables of its caller |
| `dgx_tcl_word_proc(call, w, &proc)` | a word of the kind `proc` in `proc`, found as a call of the name would find it when the command runs; none when it may be left out and is, or is the empty string. A name no procedure has is the error `"x" isn't a procedure`, set in the call, and the adapter returns `DGX_TCL_ERROR` before it calls the function |
| `dgx_tcl_word_ref(w)` | the object of a reference or of a word of the kind `self`, `void *`; `NULL` for one left out or the empty string, and on a later entry of a command whose instance was destroyed meanwhile |

## Values in C

A word of the kind `list` or `value`, and an element of a list, are read
through calls that report a wrong value with the error Tcl gives, so a
command checks nothing by hand. The calls that read values and build a
list as the result:

| Call | What it does |
| --- | --- |
| `dgx_tcl_list_count(list)` | the number of elements; 0 for a value that is not a list |
| `dgx_tcl_list_item(list, i)` | element `i` as a `dgx_tcl_value_t`, valid as long as the list; the empty string past the end |
| `dgx_tcl_list_int(call, list, i, &n)`, `_int64()`, `_float()`, `_bool()` | element `i` as a number; a text that is not one is `expected integer but got "x"`. A boolean is read as Tcl reads one: a number, `true`, `no`, `on` and the like |
| `dgx_tcl_value_int(call, value, &n)`, `_int64()`, `_float()`, `_bool()` | a value as a number, the same way as a word of that kind |
| `dgx_tcl_value_str(call, value, &str)` | the text of a value, as a `dgx_tcl_str_t` |
| `dgx_tcl_value_bytes(call, value, &bytes)` | a value as bytes, as a word of the kind `bytes` gets it, see [Bytes from C](#bytes-from-c): bytes and a text of ASCII where they lie, bytes made of any other text valid until the entry ends; a character above U+00FF is an error |
| `dgx_tcl_value_list(call, value, &list)` | a value as a list. A value that is a list already is read where it lies; a list made from text is valid until the entry ends. A text that is not a list is the error of Tcl, such as `unmatched open brace in list` |
| `dgx_tcl_dict_get(call, value, key, &item)` | the value of a key of a dictionary, or of a field of a structure, which is read as one; a missing key is `key "x" not known in dictionary` |
| `dgx_tcl_dict_int(call, value, key, &n)`, `_int64()`, `_float()` | the same, as a number |
| `dgx_tcl_dict_exists(call, value, key)` | whether the key is there; `false` for a value that is not a dictionary, with no error |
| `dgx_tcl_append_int(call, n)`, `_int64()`, `_float()`, `_str()`, `_bytes()`, `_value()` | adds an element to the result, which becomes a list. A result set before as a text that is not a list cannot take one: that is the error of Tcl |
| `dgx_tcl_value_keep(tcl, value)`, `dgx_tcl_value_release(tcl, &value)` | keeps a value past the command, and releases it. Releasing leaves the empty string in its place, so releasing twice does nothing; when the value was the last to refer to an object, the object is released through its type. A body, a script and a callback are kept by their member `value` |
| `dgx_tcl_var_get(call->tcl, var, &value)`, `dgx_tcl_var_int()`, `_int64()`, `_float()`, `_bool()`, `_str()` | reads a variable of the caller, local or global, or a field, with the errors of Tcl's `set`: `can't read "x": no such variable` |
| `dgx_tcl_var_set(call->tcl, var, value)`, `_set_int()`, `_set_int64()`, `_set_float()`, `_set_str()` | writes it, with the errors of Tcl's `set`; a watch of it is told, and a linked variable checks the value |
| `dgx_tcl_var_keep(call, &var)`, `dgx_tcl_var_release(tcl, &var)` | keeps a global variable, or a field of one, past the command, and releases it; a local variable cannot be kept |

- A call that takes `call` returns `DGX_TCL_OK`, or `DGX_TCL_ERROR` with
  the error already set, and the command returns that as it is.
- A call that reads, a value, an element, a key, a reference or a
  variable, leaves the result as it was. The error of a read that fails
  waits in the call, and is the message of the command when the command
  returns `DGX_TCL_ERROR` with nothing set since, its `-errorcode` with
  it. Once the command sets or appends to its result, raises an error of
  its own, or returns any other code, the error of the read is gone. So a
  command may try a word as a number and, when it is none, go on another
  way, building its result as if the read had never been made.
- A value read is valid while the command runs. A value one of these
  calls makes, the text of a number, a list parsed from a text or the
  value of a variable, is valid until the entry ends.
- The calls on variables take the interpreter, `call->tcl`, so that the
  program can use them outside a command too, see
  [Watching a variable](#watching-a-variable). Inside a command they
  keep their error in its call, as the other calls do: a read as the
  reads above, a write as the error of the command.
- A variable is looked up in the variables of the caller only by the call
  of the command it was given to, on any of its entries. Any other
  command, or a later call of the same one, gets the error
  `a variable given to another command cannot be used here unless it is kept`.
  A variable kept by `dgx_tcl_var_keep()` can be used at any time, until
  `dgx_tcl_var_release()`.
- Every call of the interpreter is made in its task.

Two commands of a set `util.tcmd` show the calls at work:

```tcl
prefix tcl_util_
command stats {values list}
command dist  {a value} {b value}
```

```c
/* stats {1 5 3} gives 1 5 3.0: the least, the greatest and the mean */
dgx_tcl_status_t tcl_util_stats(dgx_tcl_call_t *call, dgx_tcl_list_t values)
{
    const size_t count = dgx_tcl_list_count(values);
    if (count == 0) return dgx_tcl_error(call, DGX_TCL_LIT("no values"));
    int32_t least = INT32_MAX, most = INT32_MIN;
    float   sum   = 0;
    for (size_t i = 0; i < count; i++) {
        int32_t v;
        if (dgx_tcl_list_int(call, values, i, &v) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (v < least) least = v;
        if (v > most) most = v;
        sum += v;
    }
    if (dgx_tcl_append_int(call, least) != DGX_TCL_OK || dgx_tcl_append_int(call, most) != DGX_TCL_OK
        || dgx_tcl_append_float(call, sum / count) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

/* dist {x 0 y 0} {x 3 y 4} gives 5.0: a structure and a dictionary are read alike */
dgx_tcl_status_t tcl_util_dist(dgx_tcl_call_t *call, dgx_tcl_value_t a, dgx_tcl_value_t b)
{
    float ax, ay, bx, by;
    if (dgx_tcl_dict_float(call, a, "x", &ax) != DGX_TCL_OK || dgx_tcl_dict_float(call, a, "y", &ay) != DGX_TCL_OK
        || dgx_tcl_dict_float(call, b, "x", &bx) != DGX_TCL_OK || dgx_tcl_dict_float(call, b, "y", &by) != DGX_TCL_OK)
        return DGX_TCL_ERROR;
    return dgx_tcl_return_float(call, hypotf(bx - ax, by - ay));
}
```

```tcl
puts [stats {1 5 3}]
puts [dist {x 0 y 0} {x 3 y 4}]
catch {stats {1 x}} e; puts $e
catch {dist {x 3} {x 0 y 0}} e; puts $e
set bad "a {b"
catch {stats $bad} e; puts $e
```

```
1 5 3.0
5.0
expected integer but got "x"
key "y" not known in dictionary
unmatched open brace in list
```

## Pauses and bodies

A command written in C never runs a body, never waits and never runs the
scripts inside a call of its function: `dgx_tcl_step()` and
`dgx_tcl_deinit()` called from the function are refused, and the error
function of the configuration is told why. The function asks for what it
needs by what it returns, a request, and when the request is done the
interpreter calls the same function again with the same words:

```c
return dgx_tcl_wait_ms(call, ms);                    /* call again in ms milliseconds */
return dgx_tcl_wait_event(call, event, timeout_ms);  /* call again when the event comes; a negative timeout waits for ever */
return dgx_tcl_yield(call);                          /* call again at the next turn, after the other ready scripts */
return dgx_tcl_run(call, body);                      /* call again when the body has run */
return dgx_tcl_eval(call, expr);                     /* call again when the expression has been evaluated */
```

Each call of the function is an entry. On each entry the function finds
in `call`:

| Member | What it holds |
| --- | --- |
| `entry` | the number of the entry: 0 the first time, 1 after the first request, and so on up to 65535, where it stays. `DGX_TCL_ENTRY_CANCEL` when the script ends while the command waits: the function releases what it holds, and its result is not used |
| `state` | a word the command keeps between its entries, a number or a pointer; 0 at first. The only member the function writes |
| `value` | after `dgx_tcl_wait_event()`: the value of the event |
| `expired` | after a wait with a time limit: true when the time ran out first |
| `code` | after `dgx_tcl_run()` or `dgx_tcl_eval()`: how the body or the expression ended, `DGX_TCL_OK`, `DGX_TCL_ERROR`, `DGX_TCL_RETURN`, `DGX_TCL_BREAK` or `DGX_TCL_CONTINUE` |
| `result` | after `dgx_tcl_run()` or `dgx_tcl_eval()`: the result, or the message of the error, valid during this entry |

The `dgx_tcl_call_t` belongs to the interpreter and is valid during the
entry, so the function keeps no pointer to it.

- The result of the command is the one its last entry sets, or the empty
  string: a result set before a request is dropped.
- While a command waits, the other scripts run. The C stack holds nothing
  of a waiting script, so a script may pause anywhere, inside a body that
  a command written in C runs as well.
- The words of the command stay valid until it finishes, over all its
  entries.
- A body and an expression run in the variables of the caller of the
  command: the locals of the procedure the call is written in, or the
  global variables at the global level. A body compiled in a procedure
  runs only in a call of that procedure: one kept and given to another
  command makes `dgx_tcl_run()` return `DGX_TCL_ERROR` with the error
  set.
- A body that the call left out, of a word `{body body {}}`, runs
  nothing: the command is called again as after a body that ended at
  once.

A DS18B20 thermometer takes 750 ms to convert a temperature at 12 bits.
`temp read` starts the conversion, waits, and reads the result on its
second entry. The sensor is the only one on a
[1-Wire bus](https://components.espressif.com/components/espressif/onewire_bus)
of ESP-IDF, which the program gives as `ctx`:

```tcl
prefix tcl_temp_
command temp read
```

```c
dgx_tcl_status_t tcl_temp_read(dgx_tcl_call_t *call)
{
    onewire_bus_handle_t bus = call->ctx;
    uint8_t              pad[9];
    /* the script ended during the wait: the sensor finishes on its own, and nothing is held */
    if (call->entry == DGX_TCL_ENTRY_CANCEL) return DGX_TCL_OK;
    if (call->entry == 0) {
        /* to every sensor on the bus: convert the temperature */
        if (onewire_bus_reset(bus) != ESP_OK || onewire_bus_write_bytes(bus, (const uint8_t[]){0xCC, 0x44}, 2) != ESP_OK)
            return dgx_tcl_error(call, DGX_TCL_LIT("no sensor on the bus"));
        return dgx_tcl_wait_ms(call, 750);
    }
    /* 750 ms later: the scratchpad, with the temperature in its first two bytes, in 1/16 of a degree */
    if (onewire_bus_reset(bus) != ESP_OK || onewire_bus_write_bytes(bus, (const uint8_t[]){0xCC, 0xBE}, 2) != ESP_OK
        || onewire_bus_read_bytes(bus, pad, sizeof pad) != ESP_OK)
        return dgx_tcl_error(call, DGX_TCL_LIT("no sensor on the bus"));
    return dgx_tcl_return_float(call, (int16_t)(pad[1] << 8 | pad[0]) / 16.0f);
}
```

`puts "[temp read] °C"` prints, say, `21.5 °C`, and the task of the
program does its other work during the 750 ms.

A command with a body, `repeat n body`, runs the body n times and handles
`break` and `continue` as `for` does:

```tcl
command repeat {count int} {body body}
```

```c
dgx_tcl_status_t tcl_util_repeat(dgx_tcl_call_t *call, int32_t count, dgx_tcl_body_t body)
{
    if (call->entry > 0) {                    /* the body has just run */
        if (call->code == DGX_TCL_BREAK) return DGX_TCL_OK;
        if (call->code != DGX_TCL_OK && call->code != DGX_TCL_CONTINUE) return call->code; /* an error goes on up */
    }
    if (count <= 0 || call->state >= (uintptr_t)count) return DGX_TCL_OK;
    call->state++;
    return dgx_tcl_run(call, body);
}
```

Returning `call->code` without setting a result passes an error, or the
`return` of a procedure, on to the caller as it came: its message, its
chain of calls and its `-errorcode`. The body pauses as freely as any
other code:

```tcl
repeat 3 {
    gpio set 2 1
    after 100
    gpio set 2 0
    after 100
}
```

## Events of a set

A command makes a callback the handler of an event by what it returns,
too:

```c
return dgx_tcl_on_event(call, event, callback);
```

- Each time the event comes and no script waits for it, the callback runs
  as a new script at the global level, with the value of the event added
  as its last word and the stack of `dgx_tcl_config_t::stack_cells`.
- While the handler runs, the events for it are kept as one, the last,
  which starts it again when it ends.
- A new handler of the same event replaces the old one, and the empty
  list takes the handler away.
- A callback that is not a list, or no memory, makes
  `dgx_tcl_on_event()` return `DGX_TCL_ERROR` with the error set.

A set takes its event numbers with `dgx_tcl_events()` when it is added,
and its interrupt posts the events to the interpreter itself. A set of
buttons, with an event for each pin:

```c
static dgx_tcl_t *buttons_tcl;
static uint32_t   buttons_first; /* the event of pin n is buttons_first + n */

/* in IRAM, for an interrupt service installed with ESP_INTR_FLAG_IRAM: it reads the level from the register itself */
static void IRAM_ATTR button_changed(void *arg)
{
    const uint32_t pin = (uintptr_t)arg;
    dgx_tcl_post_from_isr(buttons_tcl, buttons_first + pin, gpio_ll_get_level(&GPIO, pin));
}

/* when the set is added */
buttons_tcl   = tcl;
buttons_first = dgx_tcl_events(tcl, GPIO_NUM_MAX);
```

`dgx_tcl_post_from_isr()` is always inlined, so such an interrupt calls
nothing in flash. The `gpio` set of DGX works this way, with an event for
each edge of each pin, see
[The gpio, dgx, romfs and vector sets](#the-gpio-dgx-romfs-and-vector-sets).

The program adds the set and changes nothing else: its loop passes the
events of every set the same way, see
[Running scripts](#running-scripts).

## Watching a variable

A word of the kind `var` may outlive the call. `dgx_tcl_var_keep()` keeps
a global variable, or a field of one, and
`dgx_tcl_watch(&tcl, var, fn, ctx)` has `fn` called after each write of
it. This is how a command binds a meter on the screen to a variable of
the script:

```tcl
command show {name var}
```

```c
typedef struct
{
    dgx_tcl_var_t var; /* the variable shown, kept */
    /* ... the program's own meter */
} meter_t;

static void level_changed(dgx_tcl_t *tcl, dgx_tcl_var_t var, void *ctx)
{
    int32_t level;
    if (dgx_tcl_var_int(tcl, var, &level) == DGX_TCL_OK) meter_draw(ctx, level); /* the program's own */
}

dgx_tcl_status_t tcl_util_show(dgx_tcl_call_t *call, dgx_tcl_var_t var)
{
    meter_t *meter = call->ctx;
    /* a local variable cannot be kept: the error says so */
    if (dgx_tcl_var_keep(call, &var) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* the variable shown before, if any, is released */
    dgx_tcl_var_release(call->tcl, &meter->var);
    meter->var = var;
    return dgx_tcl_watch(call->tcl, var, level_changed, meter);
}
```

After `show level`, every write of `level` redraws the meter:

```tcl
set level 1
show level
set level 2               ;# meter_draw 2
incr level                ;# meter_draw 3
append level 0            ;# meter_draw 30
unset level               ;# called; the variable reads as none
proc p {} {global level; set level 8}
p                         ;# meter_draw 8
proc local {} {set x 1; show x}
local                     ;# error: can't keep "x": only a global variable, or a field of one, can be kept
```

- The writes that call `fn` are those of `set`, `incr`, `append`,
  `lappend`, the commands of `dict` and of lists that write a variable,
  `foreach` and `scan`, of a variable that stands for it through `global`
  or `upvar`, of a command written in C, and of the program itself
  through `dgx_tcl_var_set()`.
- `unset` is a write too, after which the variable reads as none.
- A field is written when it is written alone and when its whole
  structure is; a variable is written when any of its fields is.
- A write that fails, such as a value that does not fit a linked
  variable, is not a write.
- What the program writes into the memory of a linked variable itself is
  not a write of the variable either: no watch function is called for it.

`fn` is called in the task of the interpreter, right after the write,
from inside the interpreter.

- It may read and write variables and post events.
- It must not run the scripts, load or start a module, end the
  interpreter, or add or remove the name of a reference.
  `dgx_tcl_step()` then returns -1, `dgx_tcl_load()` and
  `dgx_tcl_start()` return `DGX_TCL_ERROR`, `dgx_tcl_deinit()` does
  nothing, and each tells the error function of the configuration why.
- A write it makes to its own variable does not call it again.

What can be watched, and for how long:

- Global variables and fields of global variables. A local variable that
  stands for one through `global` or `upvar` is kept as that one; other
  locals cannot be kept.
- A watched variable does not become a link afterwards: `upvar 0 a level`
  with `level` watched is an error, as Tcl gives for a variable with
  traces: `variable "level" has traces: can't use for upvar`. While
  `level` holds a value the error is `variable "level" already exists`,
  where `tclsh` still names the traces.
- A kept variable has one watch. Watching it again replaces the function,
  and a function of `NULL` ends the watch. `dgx_tcl_watch()` returns
  `DGX_TCL_ERROR` for a variable that is not kept.
- `dgx_tcl_var_release()` releases the variable and ends its watch. The
  `dgx_tcl_var_t` then refers to nothing, and releasing it again does
  nothing. The variables still kept when the interpreter ends go with it,
  and releasing them afterwards does nothing.
- A write of a variable that no program watches costs one test of a bit.

A variable may have traces of the scripts too, `trace add variable`, see
[Variables](tcl-reference-en.md#variables) in the reference. `fn` is called at
the write, the traces when the command that wrote has ended, a command
written in C included. A write the program makes outside a command, in
`fn` or in its loop, runs the traces at the next `dgx_tcl_step()`, at the
global level, in a script of their own as the handler of an event runs,
together with the writes the program makes before that script ends. An
error of a trace goes to the error function of the configuration, as that
of a handler does. A write the program makes into the memory of a linked
variable runs no trace.

Outside a command, in `fn` or in the loop of the program, the calls on
variables take the interpreter as they do in a command, but give no
message with an error: they only return `DGX_TCL_ERROR`. A value they read
is valid until `fn` returns, or, when read in the loop, until the next
`dgx_tcl_step()`. `dgx_tcl_var_str()` gives the text of a value, valid as
long:

```c
dgx_tcl_str_t text;
if (dgx_tcl_var_str(&tcl, label->var, &text) == DGX_TCL_OK) label_draw(label, text.text, text.len);
```

## Structures in C

A structure of the program is described in a description file too: the
name of the global variable the scripts see, the C type, and the fields
with their kinds. The scripts then read and write the memory of the
structure itself, with no copy. How a script uses a structure is told in
[Structures](tcl-reference-en.md#structures) in the reference.

```tcl
include app.h
struct settings settings_t {volume int8} {brightness uint8} {name string 16}
```

The kinds of fields:

| Kind | C type |
| --- | --- |
| `int8`, `int16`, `int32` | `int8_t`, `int16_t`, `int32_t` |
| `uint8`, `uint16` | `uint8_t`, `uint16_t` |
| `uint32` | `uint32_t`, read as a 32-bit integer, as a word of the kind `uint32` is: 4294967295 reads as -1 |
| `int64` | `int64_t`, read as an `int64_t` of the script |
| `float` | `float` |
| `bool` | `bool`, written as Tcl reads a boolean, `yes`, `off` or a number, and read as 0 or 1 |
| `string n` | `char[n]`: up to n - 1 bytes of text and a NUL |

- A member must be of exactly the type its kind gives. On the ESP32
  `int32_t` is a `long` and `uint32_t` an `unsigned long`, so a member
  declared `int` or `unsigned` does not pass as `int32` or `uint32`,
  though it has the same size; on a computer it may pass.
- A chip reads and writes an `int64_t` in two halves: when a task or an
  interrupt writes the member while a script reads it, the script may get
  half of the old value and half of the new one.
- A `float` field takes an integer of any size, as the float nearest
  to it.
- A text with a NUL inside does not fit a `string` field. A string the
  program has filled to its end with no NUL reads as its first n - 1
  bytes, as many as a write leaves.
- `include` names the header that declares the C type; a name in `<>` is
  included as a system header. The type may be written as
  `struct settings` too.
- A description file may describe structures alone, with no commands.

The build generates the table of the fields, `settings_desc`, with their
offsets; an `enum` of the fields, `settings_field_t`, with
`SETTINGS_FIELD_VOLUME`, `SETTINGS_FIELD_BRIGHTNESS` and
`SETTINGS_FIELD_NAME`; and a check of the type of every member, by
`_Static_assert` in C and `static_assert` in C++. A description that does
not match the C structure stops the build of the program, here with
`volume` declared `int`:

```
settings_tcl.c:13:51: error: static assertion failed: "settings_t.volume must be int8_t, as int8 in settings.tcmd says"
```

and a misspelt field stops the build of the script, as the compiler reads
the same description file:

```
main.tcl:7: bad field "volum" of settings: must be volume, brightness, or name
```

The program links the structure to the variable:

```c
dgx_tcl_link_struct(&tcl, "settings", &settings, &settings_desc, settings_changed, ctx);
```

- The memory must stay where it is as long as the interpreter lives, and
  is read and written in the task of the interpreter.
- A name that is already a global variable with a value, linked or not,
  is not linked: the program links its variables before the scripts that
  use them run. `dgx_tcl_link_struct()` returns `DGX_TCL_ERROR` for such
  a name, for a bad name and without memory, and tells the error function
  of the configuration why.
- The compiler checks the fields of the variable its description names.
  A description may serve another structure of the same type, linked
  under another name; the fields of that one are checked when the script
  runs.
- A script reads and writes `$settings(volume)` in the memory of the
  structure, and what the program writes there is what the script reads
  next.
- A value that does not fit the field is an error that leaves the memory
  as it was:

  ```
  can't set "settings(brightness)": 300 is out of the range of uint8, 0 to 255
  can't set "settings(name)": a text of 16 bytes does not fit string 16, which holds at most 15
  ```

`settings_changed(ctx, field)` is called after a write through the
interpreter has changed the bytes of a field, once for each field that
changed, with the number of the field from that `enum`. It runs inside
the interpreter, as the function of a watch does, under the same rules;
`NULL` gives none.

```c
static void settings_changed(void *ctx, int field)
{
    if (field == SETTINGS_FIELD_BRIGHTNESS) backlight_set(settings.brightness); /* the program's own */
}
```

A function given by `dgx_tcl_link_before(&tcl, "settings", settings_before)`
is asked before each write through the interpreter, once the value fits
the field. It gets the owner of the light context or of the call from C
that writes, `NULL` for any other script, and the value as the field
takes it, a `dgx_tcl_field_value_t`: the integer or the float of a number
field in `number`, the integer of an `int64` field in `int64`, the text of a string field in `text` and `len`. It
returns:

- `DGX_TCL_WRITE_IT` to have the field written;
- `DGX_TCL_WRITE_SKIP` to leave it as it is while the script goes on as
  though it had been written;
- `DGX_TCL_WRITE_REFUSE` for the error
  `can't set "settings(volume)": the program refuses the value`.

A game that rehearses the steps of an actor keeps the actor from writing
the variables of the game this way. A write of the whole structure
checks every field first, and asks nothing when a value does not fit its
field or a field is missing; then it asks about each field before it
writes any, and writes none when one is refused. The function runs inside the interpreter under the same rules
as the function of a watch; a write it makes itself, to clamp a value,
is not asked about again. `NULL` takes the function away. It serves the
linked variables of one value too, with `field` -1, see
[Linked variables](#linked-variables).
`dgx_tcl_link_before()` returns `DGX_TCL_ERROR` for a name that is not
such a variable.

```c
static dgx_tcl_write_t settings_before(void *ctx, void *owner, int field, const dgx_tcl_field_value_t *value)
{
    if (owner && rehearsing) return DGX_TCL_WRITE_SKIP;
    return field == SETTINGS_FIELD_VOLUME && value->number.i > 10 ? DGX_TCL_WRITE_REFUSE : DGX_TCL_WRITE_IT;
}
```

`$settings` is a structure of the values the fields hold at the moment
it is read, and its text is a dictionary,
`volume 5 brightness 128 name lamp`.

- `set copy $settings` keeps those values, and a field of the copy is a
  value like any other, not checked against its kind.
- Setting `settings` to a structure of the same description, or to a
  dictionary of the same fields, writes every field: all of them fit, or
  none is written.
- A field whose new value equals what it holds already is left as it is,
  even if that value would not fit, such as a NaN the program put in a
  float. So what is read whole can be written back whole.
- `dict set settings volume 3` is such a write of the whole structure in
  which one field changes: the program is told only about that field, and
  a watch of the structure sees one write.
- A key missing or one too many is an error:

  ```
  can't set "settings": missing field "name"
  can't set "settings": bad field "colour" of settings: must be volume, brightness, or name
  ```

- Neither the structure nor a field can be unset:
  `can't unset "settings": the variable lives in the memory of the program`.
- `incr`, `append`, `lappend`, the commands of `dict`, `upvar` and
  `global` work on it and on its fields as on those of any structure.

### A structure as a result

`dgx_tcl_return_struct(call, &memory, &desc)` makes a structure in C the
result of a command. The script gets a structure with the values the
fields held at that moment, as `set copy $settings` gives, and the memory
may be a local variable of the command:

```c
#define TM_FIELD(name) {#name, offsetof(struct tm, tm_##name), sizeof(int32_t), DGX_TCL_FIELD_INT32}
static const dgx_tcl_field_t  tm_fields[] = {TM_FIELD(hour), TM_FIELD(min), TM_FIELD(sec)};
static const dgx_tcl_struct_t tm_desc     = {"tm", tm_fields, 3};

dgx_tcl_status_t app_daytime(dgx_tcl_call_t *call)
{
    time_t    now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    return dgx_tcl_return_struct(call, &tm, &tm_desc);
}
```

```tcl
set t [daytime]
puts "$t(hour):$t(min)"
```

- The description is the one a line `struct` makes, `settings_desc` for
  example, or a table written by hand as here. A line `struct` also tells
  the compiler that the variable of its name has these fields alone; a
  table written by hand names no variable. `name` is then of no use to
  scripts.
- The table must stay where it is as long as the interpreter lives, for
  the structures made with it refer to it: make it `static const`.
- A `string` field and an `int64` one are copied as the others are.

## References to objects

An object of a library or of the program goes to the scripts as a
reference: a value whose text is `&` and a name, see
[Values](tcl-reference-en.md#values) in the reference. A `type` line of a
description file describes a type of references: its name, the C pointer
type of its objects, and the function that releases an object when the
interpreter is done with it. Without that function nothing is done. A set
`lamp.tcmd`:

```tcl
prefix tcl_lamp_
include lamp.h
type lamp {lamp_t *} lamp_free
command lamp new {pin int} {-name any}
command lamp level {l lamp} {level int}
command lamp destroy {l value}
```

and its functions:

```c
dgx_tcl_status_t tcl_lamp_new(dgx_tcl_call_t *call, int32_t pin, dgx_tcl_str_t name)
{
    lamp_t *l = lamp_new(pin);
    if (!l) return dgx_tcl_errorf(call, "no lamp on pin %d", (int)pin);
    if (name.len) return dgx_tcl_return_named_ref(call, name.text, name.len, &tcl_lamp_lamp_type, l);
    return dgx_tcl_return_ref(call, &tcl_lamp_lamp_type, l);
}

dgx_tcl_status_t tcl_lamp_level(dgx_tcl_call_t *call, lamp_t *l, int32_t level)
{
    lamp_set(l, level);
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcl_lamp_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t l)
{
    return dgx_tcl_ref_destroy(call, l, &tcl_lamp_lamp_type);
}
```

```tcl
set hall [lamp new 5]          ;# &lamp.0x3ffb2a10, released with its last value
lamp new 6 -name &porch        ;# kept by its name
lamp level &porch 80
lamp destroy &porch            ;# lamp_free()
lamp level &porch 1            ;# error: can not find lamp named "&porch"
unset hall                     ;# lamp_free()
```

| Call | What it does |
| --- | --- |
| `dgx_tcl_return_ref(call, &type, object)` | makes the result a new reference without a name. The interpreter holds the object from then on and releases it through its type when the last value goes, or when the interpreter ends |
| `dgx_tcl_return_named_ref(call, name, len, &type, object)` | the same with a name the script gave, which holds the object until it is destroyed. A bad name, or one another reference has, is an error. A name marked constant, `DGX_TCL_LIT("&back")`, is not copied |
| `dgx_tcl_ref_destroy(call, value, &type)` | destroys the object of a reference of the type, or of any type for `NULL`: it is released now, its name is free again, and the references still held lead nowhere. An object the program lent cannot be destroyed by a script |
| `dgx_tcl_value_ref(call, value, &type, &object)` | reads a value as a reference, such as an element of a list, with the errors of a word of the type. The object is held until the entry ends |
| `dgx_tcl_ref_add(&tcl, "&screen", &type, object)` | the program lends the scripts an object of its own under a name. The interpreter never releases it, and a script cannot destroy it |
| `dgx_tcl_ref_remove(&tcl, "&screen")` | takes a name back: the references still held lead nowhere, and an object a script made is released |

- A call that makes a reference takes ownership of the object. When the
  reference cannot be made, without memory or for a name that is taken,
  the object is released through its type and the error is set, so the
  command has nothing left to clean up.
- `NULL` is not an object and is an error, and so is a type written by
  hand whose name is not letters, digits and `_`.
- The calls of the program, `dgx_tcl_ref_add()` and
  `dgx_tcl_ref_remove()`, tell the error function of the configuration
  why they fail, as `dgx_tcl_link_struct()` does: a bad name, a name
  taken, no object, a bad type name, no memory, or a name no reference
  has.
- A name is `&` and parts of letters, digits and `_` joined by dots, no
  part beginning with `0x`, which only the text of a reference without a
  name has. All the references of an interpreter share one set of names,
  whatever their types.
- The text of a reference without a name is the type and the address of
  its record in the memory of the interpreter, `&lamp.0x3ffb2a10`. A text
  kept as text after the object went may lead to an object of the same
  type made later at the same place, as `file5` does in Tcl after
  `close`.

The release function of a type runs inside the interpreter, as the
function of a watch does: when the last value of a reference goes, at
any command, or when the object is destroyed.

- It must not run, load, start or end the interpreter, add or remove a
  name, or call a method with `dgx_tcl_method_start()`. Those calls are
  refused there, and the error function is told why.
- It may release values the program holds.
- A command that holds a word of a reference and waits, or runs a body,
  gets `NULL` on its later entries if the object was destroyed meanwhile.

The interpreter does not know that one object needs another, such as a
device and the bus it was made on. An object that needs another holds it
itself, in the library or in the program: the scripts may unset the bus
while the device lives, and the bus is then released. When the
interpreter ends, it releases the objects it still holds, with names and
without, the last made first, so that a bus made before a device outlives
the device then.

A reference of one interpreter passed to another, through values the
program hands on, is read there as its text, which leads to no object of
the other interpreter.

The address in the text of a reference without a name is followed only
when the interpreter has a live record there of the type the text names.
The interpreter keeps the records of references without a name in an
array sorted by address and finds one by binary search, whatever
allocator the memory comes from. A record takes 36 bytes on a chip, plus
a pointer in the array. A reference with a name keeps its name and an
entry in an array of names sorted by name. An array a quarter full gives
back half of its memory.

## Instances

The widgets of Tk are made at paths, and the path is then a command of
its own: `label .status -text idle` makes a label, and
`.status configure -text busy` changes it. The commands of a set may work
the same way. A `class` line describes a class of instances, whose
objects are of a type of the file; a command makes an instance of it at
the path its word of the kind `new` gives; and the `instance` lines
describe the subcommands of the path. A set `ui.tcmd`:

```tcl
prefix ui_
include ui.h
type widget {ui_node_t *} ui_node_free
class label widget
class button widget

options label {-text any} {-align {enum left center right} left}
command label {path new label} @label
instance label configure @label {given given}
instance label cget {option @label}

options button {-text any} {-command script}
command button {path new button} @button
instance button configure @button {given given}
instance button invoke
```

- `class name type` is a class of instances whose objects are of the type
  `type` of the file, which releases the object of an instance that is
  destroyed. The class name is letters, digits and `_`, and it may be the
  name of the command that makes its instances, as `label` is. The
  header declares the class as `ui_label_class`.
- `options name option ...` is a group of options and flags. `@name`
  among the words of a command stands for them, so that the command that
  makes an instance and its `configure` share one list. A word of the
  kind `@name`, `{option @label}`, is one of the option names of the
  group, `-text` or `-align`, as `cget` takes it; C gets it as an enum,
  `ui_option_t` here.
- `{path new label}` is the path of an instance of the class `label`, a
  positional word, a `dgx_tcl_str_t` in C. The path is checked before the
  call: a dot and parts of letters, digits and `_` joined by dots,
  `.status` or `.f.ok`, that no instance has. `.` alone, the root, is not
  an instance a script makes. A path written as a literal is checked at
  build time. The errors:

  ```
  bad path "bad": a path is a dot and parts of letters, digits and _ joined by dots, as .f.ok
  bad path ".": the root . is no instance a script makes
  ".ok" already exists
  ```

- `instance class subcommand word ...` is a subcommand of the paths of
  the instances of a class. Its function is named by the prefix, the
  class and the subcommand, `ui_label_configure()`, and gets the object of
  the instance first, after `call`.
- `{path {new label} {}}` is a path that the call may leave out, the first
  word of the description, as for widgets a script never calls by their
  paths. The first word of the call in that place is the path when it
  comes from a substitution, as options are written literally, or when it
  is written as a path is: a dot first and no white space, since a body or
  a text in that place may begin with a dot too. Otherwise there is no
  path: the function gets an empty `dgx_tcl_str_t`, and the word takes
  the next place. A call by a name made when the script runs tells the
  path by its form alone.
- `{body body {}}` is a body that the call may leave out, which then runs
  nothing.
- `{given given}` is not a word of the call. The function gets in it, as
  a `uint32_t`, which options and flags the call gave: bit `i` for the
  `i`-th of them in the order of the description, with the groups
  expanded in place. So `configure` changes only what the call names, and
  an empty text given is told apart from a text left out. The header
  names the bits by the function, the word and the option,
  `UI_LABEL_CONFIGURE_GIVEN_TEXT`. A command with a word `given` has at
  most 32 options and flags; any command may have one.

The functions:

```c
dgx_tcl_status_t ui_label(dgx_tcl_call_t *call, dgx_tcl_str_t path, dgx_tcl_str_t text, ui_align_t align)
{
    ui_node_t *n = ui_label_new(call->ctx, path.text, text.text, align);
    if (!n) return dgx_tcl_errorf(call, "bad window path name \"%s\"", path.text);
    return dgx_tcl_return_instance(call, n);
}

dgx_tcl_status_t ui_label_configure(dgx_tcl_call_t *call, ui_node_t *self, dgx_tcl_str_t text, ui_align_t align, uint32_t given)
{
    if (given & UI_LABEL_CONFIGURE_GIVEN_TEXT) ui_label_set_text(self, text.text);
    if (given & UI_LABEL_CONFIGURE_GIVEN_ALIGN) ui_label_set_align(self, align);
    return DGX_TCL_OK;
}
```

The function that makes an instance finds the parent by the path itself,
`.f` of `.f.ok`, and gives the object to
`dgx_tcl_return_instance(call, object)`. That call makes the instance and
makes the path the result of the command, as in Tk.

- Without that call there is no instance. An instance is made only by
  this call, on any entry, once.
- Call it last: an error before it leaves the path free, and after it the
  instance stays.
- `NULL` is not an object, and a path some instance took meanwhile is
  taken: both are errors, and the object is released through its type.
- A command without a word of the kind `new`, or one that has made its
  instance already, has none to make: that is an error too, and the
  object stays the function's.
- With the path left out the call makes no instance: it sets the empty
  result and returns `DGX_TCL_OK`, and the object stays the function's.
  So the function is written the same way for both.

A script:

```tcl
proc started {} { .status configure -text running }
label .status -text idle
button .ok -text Start -command started
.ok configure -text Stop
.status configure -txt x      ;# build error: bad option "-txt": must be -text or -align
.stauts configure -text x     ;# build error: invalid command name ".stauts"
```

- A call of the command of a class with a path written literally makes
  the path a command of the whole module: of its procedures above the
  call, as `started` is, of a body of `if`, of a `-command` script, of the
  other files of the module, and of a module compiled with it as a
  library.
- A call of a path is laid out by the description of the subcommand, as
  a command written in C is, with its options and numbers checked and the
  subcommand cut to any unambiguous prefix: `.status conf -align right`.
- A path the module calls and no call makes is
  `invalid command name ".stauts"` at build time. A path made by two
  classes in one module is a build error that names both places:
  `".status" is made a button here, and a label at ui.tcl:2`.
- A path from a variable, `$w configure -text hi`, `{*}$cmd`, or a
  callback with a path is called by its name when the script runs: the
  instance at the path, its class, the subcommand. The compiler cannot
  sort out the words of such a call, so they are taken as Tk takes them:
  a word that is an option of the subcommand is that option. A call of a
  literal path with words of `{*}` or with `-options`,
  `.status configure {*}$style`, has its words sorted out the same way.
- A script that calls a path, `-command {.status configure -text idle}`,
  and a callback that names one, `gpio on 0 rising {.status configure -text}`,
  are checked as calls of it.
- Text compiled on the chip, by the console or `eval`, calls a path that
  it does not make itself by its name when it runs, because the instance
  at the path may change between two runs of one text. A mistyped option
  is then an error when the call runs. See
  [The compiler on the chip](#the-compiler-on-the-chip).
- A word of the type of the class, `{w widget}`, takes the path of an
  instance of any class of that type, as in `destroy .f`, and the path
  the command that made the instance returned, kept in a variable.

The interpreter finds the instance by its path at each call. When there
is none, the call is `invalid command name ".status"`, as in Tk. When the
path was made again by another class, a subcommand of the first class
written literally is `".status" is an instance of button, not of label`.
A function never gets the object of a destroyed instance.

An instance is a reference whose name is its path, see
[References to objects](#references-to-objects).

- Paths, the names of objects and the names with `&` share one set of
  names without clashing, and `dgx_tcl_value_ref()` reads a path.
- `dgx_tcl_ref_destroy(call, value, &type)` and
  `dgx_tcl_ref_remove(tcl, ".f.ok")` destroy an instance, so a command
  that destroys a widget takes away the paths of the widgets under it the
  same way. The object is released through the type of the class. A path
  made again after that, of any class, is a new instance.
- The interpreter releases every instance left when it ends.
- `dgx_tcl_return_named_ref()` and `dgx_tcl_ref_add()` take no path.

Pages are written as bodies inside bodies, and only the widgets the
script calls have paths. With the boxes described as

```tcl
class row widget
class column widget
command row {path {new row} {}} {-pad int 0} {-gap int 0} {body body {}}
command column {path {new column} {}} {-width any} {body body {}}
```

and the labels and buttons with paths that may be left out,
`command label {path {new label} {}} @label`, a page reads:

```tcl
row -pad 12 -gap 8 {
    column -width 58% {
        label -text Room
        label .room -text 21.5°
    }
    button -text + -command {step 5}
}
.room configure -text [degrees $room]
```

`step` and `degrees` are procedures of the module. The path `.room`,
made in a body, is a command of the whole module, after the outer `row`
too. The command of a box makes its widget, makes
it the parent of the widgets its body makes, asks for the body, and on
its next entry makes the box before it the parent again. A body may
destroy the box it runs in, or one around it, so the program keeps no
bare pointer to a box across the body. Here the open boxes are a stack of
the program, and the function that releases a widget clears its entry
there:

```c
dgx_tcl_status_t ui_row(dgx_tcl_call_t *call, dgx_tcl_str_t path, int32_t pad, int32_t gap, dgx_tcl_body_t body)
{
    ui_t *ui = call->ctx;
    if (call->entry) {
        /* the body has run, or the script ended while it ran */
        ui->open--;
        if (call->entry == DGX_TCL_ENTRY_CANCEL || call->code != DGX_TCL_OK) return call->code;
        return dgx_tcl_return_str(call, path.text, path.len);
    }
    if (ui->open == UI_DEPTH) return dgx_tcl_error(call, DGX_TCL_LIT("boxes too deep"));
    /* the parent is the innermost open box, NULL when it was destroyed */
    ui_node_t *n = ui_row_new(ui, ui->open ? ui->boxes[ui->open - 1] : ui->root, pad, gap);
    if (!n) return dgx_tcl_error(call, DGX_TCL_LIT("no memory"));
    if (dgx_tcl_return_instance(call, n) != DGX_TCL_OK) return DGX_TCL_ERROR;
    /* ui_node_free() sets to NULL the entry of a box the body destroys */
    ui->boxes[ui->open++] = n;
    return dgx_tcl_run(call, body);
}
```

Each level of such bodies takes on the stack of the script the words of
the command, one cell for each word of its description, and 8 cells more:
5 for the frame of the command and 3 for that of its body. `row` above
has four words, so a level takes 12 cells. The stack of 256 cells that
`dgx_tcl_start()` gives by default holds 21 levels of rows; the 22nd is
the error `too many nested evaluations (infinite loop?)`. A deeper page
needs a larger stack, given to `dgx_tcl_start()`.

The table of the set holds the classes, `dgx_tcl_class_t`: the name, the
type, and the subcommands in the order of their names. They are kept
apart from the commands, as a class may have the name of a command. A
table written by hand for a set with no classes names its members and
leaves `classes` and `nclasses` zero. A firmware that keeps only the
commands its scripts call (see [Modules](#modules)) keeps the subcommands
of the classes they call. `KEEP` names one as `label configure`, and a whole
class by its name, which keeps the command of that name too:
`KEEP label` keeps the command `label` and every subcommand of the class
`label`.

## Linked variables

A global variable of the scripts may live in a variable of the program:

```c
dgx_tcl_status_t dgx_tcl_link_int(dgx_tcl_t *tcl, const char *name, int32_t *memory);
dgx_tcl_status_t dgx_tcl_link_int64(dgx_tcl_t *tcl, const char *name, int64_t *memory);
dgx_tcl_status_t dgx_tcl_link_float(dgx_tcl_t *tcl, const char *name, float *memory);
dgx_tcl_status_t dgx_tcl_link_bool(dgx_tcl_t *tcl, const char *name, bool *memory);
dgx_tcl_status_t dgx_tcl_link_str(dgx_tcl_t *tcl, const char *name, char *memory, size_t size);
```

```c
static int32_t volume;
static char    name[16];
dgx_tcl_link_int(&tcl, "volume", &volume);
dgx_tcl_link_str(&tcl, "name", name, sizeof name);
```

A script reads and writes the memory of the program, with no copy:
`incr volume` changes the `int32_t`, and what the program writes there is
what `$volume` reads next. `dgx_tcl_link_int64()` links an `int64_t`,
`dgx_tcl_link_float()` a `float` and
`dgx_tcl_link_bool()` a `bool`. A `char` array of `size` bytes, 1 to
65535, holds up to `size - 1` bytes of text and a NUL; the text itself may
not contain a NUL.

A value that does not fit is an error, and the memory stays as it was:

```
can't set "volume": expected integer but got "loud"
can't set "name": a text of 16 bytes does not fit string 16, which holds at most 15
```

- A linked variable cannot be unset: `can't unset "volume": the variable
  lives in the memory of the program`. It stays linked as long as the
  interpreter lives, so its memory must live as long, and it is read and
  written in the task of the interpreter.
- The program links a name before the scripts give it a value. A name
  that is a global variable with a value already, linked or not, is
  refused: the call returns `DGX_TCL_ERROR`, and the error function is
  told `can't link "later": the variable exists already`.
- A structure of the program is linked the same way, field by field, and
  a function may decide on each write before it happens; see
  [Structures in C](#structures-in-c).
- A global variable of the script itself can be watched from C; see
  [Watching a variable](#watching-a-variable).

## Light contexts

A program that keeps many things each running its own steps, such as the
actors of a game, sprites or state machines, would pay for a context of
its own for each: its stack of 32 to 64 cells and its record, 500 to 800
bytes on a chip. A light context costs the program only its record, in
the program's own memory: 12 bytes, plus 5 bytes for each local variable
of the procedure it runs, rounded up to 4. An actor whose procedures have
up to four local variables takes 32 bytes.

A light context runs a procedure without parameters until a command
written in C pauses it, and goes on from there when the program resumes
it. The program keeps the time, the order of the steps and everything
else. While a light context runs, it takes a working stack of the
interpreter, which stays for the next one: one for each level of light
contexts run one inside another, `light_cells` cells of the
configuration, 64 by default, 512 bytes on a chip. A working stack is made
the first time something runs at its level and kept until
`dgx_tcl_deinit()`. Between runs a light context holds nothing in the
interpreter.

### An actor

A robot that hops. The command `frame {image int} {ms int}` of its set
pauses it for the time of a step, and `dy {d int}` moves it down:

```tcl
proc bot_hop {} {
    foreach d {-6 -5 -4 -3 -2 -1 1 2 3 4 5 6} {frame 7 35; dy $d}
}
```

The owner in C:

```c
typedef struct
{
    uint32_t due; /* when its next step begins, ms */
    int32_t  image, y;
    DGX_TCL_LIGHT_OF(4) steps; /* the record and 4 cells */
} actor_t;

dgx_tcl_status_t act_frame(dgx_tcl_call_t *call, int32_t image, int32_t ms)
{
    actor_t *a = call->owner;
    a->image   = image;
    return dgx_tcl_light_pause(call, ms); /* the time of this step */
}

dgx_tcl_status_t act_dy(dgx_tcl_call_t *call, int32_t d)
{
    actor_t *a = call->owner;
    a->y += d;
    return DGX_TCL_OK;
}

void actor_start(actor_t *a, uint32_t now)
{
    dgx_tcl_light_init(&a->steps.light, 4);
    dgx_tcl_light_enter_proc(&tcl, &a->steps.light, dgx_tcl_proc_find(&tcl, &unit, "bot_hop", 7));
    a->due = now;
}

void actor_advance(actor_t *a, uint32_t now)
{
    int32_t ms;
    /* an actor whose procedure has ended, or that an error ended, runs no more */
    while (dgx_tcl_light_proc(&a->steps.light).id && (int32_t)(now - a->due) >= 0 &&
           dgx_tcl_light_resume(&tcl, &a->steps.light, a, 256, &ms) == DGX_TCL_LIGHT_PAUSED)
        a->due += (uint32_t)ms;
}
```

The actor pauses twelve times, once in each turn of its loop, and ends
with `y` back where it began.

### The record

```c
#define DGX_TCL_LIGHT_OF(cells)   /* a union type: member light, the record, and its cells */
#define DGX_TCL_LIGHT_SIZE(cells) /* its bytes, a constant expression */
size_t dgx_tcl_light_size(uint32_t cells);
dgx_tcl_status_t dgx_tcl_light_init(dgx_tcl_light_t *light, uint32_t cells);
```

The record is a `dgx_tcl_light_t` followed by its cells: which procedure
runs, where it goes on, and a cell for each local variable. Its members
are the interpreter's own. `DGX_TCL_LIGHT_OF(cells)` declares the storage
of a record with its cells; `dgx_tcl_light_size(cells)` gives the size for
a number known only when the program runs. A light context has at most
`DGX_TCL_LIGHT_CELLS_MAX`, 255, cells, as many as a procedure may have
local variables.

`dgx_tcl_light_init()` makes a light context of `cells` cells in the
storage the program gives. It starts ended, and runs once a procedure is
entered. It takes nothing from the interpreter. It returns `DGX_TCL_ERROR`,
writing nothing, for more than 255 cells or a record at an address not
divisible by 4, where an ESP32 cannot read the cells.

### Entering a procedure

```c
dgx_tcl_status_t dgx_tcl_light_enter_proc(dgx_tcl_t *tcl, dgx_tcl_light_t *light, dgx_tcl_proc_t proc);
dgx_tcl_proc_t dgx_tcl_light_proc(const dgx_tcl_light_t *light);
```

`dgx_tcl_light_enter_proc()` puts the light context at the start of a
procedure, its variables without values, to run at the next
`dgx_tcl_light_resume()`. An ended light context runs again only from
here, or from `dgx_tcl_light_enter()` for a method of a class; see
[Classes and objects from C](#classes-and-objects-from-c). It returns
`DGX_TCL_ERROR`, with the error function told why:

- called from the functions that run inside the interpreter, or for the
  light context that runs, the record at that address: the record is left
  as it was;
- for no procedure or a procedure of no module loaded, `no such
  procedure`; for a method, which is entered only with its class; for a
  procedure with more local variables than the light context has cells;
  for one whose stack the working stack does not hold; and for one whose
  parameters need words. The light context is then ended.

```
dgx_tcl_light_enter_proc() refused: procedure "big" has 5 local variables, more than the 4 cells of the light context
```

`dgx_tcl_light_proc()` gives the procedure the light context runs: the one
it paused in, or the one it entered and has not started; none, an `id` of
0, once it has ended. While it runs, it gives the procedure of its last
pause. A game that saves its actors may keep it with each; the record
holds it too.

### Resuming: dgx_tcl_light_resume

```c
dgx_tcl_light_status_t dgx_tcl_light_resume(dgx_tcl_t *tcl, dgx_tcl_light_t *light, void *owner, uint32_t steps, int32_t *value);
```

Runs the light context from where it paused, or from the start of its
procedure, until a command pauses it, its procedure ends, an error ends
it, or `steps` steps have run, steps as `dgx_tcl_step()` counts them. Its
commands find `owner` in `call->owner`. It reports how it ended:

| Result | What happened | `*value` |
| --- | --- | --- |
| `DGX_TCL_LIGHT_PAUSED` | a command paused it | what the command gave `dgx_tcl_light_pause()` |
| `DGX_TCL_LIGHT_ENDED` | its procedure ended | the result when it is an integer, else 0 |
| `DGX_TCL_LIGHT_FAILED` | an error ended it, or the call was refused | 0 |
| `DGX_TCL_LIGHT_SPENT` | the steps ran out before it paused, which ended it | 0 |

An error and the steps running out are told to the error function, as an
error of any script is: the message, the file and the line, and the chain
of calls, which ends with the procedure the light context ran:

```
procedure "big" has 5 local variables, more than the 4 cells of the light context
    (procedure "to_big" line 1)
    invoked from within
"to_big"
```

The call is refused, `DGX_TCL_LIGHT_FAILED` with the light context left
as it was, from the functions that run inside the interpreter, for the
light context that runs, for one that has ended, and past `light_depth`
of the configuration. A record found spoiled, or whose procedure the
working stack does not hold, is refused and ended.

```c
dgx_tcl_status_t dgx_tcl_light_pause(dgx_tcl_call_t *call, int32_t value);
```

Pauses the light context that runs the command and gives `value` to its
owner, which `dgx_tcl_light_resume()` returns with:
`return dgx_tcl_light_pause(call, ms)`. The command is not called again:
when the light context goes on, the result of the command is the empty
string. Where no light context may pause (see
[Where a light context pauses](#where-a-light-context-pauses)), the
command ends instead with the Tcl error that says why. It returns
`DGX_TCL_OK`, for the command to return.

The function of any command, of a light context or of another script, may
resume another light context, up to `light_depth` of them one inside
another, 4 by default: an actor whose step hits another runs the steps of
the other at once. So may the function of a command cancelled because the
steps ran out. A light context that runs, the record at the address it
runs from, cannot be resumed again from inside.

### Finding procedures

```c
dgx_tcl_proc_t dgx_tcl_proc_find(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, const char *name, size_t len);
dgx_tcl_proc_t dgx_tcl_proc_at(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, uint32_t number);
```

A `dgx_tcl_proc_t` names a procedure by the number of its module and its
number in the module; an `id` of 0 is none.

- `dgx_tcl_proc_find()` gives the procedure of a name as its module
  defines it, whether the script of the module has run or not. It gives
  none when the module has no procedure of that name, and for a method,
  which no name defines. In a [release build](#debug-and-release) it finds
  only a procedure that keeps its name.
- `dgx_tcl_proc_at()` gives procedure `number` of a module, in the order
  of its table; none past its end.

`dgx_tclc -p procs.txt` writes a line for each procedure of the module it
compiles: a Tcl list of its name, its number and the number of its local
variables, those of its `foreach` loops included, which is the number of
cells a light context needs to run it. A tool that packs the modules of a
game can give the program the numbers and size the records. For a module
of `bot_hop` above and the two procedures of
[Procedures called from C](#procedures-called-from-c):

```
bot_hop 0 3
gate_pick 1 2
bot_hop_x 2 1
```

`bot_hop` has three local variables: `d`, and the list and the count that
its `foreach` keeps. The lines of classes follow those of procedures; see
[Classes and objects from C](#classes-and-objects-from-c).

The modules are numbered from 0 in the order they are loaded: by
`dgx_tcl_load()`, by `dgx_tcl_compile()`, and by a text of `eval` or a
console line that defines a `struct`. Such a text stays as long as the
interpreter and takes the next number when it is compiled. Any other text
of `eval` or console line may go, and its procedures have no numbers. The
same program that loads the same modules, and runs such texts with structs
in the same order, finds the same procedures under the same numbers.

The procedure a light context enters runs whether the script of its module
has run or not. The procedures it calls, `tailcall`s or jumps to by name
are found as any call finds them, among the procedures defined. So the
program runs the script of the module once, with `dgx_tcl_start()` and
`dgx_tcl_step()`, before its light contexts call them.

### Saving and copying records

The record holds numbers only, and the interpreter keeps no list of light
contexts and no pointer to one.

- The program may copy a paused record as it is, with `memcpy()`, and go
  on with the copy, or drop it with no call at all.
- While a light context runs, the record stays where it is and the
  program does not write it. A copy taken then, by the function of one of
  its commands, is the light context at its last pause, which may go on
  apart: a game saves its actors this way in the middle of a step.
- `dgx_tcl_light_resume()` refuses a record it finds spoiled,
  `dgx_tcl_light_resume() refused: the light context is spoiled`, and ends
  it. Its checks are cheap ones, made at every run: a cell of a string or
  a list that names none of the module, a place to go on at that follows
  no call of a command, a record at the start whose place is not the
  start, more local variables than cells.
- A record the program reads back from a file or flash may pass those
  checks and still break the interpreter: one of another build of the
  modules, or one spoiled there. The program gives such a record to
  `dgx_tcl_light_check()` once, before it runs it.

```c
dgx_tcl_status_t dgx_tcl_light_check(dgx_tcl_t *tcl, const dgx_tcl_light_t *light, uint32_t cells);
```

Checks whether a record could have been left by a light context of the
modules loaded, so that it runs without breaking the interpreter. `cells`
is the number of cells of the storage the program read it into. The
record passes when its procedure is in a module loaded, it has those
cells, there is a cell for each local variable of the procedure, each
holding what a pause writes, and it is ended, at the start of its
procedure, or at a place a pause leaves: right after the call of a
command, with nothing on the stack of the procedure under its words.

The place is found by the same walk of the code that the check of a
module makes when it loads, over the code of that procedure only. It takes
four bytes of memory for each byte of that code for a while, so the check
is made once, not at every run. A record of another build of the modules
may pass and then go on at some place of this build, so a game that keeps
saves across firmware updates keeps a build number of its own with them.

It returns `DGX_TCL_OK`, or `DGX_TCL_ERROR` for a record that fails, and
out of memory, with the error function told why:

```
dgx_tcl_light_check() refused the record: it goes on at a place no pause leaves
```

### Where a light context pauses

A command pauses a light context with
`return dgx_tcl_light_pause(call, value)` only as a command of the
procedure the light context runs, where the stack of that procedure holds
nothing under the words of the command:

- between its commands, and between the commands of the bodies of `if`,
  `while`, `for`, `foreach`, `switch` and `catch` and of the body of `try`,
  which run in place;
- in the first word of another command: `set x [frame 7 35]` or
  `if {[frame 7 35] eq {}}`.

Not:

- in a procedure that procedure called, except one it called by
  `tailcall`;
- in a body another command runs, including the script of `uplevel`;
- after other words of a command, as in `list a [frame 7 35]`;
- in the handlers and the `finally` of `try`, which keep the outcome of
  its body;
- in the body of `lmap`, which keeps the list it builds.

When the light context goes on, the result of the pausing command is the
empty string, which the command whose word it was receives:
`dy [frame 7 35]` is then the error `expected integer but got ""`.

At a pause each local variable of the procedure goes to a cell. A cell
holds an integer, a float, the empty string, no value, or a string or a
list of the module of the procedure: a word or an element of a list
written in it.

- A value made while the script runs, a list of `[list $a $b]`, the text
  of `[string repeat a 3]` or an `int64_t`, is not one of these, nor is a variable that
  stands for another, by `global` or `upvar`. The pause is then an error
  that names the variable. Such values belong in global variables,
  `$::name`, or in the owner, which its commands read and write, and in
  the variables of its class; see
  [Classes and objects from C](#classes-and-objects-from-c).
- A list read from a variable is made when it is read, by `foreach x $l`
  or `lindex $l 1`, even when the variable holds a word written in the
  script, and the variable holds that list from then on. Write the list in
  the command instead: `foreach x {p q r}`.
- `foreach` in a procedure keeps its lists and the count of its turns in
  local variables of its own, which have no names and take cells too. A
  loop over a list written in the script may pause in its body, as
  `bot_hop` does twelve times.
- So may `dict for` over a dictionary written in the script with no key
  twice, which is the list of its keys and values; over a dictionary from
  a variable it cannot.
- The locals of a loop that an error left, which a `catch` after it took,
  keep nothing a pause needs.
- `for`, `while`, `if` and `switch` keep nothing while their bodies run,
  except a `switch` that Tcl would run uncompiled: one with options that do
  not end with `--`, with its patterns and bodies as separate words, or
  with a pattern from a substitution. It keeps the pattern that matched,
  for the line an error in its arm adds to the chain of calls, and cannot
  pause in its arms.

Other rules:

- `tailcall` ends the procedure and runs another in its place, and the
  record names that one from then on. An actor that goes round its
  procedures for ever, `proc runcyc1 {} {...; frame 1 10; tailcall
  runcyc2}`, never grows the stack.
- A procedure with more local variables than the record has cells, or
  with a stack the working stack does not hold, is an error at the call
  that would run it, `tailcall` or a jump.
- A light context does not wait, since its owner runs it: `after ms` in
  it, and a command that asks to be called again later, are errors. A
  command may run a body in it.
- An exception that leaves the procedure, `return -code break` or an
  error of a command `tailcall` ran in its place, is an error at the line
  where the text of the procedure begins, since nothing called it.

### Jumps

A command written in C can make the transitions of a game. A word of the
kind `proc` in its description, `command goto {target proc}`, takes the
name of a procedure, which the compiler checks. A name that is no
procedure of the module or of its libraries stops the build:

```
game.tcl:3: "stnad" isn't a procedure
```

The command receives the procedure as a `dgx_tcl_proc_t`: the one a call
of the name finds when the command runs, as `tailcall` would find it. A
name written in the script is found through the link of the name, with no
search after the first time; one from a substitution is searched for. A
procedure defined again is the one found.

```c
dgx_tcl_status_t dgx_tcl_jump(dgx_tcl_call_t *call, dgx_tcl_proc_t proc);
```

`return dgx_tcl_jump(call, proc)` ends the procedure that called the
command and runs `proc` in its place from its start, as `tailcall proc`
would. The procedure is called with no words, and its result becomes that
of the one that ended; at the bottom of a light context the record names
it from then on. So a game sees every transition of an actor, and may send
it elsewhere; `pending` here is a `dgx_tcl_proc_t` member of the owner,
which the game sets:

```c
dgx_tcl_status_t act_goto(dgx_tcl_call_t *call, dgx_tcl_proc_t target)
{
    actor_t *a = call->owner;
    if (a->pending.id) target = a->pending; /* a transition the game sent */
    return dgx_tcl_jump(call, target);
}
```

- In any script a jump is what `tailcall` is. Inside a `catch`, a `try` or
  a body another command runs, and on a later entry of the command, it
  waits for the procedure to end.
- At the global level, where no procedure runs, for no procedure, for a
  procedure that needs words, and at the bottom of a light context for one
  with more local variables than its cells or a stack the working stack
  does not hold, the command ends instead with the Tcl error that says
  why.
- A jump from a command the procedure itself called, outside a `catch` or
  a `try`, costs little more than the command and a `tailcall`. One from a
  body, or from a later entry of its command, takes a longer way to the
  same result.

It returns `DGX_TCL_OK`, for the command to return. A word of the kind
`method` does the same for the methods of a class; see
[Classes and objects from C](#classes-and-objects-from-c).

### Errors of light contexts

| Error | Where |
| --- | --- |
| `cannot pause: no light context runs the command` | a pause in a script that is not a light context |
| `cannot pause in a procedure another one called: ...` | in a procedure that the procedure of the light context called |
| `cannot pause inside a body a command runs: ...` | in a body, or in the script of `uplevel` |
| `cannot pause after other words of a command, which wait on the stack: ...` | in a word of another command after its other words |
| `cannot pause in try after its body, ...` | in a handler or the `finally` of `try` |
| `cannot pause in the body of lmap, ...` | in the body of `lmap` |
| `cannot pause: variable "s" holds a value made while the script runs, which no cell keeps` | a local variable no cell keeps |
| `cannot pause: variable "g" stands for another variable, which no cell keeps` | a local variable of `global` or `upvar` |
| `cannot pause: variable "v" was made while the script runs, which no cell keeps` | a local variable made by a name built at run time, `set $n 1` |
| `cannot pause: variable "l" holds a list made while the script runs, ...` | a list read from a variable |
| `cannot pause: a loop foreach goes over a list made while the script runs, ...` | `foreach` over a list from a variable or a command |
| `cannot pause: dict for goes over the keys and values of a dictionary, made while the script runs, ...` | `dict for` over a dictionary from a variable |
| `cannot pause: a tailcall waits for the procedure to end, which no cell keeps` | a pause after a jump or `tailcall` that waits, as one inside `catch` |
| `cannot pause: a method of an object runs at the bottom of the light context, whose cells keep no object` | a pause in a method or constructor of an object a script makes, which `tailcall` called in place of the procedure of the light context |
| `procedure "big" has 7 local variables, more than the 6 cells of the light context` | a `tailcall` or a jump to a procedure too large |
| `procedure "wide" needs 67 cells of the working stack, more than the 64 light contexts have` | a `tailcall` or a jump to a procedure whose stack is too large |
| `a light context cannot wait: its owner runs it` | `after ms`, or a command that asks to be called later |
| `the light context ran out of its 256 steps before it paused` | the steps ran out |
| `"stnad" isn't a procedure` | a word of the kind `proc` that names no procedure, at build time |

## Procedures called from C

Some code a program calls must end before the call returns: the rules of
an actor's keys, run once a turn, the mind of a guard, a movement by a
formula, the condition of a dialog, the expression that picks the part of
a tile to draw. Written as a procedure, it is called from C with numbers
for its words, and gives a number back:

```tcl
proc gate_pick {mod variant} {expr {$mod / 4}}
proc bot_hop_x {t} {expr {40*$t}}
```

```c
dgx_tcl_proc_t   pick = dgx_tcl_proc_find(&tcl, &unit, "gate_pick", 9);
dgx_tcl_number_t words[2] = {dgx_tcl_number_int(33), dgx_tcl_number_int(1)}, part;
if (dgx_tcl_proc_call(&tcl, pick, NULL, words, 2, 1000, &part) == DGX_TCL_CALLED_NUMBER)
    draw_part(part.i); /* 8 */
```

A release build keeps the name `gate_pick`, for the program to find the
procedure by it, when `KEEP gate_pick` names it; `dgx_tcl_proc_at()` finds
it by its number in any build.

### Numbers

```c
typedef struct
{
    bool is_float; /* which of the two it is */
    union
    {
        int32_t i;
        float   f;
    };
} dgx_tcl_number_t;

static inline dgx_tcl_number_t dgx_tcl_number_int(int32_t i);
static inline dgx_tcl_number_t dgx_tcl_number_float(float f);
```

A number given to a procedure called from C or taken from it, or a field
of an owner, is an integer or a float.

### dgx_tcl_proc_call

```c
dgx_tcl_called_t dgx_tcl_proc_call(dgx_tcl_t *tcl, dgx_tcl_proc_t proc, void *owner, const dgx_tcl_number_t *words, uint32_t n, uint32_t steps,
                                   dgx_tcl_number_t *result);
```

Calls a procedure with `n` numbers for its words and runs it to its end,
or until `steps` steps have run.

- `owner` is what its commands find in `call->owner`; `NULL` for none.
- `words` is `NULL` when there are none.
- `result` receives the number the procedure ended with, 0 when it ended
  otherwise; `NULL` when the result is not wanted.

| Result | What happened | `*result` |
| --- | --- | --- |
| `DGX_TCL_CALLED_NUMBER` | it ended with a number | the integer or the float, `is_float` telling which |
| `DGX_TCL_CALLED_DONE` | it ended with a value that is not a number: the empty string, a text, a list of more than one element, an integer that does not fit in 32 bits | 0 |
| `DGX_TCL_CALLED_FAILED` | an error ended it, or the call was refused | 0 |
| `DGX_TCL_CALLED_SPENT` | the steps ran out before it ended, which ended it | 0 |

A call whose words and result are numbers takes no memory from the heap;
the procedure itself may take some, for a list it builds. The call runs on
the working stack of a level of light contexts, as a light context does,
and holds nothing in the interpreter once it returns. With
`bot_hop_x` above and the float word 0.5, the result is the float 20.

### Rules

- The call runs the procedure the `dgx_tcl_proc_t` names, the one of its
  module, even when another of its name has been defined since, as
  `dgx_tcl_light_enter_proc()` does. The procedures it calls by name are
  found as any call finds them.
- The words go to its parameters, an integer or a float each, as a call
  with as many words gives them: a parameter left out takes its default
  value, and `args` the words past the others, as a list, which is memory
  of the heap. Too many or too few words are the error `wrong # args`.
- The commands it runs, and those of the procedures it calls, find `owner`
  in `call->owner`. After the call `call->owner` is again the owner of the
  code that made the call.
- It runs to its end: `dgx_tcl_light_pause()`, `after ms` and a command
  that asks to be called again later are errors in it. `tailcall` and
  `dgx_tcl_jump()` run another procedure in its place, whose result is
  that of the call. A command may run a body in it.
- The result is a number when the value the procedure ended with is an
  integer or a float, a text that reads as one, as `return 1` gives, or a
  list of one such element, `list 6`, as Tcl reads a number. The value is
  released either way, and so are those of an error a `catch` in it took:
  the call holds nothing once it returns.
- A procedure that ended with its last step, a `tailcall` of a command,
  has ended: the end of the call, which takes its result, is not a step.
  Nor is the end of a light context.
- An error that nothing catches, and the steps running out, are told to
  the error function with the chain of calls, as for a light context. An
  exception that leaves the procedure, `return -code break`, and
  `wrong # args` of the call itself, are at the line where the text of the
  procedure begins:

  ```
  wrong # args: should be "gate_pick mod variant"
  ```

- The function of any command, of a light context, of a procedure called
  from C or of another script may make a call, and the function of a
  command of the call may call or resume another: actors that sense each
  other, a key that starts an actor's move at once. Light contexts and
  calls share the levels, up to `light_depth` of the configuration of them
  one inside another, 4 by default.
- The call is refused from the functions that run inside the interpreter
  (see [Tasks](#tasks)).

`dgx_tcl_method_call()` calls a method of a class the same way; see
[Classes and objects from C](#classes-and-objects-from-c).

### Errors of procedures called from C

Besides the errors of the procedure itself:

| Error | Where |
| --- | --- |
| `cannot pause: a procedure called from C runs to its end` | a pause in it |
| `a procedure called from C cannot wait: it runs to its end` | `after ms`, or a command that asks to be called later |
| `the procedure called from C ran out of its 1000 steps before it ended` | the steps ran out |
| `dgx_tcl_proc_call() refused: no such procedure` | no procedure, or a procedure of a module that is not loaded |
| `dgx_tcl_proc_call() refused: a float word is no number` | a word that is NaN |
| `dgx_tcl_proc_call() refused: too many light contexts and calls from C run one inside another` | past `light_depth` |

A call is refused too, `DGX_TCL_CALLED_FAILED`, when there is no memory
for the working stack of its level.

## Classes and objects from C

A module may define classes as TclOO 8.6 does, with `oo::class create`
and `oo::define` at the top level of its files. What a class may contain
and the rules the scripts follow are in
[Classes and objects](tcl-reference-en.md#classes-and-objects). The
objects of a class are of one of two kinds, the same for a class, its base
class and every class below them:

- A class whose objects a script makes, by `new` or `create` written as it
  is anywhere in the module, is a class of objects. Each object keeps its
  variables, any Tcl values, and is a command by its name.
- Any other class is a class of owners. Its objects are structures the
  program gives: the owners of light contexts and of calls from C. Its
  variables are `int32_t` members of the owner, and it may read fields of
  the owner.

### Classes of owners

The actors of a game share most of their steps: a guard runs, falls and
climbs as the kid does, and only fights differently. A class gives the
steps, its methods, and the state they read and write, its variables. A
class below another takes its methods and defines again those it does
differently.

```tcl
const STEP 83

oo::class create kid {
    variable mod hp x y vy
    constructor {} {set hp 3}
    method run {} {frame 1 $STEP; tailcall my rest}
    method rest {} {frame 0 $STEP; tailcall my run}
    method spike_tick {} {
        frame 0 $STEP
        if {$mod == 255} {tailcall my spike_tick}
        incr mod
        if {$mod != 9} {tailcall my spike_tick}
        set mod 0
        tailcall my spike_tick
    }
    method fall {} {expr {$y + $vy}}
}

oo::class create guard {
    superclass kid
    variable hp shield
    constructor {} {set hp 5; set shield 2}
    method rest {} {incr shield; frame 5 $STEP; tailcall my run}
}
```

A guard that runs `run` of the kid goes on in its own `rest`: `my` calls
the method of the class of the object.

The description file of the set names the owner, the member that holds
the variables and how many it holds, and the fields the methods read:

```tcl
prefix act_
include actor.h
owner actor_t params 8 set
field x y vx vy now image
command frame {image int} {ms int}
```

`dgx_tclc -H` makes the enum of the fields, `ACT_FIELD_X`, `ACT_FIELD_Y`
and the others, in the order of the `field` lines; declares
`act_field_get()` and `act_param_set()`, which the program writes; and
puts the owner in the set, `act_commands`. The program:

```c
typedef struct
{
    int32_t params[8]; /* the variables of its class */
    float   x, y;
    int32_t vx, vy, now, image;
    DGX_TCL_LIGHT_OF(4) steps;
} actor_t;

dgx_tcl_number_t act_field_get(void *owner, uint32_t field)
{
    const actor_t *a = owner;
    switch (field) {
    case ACT_FIELD_X: return dgx_tcl_number_float(a->x);
    case ACT_FIELD_Y: return dgx_tcl_number_float(a->y);
    case ACT_FIELD_VY: return dgx_tcl_number_int(a->vy);
    /* ... */
    }
    return dgx_tcl_number_int(0);
}

dgx_tcl_status_t act_param_set(void *owner, uint32_t param, int32_t value)
{
    actor_t *a       = owner;
    a->params[param] = value;
    if (!rehearsing) actor_changed(a, param); /* the program's own */
    return DGX_TCL_OK;
}

void guard_start(actor_t *a)
{
    dgx_tcl_ooclass_t guard = dgx_tcl_class_find(&tcl, &unit, "guard", 5);
    dgx_tcl_light_init(&a->steps.light, 4);
    /* run of guard is procedure 0 of the module, as dgx_tclc -p tells */
    dgx_tcl_light_enter(&tcl, &a->steps.light, guard, dgx_tcl_proc_at(&tcl, &unit, 0));
}
```

The variables and the fields:

- A variable named by a `field` line is read only: the integer or the
  float that `act_field_get()` returns for its number.
- Any other variable is an `int32_t` of the `params` array, its parameter,
  numbered from 0. A class below has the variables of its base class under
  the same numbers, a name it declares again is the same variable, and its
  new names come after them: `hp` of the guard is `params[1]`, as for the
  kid, and `shield` is `params[2]`, after the `mod` and `hp` of the kid.
- In a method, `$hp`, `set hp 0`, `incr hp`, `$hp` in an expression and
  `info exists hp` read and write the `int32_t` where it lies in the owner,
  with no search. A variable of the class is not a local variable and
  takes no cell of a light context.
- A value written to a variable is a 32-bit integer, as for a linked
  `int32_t`, or an error that leaves the variable as it was. With `set` in
  the `owner` line, `act_param_set()` writes it, and may refuse it by
  returning `DGX_TCL_ERROR`. Without `set` the interpreter writes the
  memory itself. A game that rehearses the steps of an actor, running a
  copy of its record to see where it goes, has its function write the
  variables as usual and tell nobody.
- `constructor {} {body}` gives the variables their first values. No code
  of it is left: the values are for the tool that packs the modules of a
  game and gives a new owner its first values, which `dgx_tclc -p` writes.
  A class below begins with the values of its base class. The interpreter
  writes none of them: a variable holds what the program
  put there.
- The owner is the one given to `dgx_tcl_light_resume()` or
  `dgx_tcl_method_call()`. A call given `NULL` reaches no variable and no
  field: `can't read "hp": no owner runs the code`.

A set written by hand gives its owner as a `dgx_tcl_owner_t` in
`dgx_tcl_commands_t::owner`:

```c
typedef struct dgx_tcl_owner_t
{
    size_t             params;  /* offsetof() the int32_t array of the variables; SIZE_MAX for none */
    uint8_t            nparams; /* the variables it holds */
    uint8_t            nfields; /* the fields the scripts read */
    const char *const *fields;  /* their names, by their numbers */
    dgx_tcl_number_t (*get)(void *owner, uint32_t field);
    dgx_tcl_status_t (*set)(void *owner, uint32_t param, int32_t value); /* NULL: the interpreter writes */
} dgx_tcl_owner_t;
```

- An interpreter has one owner: a second set added with one is refused.
- A module whose class declares more variables than the owner holds, or
  that reads a field the owner does not have under the same number, is
  refused when it is loaded. At build time a class with more variables
  than the owner of the descriptions holds is the error
  `variable: class "guard" has more variables than the 8 the owner holds`.
- A build with [needs](#modules) keeps the code that runs classes only
  when a module of it has them, and the code that runs the fields of an
  owner only when a description file of it has an `owner` line or a module
  of it has a class with variables or reads fields. A build that keeps
  every built-in command, as one with the compiler on the chip does, keeps
  both. Any other refuses such a module:
  `module refused: it has classes this firmware leaves out, or spoiled
  ones`, `module refused: it uses fields of an owner this firmware leaves
  out`.

### Finding classes and methods

```c
dgx_tcl_ooclass_t dgx_tcl_class_find(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, const char *name, size_t len);
dgx_tcl_ooclass_t dgx_tcl_class_at(dgx_tcl_t *tcl, const dgx_tcl_unit_t *unit, uint32_t number);
```

A `dgx_tcl_ooclass_t` names a class by the number of its module, numbered
as for `dgx_tcl_proc_t`, and its number in the module; an `id` of 0 is
none. `dgx_tcl_class_find()` finds a class by name; in a
[release build](#debug-and-release) it finds only one that `KEEP` names.
`dgx_tcl_class_at()` finds class `number`, in the order `dgx_tclc -p`
gives, each after its base class; none past the last.

A method is found by the number `dgx_tclc -p` gives its procedure among
the methods of the class, with `dgx_tcl_proc_at()`. A method is not a
procedure for `dgx_tcl_light_enter_proc()`, `dgx_tcl_proc_call()` and
`dgx_tcl_proc_find()`, and a procedure is not a method for the calls that
take a class.

Only an exported method is entered from C. A method whose name begins
with a lower case letter is exported, any other is not, and `export` and
`unexport` change that, as in TclOO; `my` and a word of the kind `method`
reach any method.

After the lines of the procedures, `dgx_tclc -p` writes those of the
classes, each a Tcl list, class by class in the order of their numbers, a
base class before the classes below it:

- `class`, its name, its number and its base class: `{}` for none, or the
  class written in C it is below;
- `method`, the class, the name of a method an object of the class has,
  its own or its base class's, the number of its procedure, and 1 when the
  class exports it, else 0;
- `variable`, the class, the name, its number in the owner and its first
  value, for each variable of the object, those of the base class first;
- `field`, the class, the name and the number of the field, for each field
  the class declares.

Then come the [declarations](#commands-in-c) of the
description files and the enum members the files give. A method is among
the lines of procedures too, under its own name, which methods of several
classes may share: `rest 1 0` and `rest 4 0` below. The number and the
`method` lines tell them apart. For the kid and the guard:

```
run 0 0
rest 1 0
spike_tick 2 0
fall 3 0
rest 4 0
class kid 0 {}
method kid run 0 1
method kid rest 1 1
method kid spike_tick 2 1
method kid fall 3 1
variable kid mod 0 0
variable kid hp 1 3
field kid x 0
field kid y 1
field kid vy 3
class guard 1 kid
method guard run 0 1
method guard rest 4 1
method guard spike_tick 2 1
method guard fall 3 1
variable guard mod 0 0
variable guard hp 1 5
variable guard shield 2 2
```

### Running methods

```c
dgx_tcl_status_t dgx_tcl_light_enter(dgx_tcl_t *tcl, dgx_tcl_light_t *light, dgx_tcl_ooclass_t cls, dgx_tcl_proc_t method);
dgx_tcl_ooclass_t dgx_tcl_light_class(const dgx_tcl_light_t *light);
dgx_tcl_called_t dgx_tcl_method_call(dgx_tcl_t *tcl, dgx_tcl_ooclass_t cls, dgx_tcl_proc_t method, void *owner, const dgx_tcl_number_t *words,
                                     uint32_t n, uint32_t steps, dgx_tcl_number_t *result);
```

`dgx_tcl_light_enter()` puts a light context at the start of a method for
an object of class `cls`, the owner later given to
`dgx_tcl_light_resume()`. The method is one the class exports, by the name
it has there: its own, or one of a base class that the class does not
define again. It must take no words: no parameters, or a default value
for each. The record keeps the class, in which the methods it calls by
`my` are found; `dgx_tcl_light_class()` gives it, none for a light context
entered without one. It returns `DGX_TCL_ERROR` as
`dgx_tcl_light_enter_proc()` does, and also, ending the light context, for
no class or one of no module loaded, `no such class`; for a class of
objects; and for a procedure that is not a method the class exports.

`dgx_tcl_method_call()` calls a method with numbers for its words, for an
object of class `cls`, `owner`, as `dgx_tcl_proc_call()` calls a
procedure; the methods it calls by `my` are those of the class. Besides
the refusals of `dgx_tcl_proc_call()`, it is refused,
`DGX_TCL_CALLED_FAILED`, for no class or one of no module loaded, for a
class of objects, and for a procedure that is not a method the class
exports. With the guard above, whose `y` is 10 and `vy` 3, `fall` returns
the float 13.

A command written in C takes a method of the class of the object by a word
of the kind `method`, `command go {target method}`. It is a name written
as it is, which the compiler checks as a method of the class where the
call is written or of its base class, and which leads, when the command
runs, to the method of the class of the object, as `my` does. Such a word
stands only in a method. The command receives it as a `dgx_tcl_proc_t`,
for `dgx_tcl_jump()`; a jump to a method the class of the object does not
have is the error `cannot jump: the procedure is a method the class of the
object has not`.

### Objects the scripts make

A class of objects is the scripts' own: each object is a command by its
name, `counter#1` from `new` or the name given to `create`, whose
variables are Tcl values the object keeps, with a constructor of any words
and a destructor that `destroy` runs; see
[Classes and objects](tcl-reference-en.md#classes-and-objects). On the C
side:

- The program enters no method of such a class: `dgx_tcl_light_enter()`
  and `dgx_tcl_method_call()` refuse it, and a word of the kind `method`
  does not stand in one.
- `dgx_tcl_ref_remove()` takes the name of an object back and destroys the
  object as the end of the interpreter does, without its destructor.
- `dgx_tcl_deinit()` releases every object left, the last made first,
  without destructors, as no script can run then. An object of a class
  written in C is released by its type.
- A class written in C with a `constructor` line makes objects too; see
  [Classes in C](#classes-in-c).
- A build with [needs](#modules) keeps the code that runs objects only
  when a module of it makes them, of a class of its own or of a class
  written in C, or when `KEEP` names a class written in C that has a
  constructor: the calls by object names, the instructions of their methods
  and of their constructors. Another firmware refuses a module that makes
  objects: `module refused: it makes objects this firmware leaves out`.

### Errors of classes and objects

| Error | Where |
| --- | --- |
| `variable: class "guard" has more variables than the 8 the owner holds` | at build time: more variables than the owner of the descriptions holds |
| `module refused: class "guard" has 9 variables in the owner, and the owner holds 8` | a module that does not fit the owner of the set added |
| `can't set "hp": expected integer but got "1.5"` | a value that is no 32-bit integer, when the script runs |
| `can't set "y": variable is read-only` | a write of a field of the owner |
| `can't set "hp": the owner refuses the value` | the set function of the owner returned `DGX_TCL_ERROR` |
| `can't read "hp": no owner runs the code` | a call given no owner |
| `dgx_tcl_method_call() refused: procedure "Peek" is no method class "kid" exports` | a method the class does not export, or not one of the class |
| `dgx_tcl_proc_call() refused: procedure "run" is a method, which dgx_tcl_method_call() enters with the class of its object` | a method called as a procedure |
| `dgx_tcl_method_call() refused: the scripts make the objects of class "counter", which no owner the program gives is` | a method of a class of objects entered from C |
| `cannot jump: the procedure is a method the class of the object has not` | a word of the kind `method` that leads nowhere for the class of the object |

The errors of the class definitions themselves are listed in
[Classes and objects](tcl-reference-en.md#classes-and-objects).

## Classes in C

A library can give the scripts objects whose methods are its C
functions, as TclOO objects are: a class of [instances](#instances) with
a `constructor` line is a class of objects. A script class may derive
from such a class, and C may call methods of the script class. How the
scripts write classes and objects is told in the reference, in
[Classes and objects](tcl-reference-en.md#classes-and-objects).

### Objects of a class in C

The class is a command, and its `new` and `create` make an object, as
TclOO makes one. A set `meter.tcmd`:

```tcl
prefix mt_
include meter.h
type meter {meter_t *} meter_free
class meter meter
constructor meter {-unit any} {-scale int 1}
instance meter add {count int}
instance meter read
```

and its functions:

```c
dgx_tcl_status_t mt_meter_new(dgx_tcl_call_t *call, dgx_tcl_str_t unit, int32_t scale)
{
    if (!scale) return dgx_tcl_error(call, DGX_TCL_LIT("a meter of scale 0 counts nothing"));
    meter_t *m = meter_new(unit.text, scale);
    if (!m) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a meter"));
    return dgx_tcl_return_instance(call, m);
}

dgx_tcl_status_t mt_meter_add(dgx_tcl_call_t *call, meter_t *self, int32_t count)
{
    return dgx_tcl_return_int(call, meter_add(self, count));
}
```

```tcl
set m [meter new -unit kg]     ;# meter#1
$m add 3
meter create water -scale 2
water add 1
water destroy                  ;# meter_free()
```

- `constructor class word ...` describes the words of
  `class new ?word ...?` and of `class create name ?word ...?`, as a
  `command` line does. Its function is named by the prefix, the class and
  `_new`, and gets the words alone: the name of the object is the
  interpreter's business. The function gives the object to
  `dgx_tcl_return_instance(call, object)`, last, as the function that
  makes an instance does, and the result of the call is the name of the
  object. An error before that leaves no object and the name free:
  `meter new -scale 0` is the error `a meter of scale 0 counts nothing`.
- The methods are the `instance` lines of the class, called by their
  whole names, as TclOO calls them, with the object first. A call through
  a name written literally is laid out by the description and checked
  when the module is built, options and numbers included. A call through
  a name in a value, `$m add 3`, is laid out when it runs, its options
  told apart as for a path.
- `destroy` is a method every object has: it releases the object through
  its type, and no line describes it.
- A word of the type of the class, `{m meter}`, takes the object by its
  name, and `dgx_tcl_value_ref()` reads it. `dgx_tcl_ref_destroy()` and
  `dgx_tcl_ref_remove(tcl, "water")` destroy it, and the interpreter
  releases every object left when it ends. An object's name is letters,
  digits and `_`, or its class, `#` and a number.
- A class with a constructor is a command by its name: no command of the
  set has that name, no command makes its objects at paths, and its
  command table may describe nothing else: `mt_commands` holds the class
  alone.

The table of the class, `dgx_tcl_class_t`, gives the description of the
constructor in its member `ctor`. That description is named by the class
alone, and its first word, of the kind `DGX_TCL_NEW` of the class, is the
name of the object, which the adapter does not pass to the function. A
table written by hand for a class of instances leaves `ctor` zero.

A firmware that keeps only the commands its scripts call keeps the
constructor of a class whose objects they make, and the methods they call
by names written literally. `KEEP` names one as `meter add`, and
`KEEP meter` keeps the whole class, as for instances. A method called
only through a name in a value, `$m read`, is one the build cannot see:
`dgx_tclc` warns of it, and `KEEP` keeps it:

```
k.tcl:3: warning: this command is named only when the script runs, and the firmware keeps the commands of the core and in C that the scripts of its build call by their names, and those that KEEP of dgx_tcl_need() names (dgx_tclc -k)
```

### Script classes derived from a class in C

A client of a message broker, a peripheral or a component of ESP-IDF is
a class in C that a library gives, and a script derives a class from it
with methods of its own, which C calls when something arrives (see
[Methods called from C](#methods-called-from-c)):

```tcl
oo::class create sensor_link {
    superclass mqtt_client
    variable count
    constructor {args} {set count 0; next {*}$args}
    method on_message {topic payload} {incr count; puts "$topic: $payload"}
    method publish {topic text} {next $topic "[self]: $text"}
}
set c [sensor_link new -host broker.local]
$c connect
$c subscribe sensors/#
```

The family of a class in C:

- `superclass name` in `oo::class create` or `oo::define` names a class
  in C with a `constructor` line as it names a class of the module.
- The family of the class in C, the classes derived from it, is a family of
  objects whatever makes them. An object of it holds the C object the C
  constructor made, of the type of the class in C, and the variables of
  its own class, which are Tcl values.
- A class of the module is never the base of a class in C, and a family
  has at most one class in C, at its top, as a class has one base.
- A class in C without a constructor cannot be a base:
  `superclass: class "label" in C makes no objects: a class of the module is below one with a line constructor`.

Methods:

- The methods of the class in C are methods of the objects: through the
  name of the object, `$c subscribe sensors/#`, through `my subscribe`
  and through `next`. Each call is checked against its description, as a
  call on an object of the class in C is: at build time when the build
  sees its words, otherwise when it runs.
- A method of the module with the same name replaces the method in C, as
  TclOO lets a derived class define a method again, and `next` in it
  calls the method in C. `publish` above prepends the name of the object.
- `unknown method` lists both kinds:
  `unknown method "frobnicate": must be connect, destroy, go, publish or subscribe`.
- `unexport` takes a method in C out of the calls through the name of the
  object, as it does a method of the module.
- `tailcall my` of a method in C calls it as `my` does, with its words one
  by one or through `{*}`, and the calling method ends with its result,
  as a call of a method in C has no frame to leave. The same holds for
  `tailcall my` of a name that leads to a method in C for one class whose
  object may run the code and to a method of the module for another.

Construction:

- A class with no constructor of its own, and none above it in the
  module, gives the words of `new` and `create` to the C constructor,
  which makes the C object at once: `sensor_link new -host x`.
- A constructor of the module makes the C object with
  `next ?word ...?`, laid out by the description of the C constructor;
  the result of `next` is the object.
- A method in C called before that, or a word of the type of the class
  given the object then, is the error
  `object "sensor_link#1" has no mqtt_client in C yet: the constructor of its class makes one by next`.
- A constructor that ends without the C object, with `next` never called
  or caught when it failed, is the error
  `class "sensor_link" made no mqtt_client in C: its constructor makes one by next`,
  and the object goes as it does when a constructor fails.
- A second `next` is the error
  `object "sensor_link#1" has its mqtt_client in C already`.
- A C constructor that fails makes no object: the object goes, the name
  stays free, and the error is that of `new` or `create`.
- A C constructor called at once that returns without
  `dgx_tcl_return_instance()` is the error
  `the constructor of class mqtt_client made no object`. One that has
  paused first gives the empty result, and its object goes, as a C
  constructor of an object of its own class gives the empty result then.

Destruction and references:

- `destroy` runs the destructor of the module, when the class or a class
  above it has one, then releases the C object through its type. The
  program and the end of the interpreter release the object the same way,
  without the destructor, as for any object a script makes.
- The object is a reference of the type of the class in C, named by the
  name of the object: a word of that type takes it, `{c mqtt_client}`,
  and `dgx_tcl_value_ref()` gives the C object. The C constructor gives
  the object to `dgx_tcl_return_instance()` as for an object of its own
  class, and the release function of the type releases it.

The errors of such classes, besides those listed in
[Classes and objects](tcl-reference-en.md#classes-and-objects) in the reference:

| Error | When |
| --- | --- |
| `superclass: class "label" in C makes no objects: a class of the module is below one with a line constructor` | a class in C without a constructor is named as a base |
| `object "sensor_link#1" has no mqtt_client in C yet: the constructor of its class makes one by next` | a method in C, or a word of the type, before `next` in the constructor |
| `class "sensor_link" made no mqtt_client in C: its constructor makes one by next` | a constructor ended without the C object |
| `object "sensor_link#1" has its mqtt_client in C already` | `next` of the C constructor called twice |
| `the constructor of class mqtt_client made no object` | the C constructor called at once returned without `dgx_tcl_return_instance()` |
| `wrong # args: should be "sensor_link new ?-host value? ?-port value?"` | the words of `new` of a class with no constructor in the module, checked when the call runs; `create` names the object `name`: `wrong # args: should be "sensor_link create name ?-host value? ?-port value?"` |
| `wrong # args: should be "next ?-host value? ?-port value?"`, `wrong # args: should be "my publish topic text"` | the words of `next` and of `my` for the C constructor or a method in C |
| `module refused: it makes objects this firmware leaves out, or spoiled ones` | a module with such a class, loaded where the build keeps none |

The module names the C constructor for the base of the class at the top
of the family by the name of the class in C, and the methods in C in the
tables of its classes by the class and the method, as the names of the
subcommands of classes it calls. Loading links them to the descriptions
of the sets added, and refuses a module whose class in C is not added or
has another description. A build with [needs](#modules)
keeps the code that runs such classes only when one of its modules has
one, when `KEEP` names a class in C with a constructor, or when it keeps
every built-in command.

### Methods called from C

A `callback` line of a description file names a method the class in C
calls on its objects, and the names of its words, which are all texts:

```tcl
prefix mq_
include mqtt_link.h
type mqtt_client {mq_client_t *} mq_client_free
class mqtt_client mqtt_client
constructor mqtt_client {-host any} {-port int 1883}
instance mqtt_client connect
instance mqtt_client subscribe {topic any}
instance mqtt_client publish {topic any} {text any}
callback mqtt_client on_message topic payload
```

- A class of the module derived from the class defines the method,
  exported or not: C calls it as `my` does.
- The build checks that the method takes that many words, counting
  parameters with defaults and `args`:
  `method "on_message" cannot take the 2 words class mqtt_client calls it with: on_message topic payload`.
- An object whose class defines no such method, an object of the class in
  C itself among them, skips the call, as an event without a handler is
  dropped.
- A `callback` line stands after the `class` line of its class, which has
  a `constructor` line in the same file. The method and its words are
  named by letters, digits and `_`.

C names the object by the pointer its constructor gave to
`dgx_tcl_return_instance()`, names the method, and gives the words as
texts with their lengths, or `NULL` for the lengths when each text ends
with a NUL; the texts are copied. The method runs as
`$object on_message topic payload` would, as a new script at the global
level with the stack of `dgx_tcl_config_t::stack_cells`. An error in it
goes to the error function of the configuration, its chain of calls
ending with `(method called from C)`. When the object is destroyed before
the method runs, the call is dropped.

| Call | What it does |
| --- | --- |
| `dgx_tcl_method_start(&tcl, object, "on_message", texts, lens, n)` | from the task of the interpreter, a command written in C included: the method runs at the next turn. `DGX_TCL_OK`, a skipped call included. `DGX_TCL_ERROR`, with the error function told why, for an object of no class in C of the interpreter, a method no `callback` line of its class names, another count of words, no memory, a build that leaves these methods out, or a call from a place where it is refused |
| `dgx_tcl_method_post(&tcl, object, "on_message", texts, lens, n)` | from any task, the task of the interpreter included, but not from an interrupt: the message goes into the ring of the configuration, and the task of the interpreter takes it in `dgx_tcl_step()`. `false` when there is no ring, it is full, no `callback` line of the classes of the sets names the method with that many words, or the build leaves these methods out: the message is lost, as an event of `dgx_tcl_post_from_isr()` is |

With the class `sensor_link` above, a message of the topic `sensors/t`
with the text `21.5` prints `sensors/t: 21.5`.

The client of the set posts from the task of the MQTT component of
ESP-IDF, which calls its event handler:

```c
typedef struct
{
    dgx_tcl_t              *tcl;
    esp_mqtt_client_handle_t client;
    char                     host[64];
    uint32_t                 lost;
} mq_client_t;

/* in the task of the MQTT client: the message waits in the ring for the task of the interpreter */
static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    mq_client_t            *c = arg;
    esp_mqtt_event_handle_t e = data;
    if (id != MQTT_EVENT_DATA) return;
    const char *texts[] = {e->topic, e->data};
    size_t      lens[]  = {(size_t)e->topic_len, (size_t)e->data_len};
    if (!dgx_tcl_method_post(c->tcl, c, "on_message", texts, lens, 2)) c->lost++;
}

dgx_tcl_status_t mq_mqtt_client_new(dgx_tcl_call_t *call, dgx_tcl_str_t host, int32_t port)
{
    mq_client_t *c = calloc(1, sizeof *c);
    if (!c) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a client"));
    c->tcl = call->tcl;
    snprintf(c->host, sizeof c->host, "%s", host.text);
    const esp_mqtt_client_config_t config = {.broker.address = {.hostname = c->host, .port = (uint32_t)port, .transport = MQTT_TRANSPORT_OVER_TCP}};
    c->client = esp_mqtt_client_init(&config);
    if (!c->client) {
        free(c);
        return dgx_tcl_error(call, DGX_TCL_LIT("no client"));
    }
    esp_mqtt_client_register_event(c->client, MQTT_EVENT_DATA, on_event, c);
    return dgx_tcl_return_instance(call, c);
}

/* the client starts once the object holds it: a message posted before would be dropped */
dgx_tcl_status_t mq_mqtt_client_connect(dgx_tcl_call_t *call, mq_client_t *c)
{
    esp_mqtt_client_start(c->client);
    return DGX_TCL_OK;
}

/* the type releases the client: its task posts nothing after this */
void mq_client_free(mq_client_t *c)
{
    esp_mqtt_client_destroy(c->client);
    free(c);
}
```

The program gives the interpreter the ring and the event queue, and its
loop waits on both:

```c
static dgx_tcl_queue_t events;
static dgx_tcl_ring_t  messages;

dgx_tcl_queue_init(&events, 32);
dgx_tcl_ring_init(&messages, 2048);
const dgx_tcl_config_t config = {.memory = &memory, .queue = &events, .ring = &messages, .output = output, .error = failed};
dgx_tcl_init(&tcl, &config);
dgx_tcl_add_commands(&tcl, &mq_commands, NULL);
/* ... */
for (;;) dgx_tcl_step_wait(&tcl, 1000, -1);
```

The ring:

- The ring, `dgx_tcl_config_t::ring`, is bytes in which each message
  takes its own length: the texts of its words, 16 bytes, and 4 bytes for
  each word, rounded up to 4. Fixed slots, a count of messages each of
  the largest size, would hold fewer messages in the same RAM, as most
  messages are short.
- On a chip, `dgx_tcl_ring_init(&ring, bytes)` of `dgx_tcl_freertos.h`
  makes one on a ring buffer of ESP-IDF, whose items are never split,
  each with a header of 8 bytes. A message of two texts of 20 bytes takes
  72 bytes, so a ring of 2048 bytes holds some thirty such messages.
- On a computer, the ring of `host/tcl/dgx_tcl_host_ring.h`, built with
  `host/tcl/dgx_tcl_host_ring.c` and pthreads, holds as many messages as
  fit in the bytes given.
- A program may give functions of its own in a `dgx_tcl_ring_t`: room for
  a message, sending it, which tells whether the task of the interpreter
  is to be woken, the oldest message, and the end of reading it. Only
  these functions know about tasks and locks: the core of the interpreter
  knows nothing of FreeRTOS.
- `dgx_tcl_ring_deinit()` releases the ring once the interpreter is ended
  and no task posts to it.

How the messages are taken:

- The task of the interpreter takes the messages at each
  `dgx_tcl_step()`, one at a time. The method of the next message starts
  when no method C called is ready to run, the one before having paused
  or ended, so many messages use one stack at a time. Messages wait in the
  ring meanwhile, and one that finds the ring full is lost.
- The first message after the ring was found empty wakes the task, as an
  event does: it puts event 0, which is never a real event, into the
  queue of the configuration, `dgx_tcl_config_t::queue`, which
  `dgx_tcl_step_wait()` waits on and skips. Without a queue, the task
  takes the messages when its loop calls `dgx_tcl_step()`.
- An object takes only the messages posted after its C object was
  attached to it: when the C constructor gave it to
  `dgx_tcl_return_instance()`, at `new` or `create`, or at `next` in a
  constructor of the module. A message posted before, also while the C
  constructor runs, is dropped. So a library that may call back as soon
  as it makes its object starts doing so after the constructor, in a
  method such as `connect` above.
- A message holds the object, the `callback` line of the method, and the
  number the next attached object was to take; the object is looked up
  when the message is taken. An object destroyed meanwhile is not found.
  An object made later at the same address took a number of its own when
  its C object was attached, not lower than that of the message, so no
  message posted before reaches it.
- The release function of the type releases the object after the task of
  the library has stopped posting for it.
- `dgx_tcl_method_post()` reads no record of the interpreter that the
  interpreter's task changes, except the command sets added, by whose
  lines it checks the method, and those never change: the sets are added
  before any task posts, and the tasks stop posting before
  `dgx_tcl_deinit()`. `dgx_tcl_deinit()` drops the messages left in the
  ring, and a release function it calls posts nothing, as the sets are
  gone by then.

The errors:

| Error | When |
| --- | --- |
| `method "on_message" cannot take the 2 words class mqtt_client calls it with: on_message topic payload` | a method that cannot take the words of its line, at build time |
| `dgx_tcl_method_start() refused: no object of a class in C has the pointer` | a pointer that no live object of the interpreter has |
| `dgx_tcl_method_start() refused: class mqtt_client calls no method "on_mesage"` | a name no line of the class has |
| `dgx_tcl_method_start() refused: method "on_message" of class mqtt_client takes 2 words, not 1` | another count of words |
| `dgx_tcl_method_start() refused: the methods C calls are left out of this firmware` | a build that keeps none |
| `dgx_tcl_method_start() refused: called from the function of a watch, of a change, or of a type` | a call from the release function of a type, at the end of the interpreter too, or from the function of a watch or of a change; from the output or the error function the reason is `called from the output or the error function` |

The table of the class, `dgx_tcl_class_t`, gives the lines in its member
`callbacks`, `ncallbacks` of them, as `dgx_tcl_callback_line_t`: the name
of the method, the names of its words and their count. `dgx_tclc -H`
generates them; a table written by hand for a class whose methods C does
not call leaves `callbacks` and `ncallbacks` zero. A
build with [needs](#modules) keeps the code that takes the
messages and runs the methods only when one of its modules has a class
derived from a class in C with `callback` lines, when `KEEP` names such a class,
or when it keeps every built-in command; another build refuses both
calls.

## The compiler on the chip

The option `DGX_TCL_COMPILER`, "Compile Tcl on the chip: console, scripts
loaded at run time" under `DGX_ENABLE_TCL` in the DGX menu, puts the
compiler in the firmware: the same code as `dgx_tclc`. The firmware then
compiles text that arrives while it runs:

- a script the program holds as text, read from a file or the network,
  with `dgx_tcl_compile()`;
- commands typed on the serial port, with [the console](#the-console);
- the text of `eval` and `uplevel`, and the scripts and expressions that
  commands take from a substitution, as Tcl runs them; see
  [Evaluating text](tcl-reference-en.md#evaluating-text).

The firmware keeps every built-in command, since a text that arrives later
may call any of them; see [What it costs](#what-it-costs). Of the commands
written in C it has those of the sets the program has added; a build with
[needs](#modules) keeps those its scripts call and those `KEEP` names.
`dgx_tclsh` and the tests on the computer always have the compiler.

### dgx_tcl_compile

```c
dgx_tcl_status_t dgx_tcl_compile(dgx_tcl_t *tcl, const char *text, size_t len, const char *name, dgx_tcl_unit_t *unit);
```

Compiles a script into a module of the interpreter and loads it, as
`dgx_tcl_load()` loads one; `dgx_tcl_start()` then runs it.

- `text` is the script, not NUL-terminated, `len` bytes long.
- `name` is the name of its file, which errors give with the line; `NULL`
  for `""`.
- `unit` is where the module is kept, for `dgx_tcl_start()`.

Returns `DGX_TCL_OK`, or `DGX_TCL_ERROR` for an error in the script, a
module refused or no memory, with the message, the file and the line
given to the error function.

```c
static dgx_tcl_unit_t unit;
if (dgx_tcl_compile(&tcl, text, len, "menu.tcl", &unit) != DGX_TCL_OK) return;
dgx_tcl_start(&tcl, &unit, 256);
```

The text is compiled as `dgx_tclc` compiles a file, with three
differences:

- A name that is no command when the script is compiled, such as a
  procedure that a module loaded later or a later script defines, is
  looked up when the call runs, as in Tcl. A call of a name that nothing
  defines is then the error `invalid command name "x"`. `dgx_tclc` stops
  the build at it.
- A script or an expression that a command takes from a substitution,
  `expr $e`, `if $cond {...}`, `foreach x $l $body`, is compiled when it
  runs, as in Tcl. `dgx_tclc` stops the build at it, as it must be in
  braces there.
- The commands written in C it may call are those of the sets added to the
  interpreter, with their descriptions. A call of one is laid out and
  checked as `dgx_tclc -c` lays it out.

The text is compiled as it is given, as Tcl's `eval` takes a text: a CR
before an LF stays in it. `dgx_tclc` reads a file as `tclsh` does, with the
ends of its lines made LF, see [dgx_tclc](#dgx_tclc); a program that
compiles a file written with CR LF at the ends of its lines takes out the
CR before each LF itself. The console takes CR, LF and CR LF alike as the
end of a line.

The module lies in the memory of the interpreter, counted against its
limit, together with the text of the script, which the chain of calls of
an error quotes as in a module made by `dgx_tclc -g`. The text given may be
freed at once. The module stays until `dgx_tcl_deinit()`, as every module
does. In a firmware built with `DGX_TCL_RELEASE` it has no line tables;
see [Debug and release](#debug-and-release).

The program in [tcl_console](../examples/tcl_console) compiles a few
procedures for the LED of the board from a string at its start:

```c
if (dgx_tcl_compile(&tcl, led_script, strlen(led_script), "leds.tcl", &leds) != DGX_TCL_OK ||
    dgx_tcl_start(&tcl, &leds, 0) != DGX_TCL_OK)
    return;
```

### The console

A console runs commands that arrive as lines. Each command is compiled as
`dgx_tcl_compile()` compiles a text and runs as a script of its own, one
after another, while the other scripts go on.

- The result of each command, unless it is empty, goes to the output
  function of the configuration with a newline, as `tclsh` prints it. Its
  error goes to the error function, with the file `console`.
- A command may take several lines, as `tclsh` reads them: a line after
  which a brace, a bracket or a quote is still open, or that ends in a
  backslash, waits for the next. The error of a command, of a word inside
  it too, is told once its text is whole.
- A procedure a command defines and a variable it sets stay. The memory of
  the command goes back when it ends, or when the procedures it defined
  are defined anew.
- A class is defined in a file compiled whole, a module or the text of
  `dgx_tcl_compile()`, not in a command of the console, which goes once it
  has run: `oo::class create` and `oo::define` there are the error
  `oo::class is not taken in a line: a class is defined in a file, which is
  compiled whole`.

#### On a chip: dgx_tcl_console_step

```c
#include "dgx_tcl_freertos.h"

void dgx_tcl_console_init(dgx_tcl_console_t *console, dgx_tcl_t *tcl, uint32_t stack_cells);
int32_t dgx_tcl_console_step(dgx_tcl_console_t *console, uint32_t steps, int32_t max_ms);
```

`dgx_tcl_console_init()` sets up a console of an interpreter, which must
have the compiler on the chip. `stack_cells` is the stack of the script of
each command, as `dgx_tcl_start()` takes it; 0 takes that of the
configuration. The program gives the storage of the
`dgx_tcl_console_t`.

`dgx_tcl_console_step()` reads the standard input, the serial port that
`idf.py monitor` opens, and is the whole loop of the task:

```c
static dgx_tcl_console_t console;

dgx_tcl_console_init(&console, &tcl, 0);
for (;;) dgx_tcl_console_step(&console, 1000, -1);
```

- It reads what has come without waiting for it and echoes it. Backspace
  rubs out a character, a tab is a space, and Ctrl-C drops the command
  that runs, or the lines typed of one not yet complete.
- What is typed while a command runs, a pasted script too, is kept, up to
  `DGX_TCL_CONSOLE_AHEAD`, 1 KB, and taken when the command ends. What
  comes past that is lost, and the console says so.
- A line longer than 255 bytes (`DGX_TCL_CONSOLE_LINE` less one) is
  refused, and so is the command it belongs to.
- It runs the scripts with `dgx_tcl_step_wait()`, waiting at most 20 ms so
  that what is typed is read at once: `max_ms` is at most 20, and a
  negative one is 20. When a command has ended, its result is printed or
  its error told, and the prompt comes again: `%`, or `>` for the next line
  of a command. The prompt and the echo go to `stdout`, the result to the
  output function of the configuration.
- It returns what `dgx_tcl_step()` returned.

The console sets the standard input to read without waiting, with
`fcntl()`. The port itself keeps 128 bytes of what comes; the driver of
the port keeps more in its buffer while the scripts run:
`uart_driver_install()` and `uart_vfs_dev_use_driver()` for a UART,
`usb_serial_jtag_driver_install()` and `usb_serial_jtag_vfs_use_driver()`
for USB Serial/JTAG, as [tcl_console](../examples/tcl_console) installs
it. Where the input cannot be set so, the console asks `select()` whether
a byte has come, which needs that driver. Without either, it says once
that it cannot read the input, and the scripts go on.

[Getting started](tcl-start-en.md#the-console-on-the-board) shows a
session with this console on the CYD. `dgx_tclsh` compiles the lines typed
at its prompt in the same way.

#### A program's own input

```c
dgx_tcl_status_t dgx_tcl_console_line(dgx_tcl_console_t *console, const char *line, size_t len);
dgx_tcl_console_state_t dgx_tcl_console_poll(dgx_tcl_console_t *console);
void dgx_tcl_console_cancel(dgx_tcl_console_t *console);
void dgx_tcl_console_deinit(dgx_tcl_console_t *console);
```

A program with input of its own, such as a network connection or a
display with keys, gives each line to the console and steps the
interpreter itself:

- `dgx_tcl_console_line()` takes a line without its newline. When the
  command is complete, it is compiled and starts, to run at the next
  `dgx_tcl_step()`; an error of compiling goes to the error function at
  once. It returns `DGX_TCL_ERROR` and does not take the line while a
  command still runs; the program keeps such a line until the console is
  ready again. It also returns `DGX_TCL_ERROR` from the function of a
  command and without memory for the line, and then the error function is
  told why.
- `dgx_tcl_console_poll()`, called after each `dgx_tcl_step()`, prints the
  result of the command that has ended, or tells its error, and returns
  what the console waits for: `DGX_TCL_CONSOLE_READY`, a new command;
  `DGX_TCL_CONSOLE_MORE`, the next line of a command whose text leaves a
  brace, a bracket or a quote open or ends in a backslash;
  `DGX_TCL_CONSOLE_BUSY`, the end of the command that runs. The program
  shows its prompt by this.
- `dgx_tcl_console_cancel()` drops the command that runs, as Ctrl-C does,
  or the lines of one not yet complete.
- `dgx_tcl_console_deinit()` ends a console: its command is dropped and
  its memory goes back. `dgx_tcl_deinit()` ends the consoles of the
  interpreter that are left, after which this call does nothing.

None of them is called from the function of a command.

```c
static dgx_tcl_console_t console;
dgx_tcl_console_init(&console, &tcl, 0);

/* a line has come from the network */
if (dgx_tcl_console_line(&console, line, len) != DGX_TCL_OK)
    keep_for_later(line, len); /* a command still runs */

/* the loop of the task */
for (;;) {
    int32_t wait = dgx_tcl_step(&tcl, esp_timer_get_time() / 1000, 1000);
    switch (dgx_tcl_console_poll(&console)) {
    case DGX_TCL_CONSOLE_READY: show_prompt("% "); break;
    case DGX_TCL_CONSOLE_MORE: show_prompt("> "); break;
    case DGX_TCL_CONSOLE_BUSY: break;
    }
    /* ... sleep for at most wait ms, or until a line comes ... */
}
```

### Text compiled while the scripts run

How `eval`, `uplevel`, `after` and the commands that take scripts from a
substitution compile and run their text, what a firmware without the
compiler on the chip runs, and the errors it gives instead, are in
[Evaluating text](tcl-reference-en.md#evaluating-text).

### What it costs

- Flash: built with ESP-IDF 6.1 and optimized for size (`-Os`), the
  option adds 110 KB to a firmware for an ESP32 or an ESP32-S3 that runs
  scripts with every built-in command, and 131 KB for an ESP32-P4;
  optimized for speed (`-O2`), 143 KB, 144 KB and 164 KB. Each firmware
  is compared with the same one without the option, which keeps every
  built-in command too.
  A firmware whose scripts are compiled at build time and call a few
  commands keeps every built-in command with it as well; see
  [Size](#size).
- Stack: compiling a text takes stack of the task that runs the scripts,
  more for each level of nesting of the text, a script in braces or in
  brackets inside another; how much depends on the command whose script it
  is and on the optimization. The option `DGX_TCL_COMPILER_DEPTH`,
  "Deepest nesting of Tcl compiled on the chip", 8 by default, 4 to
  32, is the deepest nesting a text may have. Past it the text is the
  error `nesting too deep`, never a stack overflow. The figures are in
  [Stack](#stack) below.
- Memory: while it compiles, the compiler takes memory of the
  interpreter, counted against its limit: from 3.5 KB for a short command
  to about 8 KB for a procedure of a few lines, more for a longer text,
  measured on an ESP32. It gives the memory back when it is done. The
  module of a text that stays takes some 0.5 to 1 KB for a command or a
  short procedure: its code, its text, and the records of the interpreter.

### Stack

The stack a task took, in bytes, from its start to the end of one script:
the most it used, read with `uxTaskGetStackHighWaterMark()`. Measured on an
ESP32-S3 (ESP32-S3-Zero) with ESP-IDF 6.1, `DGX_TCL_COMPILER_DEPTH` 8, the
firmware optimized for size (`-Os`) and for speed (`-O2`). Each script ran
in a task of its own; "nested 8 levels" is a text whose command holds
the same command in its script eight times over.

| What the script does | `-Os` | `-O2` |
| --- | --- | --- |
| runs a module compiled with the firmware, nothing compiled on the chip | 1,612 | 1,676 |
| `dgx_tcl_compile()` of one command | 3,356 | 3,628 |
| `dgx_tcl_compile()`, `if` nested 8 levels | 6,460 | 8,572 |
| `dgx_tcl_compile()`, `try ... finally` nested 8 levels | 8,556 | 10,060 |
| `eval` of one command | 4,348 | 4,732 |
| `eval`, `if` nested 8 levels | 7,548 | 9,724 |
| `eval`, `try ... finally` nested 8 levels | 9,516 | 11,276 |
| `eval`, the `script` word of a command in C nested 8 levels, in a procedure | 16,492 | 19,228 |

Each level of nesting takes about:

| The script of | `-Os` | `-O2` |
| --- | --- | --- |
| `if` | 400 | 620 |
| `try ... finally` | 650 | 820 |
| a `script` word of a command in C | 1,520 | 1,810 |

The console compiles a line as `dgx_tcl_compile()` does; `eval` in a
running script takes about 1 KB more. To size the stack of the task that
runs the scripts, add to what the program itself takes there the row of the
deepest text it is to compile, or the cost of one command and a level of
the second table for each level of nesting, up to
`DGX_TCL_COMPILER_DEPTH`:

- `if` and `try` nested 8 levels take at most 9.3 KB with `-Os` and
  11 KB with `-O2`, `eval` included.
- The `script` words of commands in C of the program nest at a higher
  cost: `eval` of one command, 4.3 KB with `-Os` or 4.7 KB with `-O2`, plus
  1.5 or 1.8 KB a level, 16.1 KB and 18.8 KB for 8 levels. A smaller
  `DGX_TCL_COMPILER_DEPTH` lowers the most a text can take: with 4 levels,
  about 11.7 KB with `-O2`.

[tcl_console](../examples/tcl_console) gives its task 12 KB: enough for the
lines typed and for `eval` of `if` and `try` nested 8 levels, at most
11 KB with `-O2`. Its firmware has no command in C that takes a script. A
program that adds such commands to the console needs more: 20 KB covers
their `script` words nested 8 levels with `-O2`.

## Tools on the computer

`make -C examples/tcl_host` builds both tools into
`examples/tcl_host/build-host/`, from the same sources as the interpreter,
in a shell where ESP-IDF is not activated: its linker does not link
programs for the computer. `make -C examples/tcl_host run` also builds and
runs the example: a thermostat written in Tcl, run by a C program that
gives it commands, a structure, an object and events of its own. See
[Getting started](tcl-start-en.md#tcl-on-the-computer).

A program of one's own on the computer includes `host/dgx_host.mk` in its
`Makefile` and builds the interpreter from `DGX_HOST_SRCS_TCL`, with
`DGX_HOST_CPPFLAGS_TCL`, `DGX_HOST_CPPFLAGS`, `DGX_HOST_CFLAGS` and
`DGX_HOST_LDLIBS`. The queue of `dgx_tcl_freertos.h` and the `gpio`
commands are built only with ESP-IDF and are left out. A program whose
threads post methods to the scripts adds the ring of
`host/tcl/dgx_tcl_host_ring.h`: `DGX_HOST_SRCS_TCL_RING`,
`DGX_HOST_CPPFLAGS_TCL_RING` and `DGX_HOST_LDLIBS_TCL_RING`.
[examples/tcl_host/Makefile](../examples/tcl_host/Makefile) builds its
program this way.

### dgx_tclc

`dgx_tclc` is the compiler, the same code that the firmware build runs;
the build makes its own copy, see [Modules](#modules).

```
dgx_tclc [-c commands.tcmd]... [-m library.dgxt]... [-o module.dgxt] [-l module.lines] [-L] [-g] [-S] [-u used.txt] [-k name]... [-p procs.txt] [-P phrases.txt] file.tcl ...
dgx_tclc -r [-c commands.tcmd]... [-m library.dgxt]... file.tcl ...
dgx_tclc -H commands.tcmd [-O old/commands.tcmd]... [-c commands.tcmd]... [-u used.txt]... [-k name]... [-o name]
dgx_tclc -T build.c [-c commands.tcmd [-i function | -n]]... [-u used.txt]... [-k name]...
dgx_tclc -w module.lines [-w module.lines]... [error.txt]
```

| Option | What it does |
| --- | --- |
| `-c file` | a description file of commands written in C, for the checks at build time; may be given several times, in any order. The build gives the files of DGX and of every extension |
| `-m file` | a module compiled before, a [library](#libraries) whose procedures and structs the files call; may be given several times, in the order the modules are loaded, a procedure of a later one hiding one of the same name of an earlier one |
| `-o file` | the module to write |
| `-g` | keeps the text of the scripts in the module, for the chain of calls in error messages |
| `-l file` | leaves the line tables out of the module and writes them to the file, as a [release build](#debug-and-release) does: an error in the module names places in it instead of lines. It also leaves out the names of the procedures nothing calls by name; the file keeps them |
| `-L` | with `-l`: every procedure keeps its name, as a library of other modules and a firmware with the compiler on the chip need. The build gives it to the needs that others name among their `LIBRARIES`, and to every need when the compiler on the chip is on |
| `-w file` | a file of line tables written by `-l`, one for each module; may be given several times. `dgx_tclc` then reads the text of an error, from the file named after the options or from the standard input, and prints it with each place of a module without lines turned into the line; then each place as `file:line:` with the text of that line |
| `-S` | prints the listing of the instructions |
| `-p file` | writes a line for each procedure of the module, in the order of its table: a Tcl list of its name, its number and the number of its local variables, including the procedures whose names the module leaves out. The name is quoted as a list element, `{b c}`, `{#f}`, with a newline in it written `\n`, so each procedure takes one line; see [Light contexts](#light-contexts). Then the lines of the classes and of the declarations, see [Classes and objects from C](#classes-and-objects-from-c); then a line for each member of an enum a file gives: `enum`, the file, the enum, the member and its number, `enum guard.tcl game distance 3`, see [Constants and enums](tcl-reference-en.md#constants-and-enums) |
| `-P file` | writes a line for each phrase of the module, a text its calls give to a word of the kind `phrase`: its number, the class, the text, the file and the line; then a line for each call with phrases, see [Phrases](#phrases) |
| `-r` | runs the module on the computer instead of writing it; goes only with `-c` and `-m`, see [Scripts run on the computer](#scripts-run-on-the-computer) |
| `-u file` | writes the built-in commands and the commands written in C that the module calls, a line each: `core lsort`, `core dict get` for a subcommand the module calls directly, which the firmware keeps with the whole command, `command gpio set`, and `command gpio` for any subcommand; the subcommands of classes as `instance label configure`, and `instance label` for any; the constructor of a class written in C as `constructor meter`; and what runs the classes the module has, a line each: `owner` for variables of a class in the owner or fields it reads, `classes` for any class, `objects` for objects a script makes, and `below mqtt_client` for a class below the class written in C of that name. It also warns of each call of a command named only at run time |
| `-k name` | a command the files may call by a name made at run time, as `KEEP` of `dgx_tcl_need()` names it; with it, the warnings of `-u` are not printed. With `-H` and `-T`: a command to keep, a class with all its subcommands, a subcommand of a command or of a class, `label configure`, `ALL`, or `CORE`: every built-in command and none written in C, as a firmware with the compiler on the chip keeps them |
| `-H file` | makes the header and the C file of a description file, its commands and its structures: `adc.tcmd` gives `adc_tcl.h` and `adc_tcl.c` in the current folder, `-o name` gives `name.h` and `name.c`. `-c` names the other description files of the build, which declare the enums and the constants it uses, and are read to find a command described twice; `-u` reads the files of the modules, and then the table holds only the commands they list and those `-k` names. The constants of the file are macros of the header. A file of `const` and `enum` lines only makes the header alone, its constants and the members it gives, read after the files `-c` names, which declare its enums |
| `-O file` | with `-H`: the description file as it was in an earlier version, whose modules the program is to run; may be given several times. The build gives the files after `OLD`, see [Changing the commands of a set](#changing-the-commands-of-a-set) |
| `-T file` | makes the C file of a build that keeps only the commands its modules call, in place of `src/tcl/build_all.c`: the built-in commands the files of `-u` list or `-k` names, and the sets of `-c` that `dgx_tcl_init()` adds, each by the function `-i` names after it or with no `ctx`, or, after `-n`, not at all |

- The files given together make one module. With neither `-o` nor `-S`
  they are only checked.
- An error is printed as `file:line: message`, which an editor can jump
  to, and the exit code is then 1. A warning is printed as
  `file:line: warning: ...`:

  ```
  menu.tcl:2: warning: this command is named only when the script runs, and the firmware keeps the commands of the core and in C that the scripts of its build call by their names, and those that KEEP of dgx_tcl_need() names (dgx_tclc -k)
  ```

- A variable that a procedure or a method reads and that nothing in it
  gives a value is warned of: as a rule its name is misspelled. The
  warning suggests the closest name among the constants, the parameters
  and the other variables, when there is one:

  ```
  k.tcl:3: warning: no value is given to the variable "NEARR" in this procedure; did you mean "NEAR"?
  ```

  The module is still written, and reading the variable is the error
  `can't read "NEARR": no such variable` when the script runs. There is no
  warning when the variable may get a value: its name stands in the
  procedure without the dollar sign, as in `set x 1`, `global x` or
  `fill x`; a procedure that uses `upvar`, `uplevel` or `tailcall` names it;
  or the procedure makes names or scripts at run time, as `set $name 1` and
  `eval $script` do. Code outside procedures is not checked.

- A file is read as `tclsh` reads one: CR LF at the end of a line, as an
  editor of Windows or git with `autocrlf` writes it, and a CR alone are
  LF. A backslash at the end of such a line goes on with the line, and a
  word that goes over lines has no CR in it. Files of descriptions,
  `.tcmd`, are read the same way, and so are the file and the lines typed
  of `dgx_tclsh`.
- A file is written only when its contents change, so that a build makes
  nothing again when nothing changed.
- An output that is a file `dgx_tclc` reads, by the same name or another,
  a link among them, is refused, as a C compiler refuses one, and so is a
  folder: `dgx_tclc -o keep.tcl keep.tcl` stops with
  `keep.tcl: is a file dgx_tclc reads, which the output would replace`.
  The file is told by its device and number, which the C library of
  MinGW does not give: there the check is not made.

### dgx_tclsh

`dgx_tclsh` is the Tcl of DGX on the computer:

```
dgx_tclsh [-stack cells] [file.tcl]
```

- Given a file, it compiles the whole file as `dgx_tclc` compiles it, and
  runs it only when it compiles.
- Without a file it runs the lines typed at its prompt, each command
  compiled as [the console](#the-console) of a chip compiles it, into one
  interpreter. A command that no line has defined yet is looked up when
  the call runs, and a script or an expression from a substitution is
  compiled then, as in Tcl. At a terminal it prints the result of each
  line, as `tclsh` does.
- It knows the built-in commands and
  [`esp_log`](tcl-reference-en.md#the-esp_log-commands), so the language can
  be tried without a board. Other commands written in C need a program: a
  script that calls them is compiled against their descriptions by
  `dgx_tclc -c` and run by the program, as in
  [tcl_host](../examples/tcl_host).
- Pauses take the time they say, by the clock of the computer, which
  `uptime` reads too. A file ends when no script is ready and none waits
  for a time.
- The scripts of `after` that a line starts run while the prompt waits for
  the next line, each at its time. What they print starts on a new line,
  and the prompt is shown again below it; text typed before that stays in
  the line being typed. When the input ends, the scripts still waiting for
  their time run as at the end of a file, and then `dgx_tclsh` exits.
  Built with MinGW on Windows, it has no `poll()` for the standard input:
  there the scripts due while the prompt waits run when the next line
  comes.
- An error that no script catches is printed with its chain of calls, and
  the exit code is then 1.
- `-stack` sets the stack of a script in cells, 10000 unless given.

## Library functions

A sensor library or an ESP-IDF driver can be given to the scripts
without a function written for each command. A script cannot call a C
function by name at run time: the firmware has no table of symbols and
types, the linker drops the functions nobody calls, and a wrong type
would corrupt memory. Instead a `bind` line of a description file binds a
command to a function, and the build generates the adapter that calls
it. The calls are checked at build time as those of any command written
in C, and the C compiler checks the adapter against the header of the
library. The temperature sensor of the ESP32-S3, from the ESP-IDF
driver:

```tcl
prefix tcl_tsens_
include driver/temperature_sensor.h
errors esp_err
type tsens temperature_sensor_handle_t
bind tsens enable  temperature_sensor_enable {s tsens}
bind tsens disable temperature_sensor_disable {s tsens}
bind tsens celsius temperature_sensor_get_celsius {s tsens} {t out float}
```

The adapter the build generates for `tsens celsius`:

```c
static dgx_tcl_status_t adapt_tcl_tsens_celsius(dgx_tcl_call_t *call, const dgx_tcl_value_t *w)
{
    float out_t = 0;
    esp_err_t code = temperature_sensor_get_celsius(
        (temperature_sensor_handle_t)dgx_tcl_word_ref(&w[0]),
        &out_t);
    if (code != ESP_OK) return dgx_tcl_error_code(call, esp_err_to_name(code), "ESP_ERR", esp_err_to_name(code), (int32_t)code);
    return dgx_tcl_return_float(call, out_t);
}
```

The program installs the sensor, which takes a structure of settings,
and lends it to the scripts:

```c
temperature_sensor_handle_t chip;
const temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
ESP_ERROR_CHECK(temperature_sensor_install(&config, &chip));
dgx_tcl_ref_add(&tcl, "&chip", &tcl_tsens_tsens_type, chip);
```

The set needs no `ctx`: declared with `dgx_tcl_commands(tsens.tcmd)`, it
is added by `dgx_tcl_init()`, see [Adding a set](#adding-a-set).

```tcl
tsens enable &chip
puts [format "%.1f C" [tsens celsius &chip]]
```

- `bind name ?subcommand? function ?word ...?`: the words are the
  arguments of the function, in its order. One word without braces after
  the name is the function; two are the subcommand and the function. The
  words of the function are written in braces.
- A word of the command is written as for `command`: `int`, `float`,
  `bool`, `uint32`, `int64`; `any`, which the function gets as a `const char *`;
  `enum`, which it gets as the number of the word, an `int`; and a type
  described by a `type` line. Options and flags work as for `command`.
- The number of a word of an `enum` is its place in the list, from 0, so
  a C `enum` whose values are not 0, 1, 2 and so on in that order needs a
  function of its own. So do the kinds that have no counterpart in C:
  `list`, `var`, `body`, `script`, `expr`, `value`, `args` and
  `callback`, and `bytes`, which would be two arguments of the function.
- `{t out float}` is a value the function writes through a pointer, and
  `{n return int}` is its return value. Their kinds are `int`, which is
  `int` in C, `int8`, `int16`, `int32`, `int64`, `uint8`, `uint16`,
  `uint32`, `float`, `bool` and a type. The pointer must be of exactly the type the
  function takes: on the ESP32 an `int32_t` is a `long`, so a function
  that writes an `int` takes `{n out int}`. A `uint32` above 2147483647
  reads as a negative integer with the same 32 bits, as a `uint32` field
  does.
- What the function writes and returns, in the order of the line, is the
  result of the command: one value as it is, several as a list,
  `lassign [sensor read $s] t h`.
- A reference given out, `{dev out sensor}` or `{dev return sensor}`, is
  a new reference without a name, held by the interpreter and released
  through its type. It is the only result, and `NULL` is an error:
  `sensor_open gave no sensor` for a function `sensor_open`.
- `errors esp_err` before the `bind` lines says that their functions
  return `esp_err_t`. A code other than `ESP_OK` is a Tcl error whose
  message is `esp_err_to_name()` of the code and whose `-errorcode` is
  `ESP_ERR ESP_ERR_INVALID_STATE 259`. `errors none` ends that, for
  functions that return nothing or a value. A function with a `return`
  word gives its return value, and no code is checked.
- A library with codes of its own describes them:
  `errors i2c_dev i2c_dev_err_t I2C_DEV_OK i2c_dev_err_name` gives the C
  type of the codes, the code of success, and the function that names a
  code. The error is then made as for `esp_err`: its message is what that
  function gives, and its `-errorcode` is the name of the line in
  capitals, what the function gives, and the number:
  `I2C_DEV I2C_DEV_NACK 3`. A function that gives a sentence rather than
  a name puts the sentence in the middle.

What a `bind` line cannot do:

- A function that blocks, such as `vTaskDelay()` while a sensor measures
  or a read with a timeout, stops the task of the program and every
  script with it, not just the script that called it. A long one needs a
  command of its own that asks to be called again, see
  [Pauses and bodies](#pauses-and-bodies).
- A device made from a structure of settings is made by the program in
  C, which lends it to the scripts, as `&chip` is above.
- Callbacks, arrays and byte buffers.
- A function that gives out a handle the library keeps for itself: a
  reference given out is released through its type, so that type must
  not release anything, or the command needs a function of its own.
- The order in which objects go: a device made on a bus is held by the
  library or the program, not by the interpreter, see
  [References to objects](#references-to-objects).

## The gpio, dgx, romfs and vector sets

DGX ships five command sets. The scripts' side of them, every command
with its words, results and errors, is in the reference, in
[The gpio commands](tcl-reference-en.md#the-gpio-commands),
[The dgx commands](tcl-reference-en.md#the-dgx-commands),
[The romfs commands](tcl-reference-en.md#the-romfs-commands),
[The vector commands](tcl-reference-en.md#the-vector-commands) and
[The esp_log commands](tcl-reference-en.md#the-esp_log-commands). This
section tells what the program does to give them to the scripts.

### The gpio set

`gpio mode`, `gpio set`, `gpio get`, `gpio wait` and `gpio on` work on
the pins of the chip; a build on the computer has no `gpio` set. DGX
declares the set with
`dgx_tcl_commands(src/tcl/gpio.tcmd INIT dgx_tcl_gpio_init)`, so in a
build that compiles scripts `dgx_tcl_init()` adds it when the scripts
call one of its commands, and a firmware whose scripts call none holds
nothing of it. A program without needs adds it itself with
`dgx_tcl_gpio_init(&tcl)` of `dgx_tcl_gpio.h`. A program whose scripts
call it must not, as the set would be added twice and refused.
`dgx_tcl_gpio_init()` returns `DGX_TCL_ERROR` when a `gpio` command
already exists or there is no memory, and tells the error function why.

`gpio mode`, `set` and `get` need nothing more. `gpio wait` and `gpio on`
need two things from the program:

- The GPIO interrupt service, which the program installs, as it is its
  choice for the whole chip:

  ```c
  gpio_install_isr_service(0);
  ```

  Without it, both commands are the error
  `pin 0 has no interrupt: the program has not called gpio_install_isr_service()`.
- The event queue of the configuration, through which the edges come,
  see [Running scripts](#running-scripts). Without
  it, both are the error
  `pin 0 has no interrupt: the configuration of the interpreter has no queue of events`.

How the set works:

- It turns on the interrupt of a pin for the edges the scripts wait for
  and handle, falling edges alone, rising edges alone or both, and turns
  it off when none is left.
- The interrupt posts the event of the edge with
  `dgx_tcl_post_from_isr()`, as in [Events of a set](#events-of-a-set).
  Its value is the level after the edge: 0 at a falling edge, 1 at a
  rising one, and the level read from the pin for `any`. The loop of the
  program passes these events on with those of every other set.
- The interrupt lies in IRAM, so the service may be installed with
  `ESP_INTR_FLAG_IRAM`, and edges still come while the flash is being
  written. The `dgx_tcl_t` and its queue must lie in internal RAM.
- The pins serve one interpreter, the last that added the set. The
  interrupts the set turned on for another interpreter are turned off,
  and `gpio wait` and `gpio on` of the other are the error
  `the pins serve another interpreter`.
- `dgx_tcl_deinit()` leaves the interrupts of the handlers on until the
  set is added again, and they go on reading the `dgx_tcl_t` and putting
  events in its queue. Both must therefore stay where they are, as static
  ones do.

[tcl_hello](../examples/tcl_hello) runs a pin handler on the CYD.

### The dgx set

The `dgx` set draws on screens: a display the program lends, or a screen
in memory a script makes. In a build that compiles scripts,
`dgx_tcl_init()` adds it when the scripts call one of its commands, and
a firmware whose scripts call none holds nothing of it. A program without
needs adds it itself with `dgx_tcl_add_commands()` of
`dgx_tcl_draw_commands`, of `dgx_tcl_image_commands` for pictures, of
`dgx_tcl_charts_commands` for charts, of `dgx_tcl_writings_commands` for
handwritten text, of `dgx_tcl_strokes_commands` for lines drawn part by
part, of `dgx_tcl_qrs_commands` for QR codes, with `DGX_ENABLE_VSCREEN` of
`dgx_tcl_vscreen_commands` and, for JPEG pictures,
`dgx_tcl_jpegs_commands`, and with `DGX_ENABLE_MORPH` of
`dgx_tcl_morphs_commands`, which the headers generated by the build
declare, `dgx_draw_tcl.h`, `dgx_image_tcl.h`, `dgx_chart_tcl.h`,
`dgx_writing_tcl.h`, `dgx_stroke_tcl.h`, `dgx_qr_tcl.h`, `dgx_vscreen_tcl.h`,
`dgx_jpeg_tcl.h` and `dgx_morph_tcl.h`. The calls of the program are in `dgx_tcl_draw.h`.

The program lends the scripts what they draw on and with:

```c
#include "dgx_assets.h"
#include "dgx_fonts.h"
#include "dgx_tcl_draw.h"

static dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(8 * 1024);

dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, display);
dgx_tcl_ref_add(&tcl, "&title", &dgx_tcl_draw_font_type, (void *)&dgx_font_title);
dgx_tcl_ref_add(&tcl, "&font", &dgx_tcl_draw_font_type, (void *)&dgx_font_body);
dgx_tcl_draw_memory(&pixels);

/* a picture made by dgx_image_need(sun ...) in the CMakeLists */
static dgx_image_file_t sun;
if (dgx_image_file_open(dgx_asset_sun, dgx_asset_sun_size, &sun) == ESP_OK)
    dgx_tcl_ref_add(&tcl, "&sun", &dgx_tcl_image_picture_type, &sun);
```

- A screen is a [reference](#references-to-objects), the same for a
  display and for a screen in memory: every drawing command takes either.
  The program makes its display, with the bus and the driver, which know
  nothing of Tcl, and lends it, or any screen of its own, under a name.
  The interpreter never releases it, and a script cannot destroy it. A
  program with two displays lends two names.
- A font is a reference too: one of the fonts the program asks for in its
  CMakeLists with `dgx_font_need()`, lent under a name. A font is a
  constant, so the call casts it to `void *`. There is no table of all the
  fonts of DGX by name, and a font the program does not lend is not in
  the firmware. `dgx text draw` takes the font named `&font` unless `-font`
  names another.
- A picture is a reference too: a file of pictures the program asks for
  with `dgx_image_need()` and opens with `dgx_image_file_open()`. The file
  lives as long as the scripts may use it; a static one, as above, does.
- A chart is a reference: one a script makes by `dgx chart new`, or the
  program's own `dgx_chart_t`, set up with its series and values and lent
  as `dgx_tcl_ref_add(&tcl, "&weather", &dgx_tcl_chart_type, &chart)`.
  The commands push values into a lent chart and draw it as one of a
  script; `dgx chart series` refuses it, and its axes are drawn when a script
  asks, not again by the chart, as a program in C draws them, and take no
  drawing memory. `dgx chart push` takes at most 8 values, so a lent chart of
  more series is pushed from C.
- A table of colors for screens of 8 bits is a reference: one a script
  makes by `dgx lut new`, or the program's own `uint16_t [256]` of RGB565, as
  [dgx_lut.h](../include/dgx_lut.h) fills it, lent as
  `dgx_tcl_ref_add(&tcl, "&heat", &dgx_tcl_lut_type, heat)`. The scripts
  only read a lent table, so it may be a constant, cast to `void *`. One the
  scripts may change too is lent as a vector of 256 elements of
  `DGX_TCL_VECTOR_RGB565`, or, for `-dither`, of `DGX_TCL_VECTOR_RGB888`, see [The vector set](#the-vector-set).
- A JPEG picture for `dgx jpeg` is the bytes of its file, or a reference: one
  of `romfs jpeg`, or the program's own `dgx_jpeg_t` of
  [dgx_jpeg.h](../include/dgx_jpeg.h) with a picture in memory, lent as
  `dgx_tcl_ref_add(&tcl, "&photo", &dgx_tcl_jpeg_type, (void *)&photo)`. The
  record and the bytes stay in place while the interpreter lives.
- A color is an integer `0xRRGGBB`, which `dgx_screen_rgb()` turns into a
  color of the screen drawn on: RGB565 on a 16-bit display, a brightness
  on a screen of 1, 4 or 8 bits.

Each command calls one function of DGX, and the firmware keeps only the
commands its scripts call, so it holds only the functions of DGX those
call: a script that draws lines brings in no font, no JPEG decoder and
no curves. The options of a command are read when it runs, so the
firmware keeps every function of DGX a command it calls may take:
`dgx line` keeps those of `-width` and of paint too.

| Command | Function of DGX |
| --- | --- |
| `dgx fill` | `dgx_fill_rectangle()` |
| `dgx pixel set` | `dgx_set_pixel()` |
| `dgx pixel get` | `dgx_vscreen_to_argb8888()` |
| `dgx line` | `dgx_draw_line()`; with `-width` or `-round`, `dgx_draw_thick_segment()`; with paint, `dgx_draw_polyline_with()`; with `-dash`, `dgx_draw_line_mask()` |
| `dgx rect` | `dgx_draw_rectangle()`, `dgx_fill_rectangle()`, `dgx_draw_round_rectangle()`, `dgx_fill_round_rectangle()`; with paint or a fraction, `dgx_fill_round_rectangle_with()` |
| `dgx circle` | `dgx_draw_circle()`, `dgx_fill_circle()`; with paint, `dgx_fill_ring_with()`, `dgx_fill_ellipse_with()` |
| `dgx ellipse` | `dgx_draw_ellipse()`, `dgx_fill_ellipse()`; with paint or a fraction, `dgx_fill_ellipse_with()` |
| `dgx arc` | `dgx_draw_arc()` |
| `dgx sector` | `dgx_fill_sector()` |
| `dgx ring` | `dgx_fill_ring_with()` |
| `dgx wedge` | `dgx_draw_wedge_with()` |
| `dgx triangle` | `dgx_draw_triangle()`, `dgx_fill_triangle()` |
| `dgx polygon` | `dgx_draw_polyline()`, `dgx_fill_polygon_with()`, `dgx_draw_polyline_with()` |
| `dgx polyline` | `dgx_draw_polyline()`; with a fraction, `-smooth`, `-monotone` or paint, `dgx_draw_polyline_with()` |
| `dgx bezier` | `dgx_draw_bezier3()`, `dgx_draw_bezier4()` |
| `dgx text draw` | `dgx_font_draw()` |
| `dgx text size` | `dgx_font_bounds()` |
| `dgx size` | none |
| `dgx scroll` | `dgx_scroll()`, `dgx_scroll_no_fill()` |
| `dgx texture` | `dgx_draw_texture_rect()` |
| `dgx quad` | `dgx_draw_texture_quad()`; with an option, `dgx_draw_texture_quad_with()` |
| `dgx image draw` | `dgx_image_file_image()`, `dgx_image_file_colors()`, `dgx_image_blit()` |
| `dgx image size` | `dgx_image_file_picture()` |
| `dgx image lut`, `dgx image count` | none |
| `dgx image delay` | `dgx_image_file_delay()` |
| `dgx image frame` | `dgx_image_file_frame()` |
| `dgx chart new`, `dgx chart series`, `dgx chart hide`, `dgx chart values` | none: the record of a chart and its arrays |
| `dgx chart draw` | `dgx_chart_draw()` |
| `dgx chart push` | `dgx_chart_push()` |
| `dgx chart redraw` | `dgx_chart_redraw()` |
| `dgx chart axis` | `dgx_chart_axis_draw()` |
| `dgx chart axissize` | `dgx_chart_axis_size()` |
| `dgx chart scale` | `dgx_chart_scale()` |
| `dgx chart place` | `dgx_chart_place_at()` |
| `dgx chart at` | `dgx_chart_x_of()`, `dgx_chart_y_of()` |
| `dgx chart pie` | `dgx_chart_pie_draw()` |
| `dgx qr draw` | `dgx_qr_draw()`; with a text, `dgx_qr_create()` first |
| `dgx qr new` | `dgx_qr_create()` |
| `dgx qr size`, `dgx qr module` | `dgx_qr_size()`, `dgx_qr_module()` |
| `dgx clip`, `dgx unclip` | `dgx_screen_clip()`, `dgx_screen_clip_get()`, `dgx_screen_unclip()` |
| `dgx batch` | `dgx_screen_batch_begin()`, `dgx_screen_batch_end()` |
| `dgx flush` | `dgx_screen_flush()` |
| `dgx snapshot` | `dgx_screen_snapshot_print()` |
| `dgx display backlight`, `dgx display brightness`, `dgx display contrast` | `dgx_screen_backlight()`, `dgx_screen_brightness()`, `dgx_screen_contrast()` |
| `dgx display on`, `dgx display off` | `dgx_screen_display()` |
| `dgx display turn` | `dgx_screen_orientation()` |
| `dgx display refresh`, `dgx display busy` | `dgx_screen_refresh()`, `dgx_screen_busy()` |
| `dgx vscreen new` | `dgx_vscreen_from_array()` |
| `dgx vscreen copy` | `dgx_vscreen_region_to_screen()`; with `-lut` and `-mask`, `dgx_vscreen8_region_to_screen16()`; with a table of `-rgb888`, `dgx_vscreen8_rgb_region_to_screen16()` |
| `dgx vscreen pixels` | the field `v_array` of `dgx_vscreen_t` |
| `dgx vscreen update` | `dgx_screen_touch()` |
| `dgx vscreen destroy` | `dgx_screen_destroy()` |
| `dgx lut new`, `dgx lut fill`, `dgx lut set` | `dgx_lut_gradient()`; for a table of `-rgb888`, `dgx_rgb_gradient()` |
| `dgx lut mix` | `dgx_lut_mix()`, `dgx_lut_mix_color()`; for a table of `-rgb888`, `dgx_rgb_mix()`, `dgx_rgb_mix_color()` |
| `dgx lut get`, `dgx lut destroy` | none |
| `dgx jpeg size` | `dgx_jpeg_size()` |
| `dgx jpeg draw` | `dgx_jpeg_draw()` |
| `dgx overlay new` | `dgx_overlay_set()`, `dgx_overlay_set_alphas()` |
| `dgx overlay move`, `dgx overlay opacity` | `dgx_overlay_set()` |
| `dgx overlay dirty` | `dgx_overlay_take_dirty()` |
| `dgx overlay destroy` | `dgx_overlay_clear()` |
| `dgx writing draw` | `dgx_hw_draw()` |
| `dgx writing size` | `dgx_hw_bounds()` |
| `dgx writing new` | `dgx_hw_pace()`, `dgx_hw_writing_begin_with()`, `dgx_hw_text_effort()` |
| `dgx writing step` | `dgx_hw_writing_draw_to()` |
| `dgx stroke new`, `dgx stroke length` | `dgx_bezier3_begin()`, `dgx_bezier4_begin()`, `dgx_bezier_length()` |
| `dgx stroke step` | `dgx_bezier_draw_to()`; for two points, `dgx_draw_thick_segment_part()` |
| `dgx morph picture` | `dgx_morph_plan()` |
| `dgx morph new` | `dgx_morph_glyph_create()`; with `-by cells`, `dgx_morph_plan()`; of a handwritten font, `dgx_hw_morph_create()` for one character and `dgx_hw_morph_text_create()` for a longer text |
| `dgx morph size` | `dgx_hw_morph_bounds()` for a handwritten font |
| `dgx morph draw` | `dgx_morph_glyph_draw()`, `dgx_morph_draw()` with `dgx_morph_sprite_dot()`, or `dgx_morph_glow_dot()` into a glow; of a handwritten font, `dgx_hw_morph_draw_with()` |
| `dgx glow new` | `dgx_morph_glow_create()`, `dgx_morph_glow_set_lut()`; with `-blur` `dgx_morph_glow_set_filter()` |
| `dgx glow show` | `dgx_morph_glow_present()` |
| `dgx glow clear` | `dgx_morph_glow_reset()` |

The commands `dgx vscreen`, `dgx lut`, `dgx overlay` and `dgx jpeg`, of the
screens in memory, their tables of colors, layers and JPEG pictures, exist only with `DGX_ENABLE_VSCREEN`, and
`dgx morph` and `dgx glow` only with `DGX_ENABLE_MORPH`. Without the
option they are not described, and a script that calls one does not build:
`unknown or ambiguous subcommand "vscreen": must be arc, batch, bezier, chart, circle, clip, display, ellipse, fill, flush, image, line, pixel, polygon, polyline, qr, quad, rect, ring, scroll, sector, size, snapshot, stroke, text, texture, triangle, unclip, wedge, or writing`.

The pixels of the screens the scripts make, their tables of colors, the
records and values of their charts, their QR codes, and the pictures and fonts
they take from [a pack](#the-romfs-set), come from the drawing memory the program gives with
`dgx_tcl_draw_memory()`, not from the memory of the interpreter, so that
a large picture does not take the room of the variables, nor they its.

- It is a `dgx_tcl_memory_t` of its own, the common heap, PSRAM or a
  block, given as the memory of the interpreter is given, see
  [The interpreter](#the-interpreter). Its limit bounds all that comes from
  it together, a series of a chart taking 4 bytes a place and a table of
  colors about 520 bytes, and its counters `used` and `peak` count it.
- A screen past the limit is the error
  `no memory for a screen of 320x240 at 16 bits, 153600 bytes: the drawing memory holds 1568 of the 8192 bytes it may`,
  and so is one the allocator refuses.
- Without the call a script makes no screen:
  `no memory for screens: the program gives it by dgx_tcl_draw_memory()`.
  `dgx_tcl_draw_memory(NULL)` takes the memory away from then on.
- Without the call a script makes no chart either:
  `no memory for charts: the program gives it by dgx_tcl_draw_memory()`,
  and no table of colors:
  `no memory for tables of colors: the program gives it by dgx_tcl_draw_memory()`.
- The record serves every interpreter of the program and must live as
  long as the screens, charts, QR codes, pictures and fonts it gave memory to.
  Interpreters of different tasks may take from it at once, if its
  allocator allows that, as the common heap does.
- The pixels go back when the screen goes: with its last reference, by `dgx
  vscreen destroy`, or when the interpreter ends. What DGX keeps of a screen
  besides its pixels, about 150 bytes, comes from the common heap.
- `dgx_tcl_draw_screen_release()` is the release function of the type of
  the screens, which the program does not call. It destroys a screen of
  `dgx vscreen new` and gives its pixels back. A screen made by DGX without
  `user_data`, by `dgx_vscreen_init()`, that a command of the program
  gave the scripts to hold is destroyed by `dgx_screen_destroy()`. The
  screens the program lends with `dgx_tcl_ref_add()` are never released.

[tcl_draw](../examples/tcl_draw) draws with the set on the CYD.

### The romfs set

The `romfs` set gives scripts the files of [a pack](romfs-en.md): pictures and
fonts for the commands `dgx`, texts and bytes, the names of a directory. In a
build that compiles scripts, `dgx_tcl_init()` adds it when the scripts call one
of its commands, and a firmware whose scripts call none holds nothing of it. A
program without needs adds it itself with `dgx_tcl_add_commands()` of
`dgx_tcl_romfs_commands`, declared in the header the build makes,
`dgx_romfs_tcl.h`.

The program opens the pack and lends it, as it lends a screen. The type of the
reference is in `dgx_tcl_romfs.h`:

```c
#include "dgx_romfs.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_romfs.h"

static dgx_romfs_t      res;
static dgx_tcl_memory_t drawing = DGX_TCL_MEMORY_HEAP(8 * 1024);

if (dgx_romfs_open_partition("res", &res) == ESP_OK)
    dgx_tcl_ref_add(&tcl, "&res", &dgx_tcl_romfs_pack_type, &res);
dgx_tcl_draw_memory(&drawing);
```

- The pack may be opened from any source, a file of an SD card too. Two packs
  are lent under two names.
- The interpreter does not close the pack. It must stay open, and its bytes
  in place, as long as the interpreter lives.
- `romfs picture`, `romfs font` and `romfs jpeg` take their memory from the drawing memory
  given by `dgx_tcl_draw_memory()`, and without it a script takes none of them:
  `no memory for the picture "pictures/sun.dgxi": the program gives it by dgx_tcl_draw_memory()`.
  On the ESP32 a picture takes 68 bytes, a font 72 and a handwritten one 104.
  If the pack is not mapped, a copy of the whole file comes from there too.
- The memory of a picture and of a font is given back when the last value that
  refers to them goes, or when the interpreter ends. A font that a chart draws its axis with stays
  until the chart takes another one or goes itself.
- A command of the program that keeps such a picture or a font after it
  returns takes the word as a value, holds it with `dgx_tcl_value_keep()` and
  reads the object with `dgx_tcl_value_ref()`.
- Texts and bytes of `romfs read` are values of the interpreter and come from
  its memory.

[romfs_demo](../examples/romfs_demo) runs a script from a pack on the CYD, with
its font, icon and text, and [tcl_panel](../examples/tcl_panel) takes such packs
from an SD card.

### The vector set

The `vector` set gives scripts arrays of numbers or colors of one type. In a
build that compiles scripts, `dgx_tcl_init()` adds it when the scripts call one
of its commands, and a firmware whose scripts call none holds nothing of it. A
program without needs adds it itself with `dgx_tcl_add_commands()` of
`dgx_tcl_vector_commands`, declared in the header the build makes,
`dgx_vector_tcl.h`.

A vector in C is a `dgx_tcl_vector_t` of `dgx_tcl_vector.h`: `data`, `count` and
`kind`, the type of the elements. A program lends the scripts an array it has
already:

```c
#include "dgx_tcl_vector.h"

static uint8_t          cells[128 * 64];
static dgx_tcl_vector_t field = DGX_TCL_VECTOR(DGX_TCL_VECTOR_UINT8, cells, 128 * 64);

dgx_tcl_ref_add(&tcl, "&field", &dgx_tcl_vector_vector_type, &field);
```

The array and the `dgx_tcl_vector_t` must stay in place as long as the
interpreter lives. `DGX_TCL_VECTOR_CONST` lends an array of constants, in the
flash too, which the scripts can only read, and `DGX_TCL_VECTOR_ROWS` an array
of rows, `uint8_t cells[64][128]`, by its width and height.

A command in C takes a vector as a word of the kind `value`, here in
`command mic read {samples value}`:

```c
dgx_tcl_status_t tcl_mic_read(dgx_tcl_call_t *call, dgx_tcl_value_t samples)
{
    dgx_tcl_vector_t *v;
    if (!dgx_tcl_vector_of(call, samples, DGX_TCL_VECTOR_INT16, true, &v)) return DGX_TCL_ERROR;
    mic_read(v->data, v->count);
    return DGX_TCL_OK;
}
```

| Call | What it does |
| --- | --- |
| `dgx_tcl_vector_of(call, word, kind, write, &v)` | reads a word as a vector of the type. `false` with the error set for anything else, `expected a vector of int16 but got one of uint8`, with `write` for a constant one, and for a rectangle whose rows do not touch: at `data` lie `count` elements one after another |
| `dgx_tcl_vector_new_in(kind, width, height, caps)` | makes a vector of `height` rows, or of `width` elements when `height` is 0, all zero, in the memory `caps` names, as `heap_caps_malloc()` takes them, 0 for the common heap; `NULL` when there is none. `dgx_tcl_return_ref(call, &dgx_tcl_vector_vector_type, v)` gives it to the script |
| `dgx_tcl_vector_hold(v)`, `dgx_tcl_vector_release(v)` | hold the elements in place past the end of the command and let them go, the second from any task, but not from an interrupt |
| `dgx_tcl_vector_element(kind)` | the bytes of an element, 0 for `uint1` and `uint4`, several of which share a byte |
| `dgx_tcl_vector_bytes(kind, count)` | the bytes of so many elements that begin at a byte |

- A script may destroy a vector at any time. A command that goes on using the
  elements after it returned, for a transfer by DMA for example, holds the
  vector until the transfer ends.
- `width` and `height` are those of a vector of rows and 0 for another one.
  `stride` is the elements from a row to the next one, more than `width` in a
  rectangle cut out of wider rows.
- A vector made by `vector new` or `dgx_tcl_vector_new_in()` begins at an
  address divisible by 16, and its memory goes on to the next such address
  behind the last element, as the vector instructions of the ESP32-S3 and the
  ESP32-P4 want. A part of a vector and an array of the program may begin
  anywhere.
- An element of `DGX_TCL_VECTOR_RGB565` is a `uint16_t` as `dgx_rgb_to_16()`
  makes it, the format of the tables of `dgx_lut.h`; one of
  `DGX_TCL_VECTOR_RGB888` is three bytes: red, green, blue.
- A byte holds eight elements of `DGX_TCL_VECTOR_UINT1` or two of
  `DGX_TCL_VECTOR_UINT4`, the first of them in its high bits, and a row begins
  right behind the last element of the row before, in the same byte too: so lie
  the pixels of a screen of 1 or 4 bits made by `dgx_vscreen_init()`. A part of
  such a vector may begin inside a byte; `dgx_tcl_vector_of()` refuses it,
  `the vector does not begin at a byte`.

### The esp_log set

The `esp_log` set gives scripts the log of ESP-IDF. `dgx_tcl_init()` adds it
when the scripts call one of its commands, and the program does nothing. A
program without needs adds it itself with `dgx_tcl_add_commands()` of
`dgx_tcl_esp_log_commands`, declared in the header the build makes,
`esp_log_tcl.h`.

- A line goes through `esp_log.h`, so what the program does to the log acts on
  it: `esp_log_level_set()`, `esp_log_set_vprintf()` and the options of
  menuconfig. It does not go through the output function of the
  configuration, which `puts` writes to.
- ESP-IDF remembers the level of a tag by the address of its text. The set
  therefore keeps one copy of each tag in the common heap, outside the memory
  of the interpreter, and never frees it.
- On the computer there is no log of ESP-IDF, and the lines go to the output
  function, with the time of `uptime_us`. `host/dgx_host.mk` names the source
  of the set in `DGX_HOST_SRCS_TCL_LOG`; the `Makefile` of
  [tcl_host](../examples/tcl_host) shows how `dgx_tclsh` is built with it.

## An extension

The `adc` commands of [The description file](#the-description-file) as a
component of their own:

```
components/adc_tcl/
    CMakeLists.txt
    adc.tcmd
    adc.c
    include/adc_tcl_init.h
```

`CMakeLists.txt` registers the component and declares its description
file. The program adds the set, as it gives the ADC unit:

```cmake
idf_component_register(SRCS "adc.c" INCLUDE_DIRS "include" REQUIRES dgx esp_adc)
dgx_tcl_commands(adc.tcmd MANUAL)
```

`include/adc_tcl_init.h` is what the program calls:

```c
#pragma once
#include "dgx_tcl.h"
#include "esp_adc/adc_oneshot.h"

/* Adds the commands adc to an interpreter. The program sets up the unit and may read its other channels itself. */
dgx_tcl_status_t adc_tcl_init(dgx_tcl_t *tcl, adc_oneshot_unit_handle_t unit);
```

`adc.c` holds the functions. A channel is set up the first time it is
read, unless `adc atten` has set it up before:

```c
#include "soc/soc_caps.h"
#include "adc_tcl.h" /* made from adc.tcmd */
#include "adc_tcl_init.h"

typedef struct
{
    adc_oneshot_unit_handle_t unit;
    uint32_t                  ready; /* a bit for each channel set up */
} adc_t;

static const adc_atten_t attens[] = {
    [TCL_ADC_ATTEN_DB0]   = ADC_ATTEN_DB_0,
    [TCL_ADC_ATTEN_DB2_5] = ADC_ATTEN_DB_2_5,
    [TCL_ADC_ATTEN_DB6]   = ADC_ATTEN_DB_6,
    [TCL_ADC_ATTEN_DB12]  = ADC_ATTEN_DB_12,
};

static bool set_up(adc_t *adc, int32_t channel, adc_atten_t atten)
{
    const adc_oneshot_chan_cfg_t config = {.atten = atten, .bitwidth = ADC_BITWIDTH_DEFAULT};
    if (channel < 0 || channel >= SOC_ADC_MAX_CHANNEL_NUM) return false;
    if (adc_oneshot_config_channel(adc->unit, channel, &config) != ESP_OK) return false;
    adc->ready |= 1u << channel;
    return true;
}

dgx_tcl_status_t tcl_adc_atten(dgx_tcl_call_t *call, int32_t channel, tcl_adc_atten_t atten)
{
    if (!set_up(call->ctx, channel, attens[atten])) return dgx_tcl_errorf(call, "no such channel %d", (int)channel);
    return DGX_TCL_OK;
}

dgx_tcl_status_t tcl_adc_read(dgx_tcl_call_t *call, int32_t channel, int32_t samples)
{
    adc_t *adc = call->ctx;
    if (samples < 1 || samples > 1024) return dgx_tcl_error(call, DGX_TCL_LIT("samples must be 1 to 1024"));
    if (channel < 0 || channel >= SOC_ADC_MAX_CHANNEL_NUM || (!(adc->ready & 1u << channel) && !set_up(adc, channel, ADC_ATTEN_DB_12)))
        return dgx_tcl_errorf(call, "no such channel %d", (int)channel);
    int32_t sum = 0;
    for (int32_t i = 0; i < samples; i++) {
        int raw;
        if (adc_oneshot_read(adc->unit, channel, &raw) != ESP_OK) return dgx_tcl_error(call, DGX_TCL_LIT("the ADC is busy"));
        sum += raw;
    }
    return dgx_tcl_return_int(call, sum / samples);
}

dgx_tcl_status_t adc_tcl_init(dgx_tcl_t *tcl, adc_oneshot_unit_handle_t unit)
{
    static adc_t adc;
    adc.unit = unit;
    return dgx_tcl_add_commands(tcl, &tcl_adc_commands, &adc);
}
```

That is the whole extension. Every project that has the component in its
build compiles its scripts against `adc.tcmd`, and a program that calls
`adc_tcl_init()` gives them the commands. An extension whose set needs
nothing from the program, or sets itself up, declares the set without
`MANUAL`, and `dgx_tcl_init()` adds it, see [Adding a set](#adding-a-set).

## A whole example

A lamp on pin 2, switched by a button on pin 0, and the brightness of the
display set by a knob on channel 6 of the ADC. The program has the
extension `adc_tcl` in its `components/`, and in `main/`:

| File | What it holds |
| --- | --- |
| `CMakeLists.txt` | the component and its needs |
| `app.h` | the structure of the settings |
| `settings.tcmd` | its description, shown in [Structures in C](#structures-in-c) |
| `main.c` | the task of the scripts |
| `lamp.tcl` | the script |

`CMakeLists.txt`:

```cmake
idf_component_register(SRCS "main.c" INCLUDE_DIRS ".")
dgx_tcl_commands(settings.tcmd)
dgx_tcl_need(lamp.tcl)
```

`app.h`:

```c
#pragma once
#include <stdint.h>

typedef struct
{
    int8_t  volume;
    uint8_t brightness;
    char    name[16];
} settings_t;

extern settings_t settings;
```

`main.c` is the task of the scripts. It sets up the interpreter, adds the
`adc` set, links the settings, and then only runs the scripts.
`dgx_tcl_init()` adds the `gpio` set, which the script calls; the pin
events come through the queue of the configuration, and the loop does
not know of them.

```c
#include <stdio.h>
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#include "adc_tcl_init.h"
#include "app.h"
#include "settings_tcl.h" /* made from settings.tcmd */

settings_t settings = {.volume = 5, .brightness = 128, .name = "lamp"};

static void tcl_output(void *arg, const char *text, size_t len)
{
    fwrite(text, 1, len, stdout);
}

/* an error no script caught: info is the message and the chain of calls */
static void tcl_failed(void *arg, const char *message, const char *file, int line, const char *info)
{
    ESP_LOGE("tcl", "%s:%d: %s", file, line, info);
}

static void settings_changed(void *ctx, int field)
{
    if (field == SETTINGS_FIELD_BRIGHTNESS) backlight_set(settings.brightness); /* the program's own */
}

static void scripts(void *arg)
{
    static dgx_tcl_t        tcl;
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(48 * 1024);
    static dgx_tcl_queue_t  events;
    static dgx_tcl_unit_t   lamp;

    gpio_install_isr_service(0);
    adc_oneshot_unit_handle_t         adc;
    const adc_oneshot_unit_init_cfg_t unit = {.unit_id = ADC_UNIT_1};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit, &adc));

    dgx_tcl_queue_init(&events, 32);
    const dgx_tcl_config_t config = {
        .memory      = &memory,
        .queue       = &events,
        .stack_cells = 128,
        .uptime_us   = esp_timer_get_time,
        .output      = tcl_output,
        .error       = tcl_failed,
    };
    dgx_tcl_init(&tcl, &config);
    adc_tcl_init(&tcl, adc);
    dgx_tcl_link_struct(&tcl, "settings", &settings, &settings_desc, settings_changed, NULL);
    if (dgx_tcl_load(&tcl, dgx_asset_lamp, dgx_asset_lamp_size, &lamp) != DGX_TCL_OK) vTaskDelete(NULL);
    dgx_tcl_start(&tcl, &lamp, 256);

    for (;;) dgx_tcl_step_wait(&tcl, 1000, -1);
}

void app_main(void)
{
    xTaskCreate(scripts, "scripts", 8192, NULL, 5, NULL);
}
```

`.stack_cells = 128` is the stack of the handler of the button; the main
script gets 256 cells from `dgx_tcl_start()`.

`lamp.tcl`:

```tcl
gpio mode 2 output
gpio mode 0 pullup
puts "$settings(name) is on"

# the first press of the button within 5 seconds switches the lamp on
if {[gpio wait 0 falling -timeout 5000] ne ""} {
    gpio set 2 1
}

# then each press switches it over; the contacts bounce, so edges
# closer than 50 ms are one press
set last [uptime]
proc pressed {level} {
    global last
    if {[uptime since $last] > 50} {
        gpio set 2 [expr {![gpio get 2]}]
    }
    set last [uptime]
}
gpio on 0 falling pressed

# the knob sets the brightness of the display ten times a second
while {1} {
    set settings(brightness) [expr {[adc read 6 -samples 4] * 255 / 4095}]
    after 100
}
```

The handler of the button runs at the global level, so `last` in it is
the global variable. While the loop at the end pauses in `after 100`, no
script waits for the button, and each press starts the handler. Each
write that changes `settings(brightness)` calls `settings_changed()` in
the program.

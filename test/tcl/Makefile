# Host tests of the Tcl interpreter of DGX, src/tcl.
# Run all:  make -C test/tcl -j
# Run one:  make -C test/tcl run-test_tcl_num
#
# A test is test_tcl_<name>.c here, built with the sources of src/tcl it names:
#
#   TESTS += test_tcl_num
#   SRCS_test_tcl_num := num.c
#
# so a test is built only from the parts it checks.

ROOT := ../..
TCL  := $(ROOT)/src/tcl
# make has a CC of its own, cc, which ?= would leave: gcc, unless the environment or the command line gives another
ifeq ($(origin CC),default)
CC := gcc
endif
CFLAGS   ?= -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
CFLAGS   += -std=gnu11 -Wall -Wextra -Wno-unused-parameter
CPPFLAGS += -I$(ROOT)/include -I$(TCL) -I$(ROOT)/test/host -I$(BUILD)
LDLIBS   += -lm

BUILD := build

# make with no target runs all, though rules of generated files come before it
.DEFAULT_GOAL := all

# a test that runs away with memory is stopped by ASan at 2 GB, before it can starve the machine
export ASAN_OPTIONS ?= hard_rss_limit_mb=2048:malloc_fill_byte=1:max_malloc_fill_size=65536
# New memory is filled with bytes of 1, in ASAN_OPTIONS and by the C library in a build without ASan, which fills with
# the complement of the number: a cell of the stack that holds them is a link to nowhere, and reading one that no
# script has written stops the test.
export MALLOC_PERTURB_ ?= 254

# Small pieces cut from pages, src/tcl/mem.c, a choice of the build that is on by default; here the tests are built
# without them, each piece its own allocation that the sanitizer watches. PAGES=1 builds with them; all runs the tests
# that way too, in $(BUILD)/pages, with the free bytes of the pages poisoned for the sanitizer.
PAGES ?= 0
CPPFLAGS += -DDGXT_PAGES=$(PAGES)

# the times a module is compiled, counted for the tests that check it (dgxt_compiles)
CPPFLAGS += -DDGXT_COUNT_COMPILES=1

TESTS += test_tcl_num
SRCS_test_tcl_num := num.c text.c

TESTS += test_tcl_mem
SRCS_test_tcl_mem := mem.c

TESTS += test_tcl_value
SRCS_test_tcl_value := mem.c num.c text.c value.c list.c dict.c struct.c

TESTS += test_tcl_list
SRCS_test_tcl_list := mem.c num.c text.c value.c list.c dict.c struct.c

TESTS += test_tcl_dict
SRCS_test_tcl_dict := mem.c num.c text.c value.c list.c dict.c struct.c

TESTS += test_tcl_parse
SRCS_test_tcl_parse := parse.c expr.c num.c text.c

TESTS += test_tcl_expr
SRCS_test_tcl_expr := parse.c expr.c num.c text.c

TESTS += test_tcl_compile
# the commands the compiler builds inline, a file for each group; a group adds its file with its own line
COMPILE_SRCS := compile_var.c compile_flow.c compile_list.c
# lists: lmap
COMPILE_SRCS += compile_lists.c
SRCS_test_tcl_compile = compile.c $(COMPILE_SRCS) unit.c unit_listing.c parse.c expr.c mem.c num.c text.c value.c list.c dict.c struct.c

# dictionaries: dict for
COMPILE_SRCS += compile_dict.c

# structures: struct
COMPILE_SRCS += compile_struct.c

# errors: try
COMPILE_SRCS += compile_errors.c

# procedures and names: switch
COMPILE_SRCS += compile_switch.c

# time: after with a script compiled with the module
COMPILE_SRCS += compile_after.c

# commands in C: their files of descriptions, and their calls laid out by them
COMPILE_SRCS += compile_c.c tcmd.c cdesc.c

# constants: their values of [expr {...}] folded, in scripts and in descriptions
COMPILE_SRCS += fold.c

# the tables of lines a module without them leaves beside it, and the places of its errors turned back into lines
COMPILE_SRCS += unit_lines.c

# the compiler on a computer, built from the sources of its test
TOOLS += dgx_tclc
SRCS_dgx_tclc = $(SRCS_test_tcl_vm)

# the commands of the core, a file for each group; a group adds its file with its own line
CMD_SRCS := cmd_core.c

# what a build keeps of them: every one, and no set of commands in C added by dgx_tcl_init()
CMD_SRCS += build_all.c

# lists: lrange, lset, lsearch, lsort and the others
CMD_SRCS += cmd_lists.c

# strings: string, format, scan
CMD_SRCS += cmd_strings.c cmd_format.c unicode.c

# bytes: binary
CMD_SRCS += cmd_binary.c

# dictionaries: dict
CMD_SRCS += cmd_dict.c

# structures: the commands struct defines
CMD_SRCS += cmd_struct.c

# procedures and names: upvar, info
CMD_SRCS += cmd_info.c

# contexts, pauses, time, events: after, uptime, dgx_tcl_step, dgx_tcl_post
CMD_SRCS += context.c

# light contexts: records in the memory of the program, run until a command pauses them
CMD_SRCS += light.c

# commands in C: what their functions call
CMD_SRCS += api.c

# variables in the memory of the program, and variables a program holds and watches
CMD_SRCS += link.c

# integers of 64 bits
CMD_SRCS += wide.c

# references to objects of libraries and of the program
CMD_SRCS += ref.c

# the compiler on the chip: eval, commands that take scripts named when they run, dgx_tcl_compile(), the console
CMD_SRCS += eval.c console.c

TESTS += test_tcl_vm
SRCS_test_tcl_vm = vm.c $(CMD_SRCS) $(SRCS_test_tcl_compile)

# structures: memory, copies before a change, memory that fails
TESTS += test_tcl_struct
SRCS_test_tcl_struct = $(SRCS_test_tcl_vm)

# contexts with made-up time: pauses, after, events, handlers, commands in C called again
TESTS += test_tcl_ctx
SRCS_test_tcl_ctx = $(SRCS_test_tcl_vm)
GEN_test_tcl_ctx = $(BUILD)/ctx_tcl.c

# light contexts: actors of a made-up game in the memory of the test, run by the commands of light.tcmd
TESTS += test_tcl_light
SRCS_test_tcl_light = $(SRCS_test_tcl_vm)
GEN_test_tcl_light = $(BUILD)/light_tcl.c

# procedures called from C to their ends: the things of a made-up game, with the commands of pcall.tcmd
TESTS += test_tcl_pcall
SRCS_test_tcl_pcall = $(SRCS_test_tcl_vm)
GEN_test_tcl_pcall = $(BUILD)/pcall_tcl.c

# the classes of a module and the owner of the light contexts and the calls from C: actors of a made-up game, objects of classes
TESTS += test_tcl_owner
SRCS_test_tcl_owner = $(SRCS_test_tcl_vm)
GEN_test_tcl_owner = $(BUILD)/owner_tcl.c

# the C file of a set includes the headers its description names, which lie here
CPPFLAGS += -I.

# commands in C by their descriptions: the set of cmds.tcmd, made by dgx_tclc -H as a program makes its own
TESTS += test_tcl_cmds
SRCS_test_tcl_cmds = $(SRCS_test_tcl_vm)
GEN_test_tcl_cmds = $(BUILD)/cmds_tcl.c cmds_set.c

# references to objects, and commands bound to the functions of a library: the set of sensor.tcmd, bound to the made-up
# library of sensors of sensor_lib.c, whose codes of failure come from esp_err.h, which stubs/ has on a computer
CPPFLAGS += -Istubs
TESTS += test_tcl_refs
SRCS_test_tcl_refs = $(SRCS_test_tcl_vm)
GEN_test_tcl_refs = $(BUILD)/cmds_tcl.c cmds_set.c $(BUILD)/sensor_tcl.c sensor_lib.c

# variables in the memory of the program and their watches: the structure of link.tcmd, made by dgx_tclc -H as a program makes its own
TESTS += test_tcl_link
SRCS_test_tcl_link = $(SRCS_test_tcl_vm)
GEN_test_tcl_link = $(BUILD)/link_tcl.c

# modules compiled with the descriptions the commands had before, run with the commands as they are now: dgx_tclc -H with -O
TESTS += test_tcl_old
SRCS_test_tcl_old = $(SRCS_test_tcl_vm)
GEN_test_tcl_old = $(BUILD)/old_tcl.c
$(BUILD)/test_tcl_old: CPPFLAGS += -Iold

$(BUILD)/old_tcl.c $(BUILD)/old_tcl.h: old/old.tcmd old/1/old.tcmd old/2/old.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -O old/1/old.tcmd -O old/2/old.tcmd -o $(BUILD)/old_tcl

# instances of classes at paths, as the widgets of Tk: the set of inst.tcmd, made by dgx_tclc -H as a program makes its own
TESTS += test_tcl_inst
SRCS_test_tcl_inst = $(SRCS_test_tcl_vm)
GEN_test_tcl_inst = $(BUILD)/inst_tcl.c inst_set.c

# the objects the scripts make, as TclOO makes them: of the class in C of obj.tcmd, made by dgx_tclc -H as a program makes its own,
# and of the classes of modules
TESTS += test_tcl_objects
SRCS_test_tcl_objects = $(SRCS_test_tcl_vm)
GEN_test_tcl_objects = $(BUILD)/obj_tcl.c obj_set.c

# the methods C calls on the objects of classes of modules below the class in C of obj.tcmd: dgx_tcl_method_start(), and
# dgx_tcl_method_post() from threads through the ring of host/tcl, built on the computer with pthreads
TESTS += test_tcl_calls
SRCS_test_tcl_calls = $(SRCS_test_tcl_vm)
GEN_test_tcl_calls = $(BUILD)/obj_tcl.c obj_set.c $(DGX_HOST_SRCS_TCL_RING)
$(BUILD)/test_tcl_calls: CPPFLAGS += $(DGX_HOST_CPPFLAGS_TCL_RING)
$(BUILD)/test_tcl_calls: LDLIBS += $(DGX_HOST_LDLIBS_TCL_RING)

# modules spoiled byte by byte, with both sets of commands in C above and that of objects, and one with the instances apart: each is
# refused, or runs without harm
TESTS += test_tcl_spoil
SRCS_test_tcl_spoil = $(SRCS_test_tcl_vm)
GEN_test_tcl_spoil = $(BUILD)/cmds_tcl.c cmds_set.c $(BUILD)/sensor_tcl.c sensor_lib.c $(BUILD)/inst_tcl.c inst_set.c $(BUILD)/obj_tcl.c obj_set.c

# the compiler on the chip: dgx_tcl_compile(), the console, texts compiled while the scripts run, spoiled texts
TESTS += test_tcl_eval
SRCS_test_tcl_eval = $(SRCS_test_tcl_vm)

# modules without their tables of lines: errors that give places in the module, turned back into lines by the tables
TESTS += test_tcl_lines
SRCS_test_tcl_lines = $(SRCS_test_tcl_vm)

# the console on the standard input as ESP-IDF builds it, its file included by the test, on a pipe; the instances typed there
TESTS += test_tcl_console
SRCS_test_tcl_console = $(filter-out console.c, $(SRCS_test_tcl_vm))
GEN_test_tcl_console = $(BUILD)/inst_tcl.c inst_set.c

# a build that keeps only the commands its scripts call, as a firmware with dgx_tcl_need(): the table dgx_tclc -T makes
# of what build.tcl and build_objects.tcl call, in place of build_all.c, and the set of build.tcmd with only the
# commands they call
TESTS += test_tcl_build
SRCS_test_tcl_build = $(filter-out build_all.c, $(SRCS_test_tcl_vm))
GEN_test_tcl_build = $(BUILD)/build_table.c $(BUILD)/build_tcl.c

$(BUILD)/build.used: build.tcl build_objects.tcl build.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -c build.tcmd -u $@ build.tcl build_objects.tcl

$(BUILD)/build_tcl.c $(BUILD)/build_tcl.h: build.tcmd $(BUILD)/build.used $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H build.tcmd -u $(BUILD)/build.used -o $(BUILD)/build_tcl

$(BUILD)/build_table.c: build.tcmd $(BUILD)/build.used $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -T $@ -c build.tcmd -i light_add -u $(BUILD)/build.used

# the commands gpio of a chip, src/tcl/gpio.c and its description, on pins made up by the test behind the GPIO driver
# of stubs/driver/gpio.h
TESTS += test_tcl_gpio
SRCS_test_tcl_gpio = $(SRCS_test_tcl_vm) gpio.c
GEN_test_tcl_gpio = $(BUILD)/gpio_tcl.c

$(BUILD)/gpio_tcl.c $(BUILD)/gpio_tcl.h: $(TCL)/gpio.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/gpio_tcl

# the commands esp_log of src/tcl/log as a computer has them, and as a chip does, with the log of ESP-IDF made up by
# stubs/log/esp_log.h
TESTS += test_tcl_log
SRCS_test_tcl_log = $(SRCS_test_tcl_vm)
GEN_test_tcl_log = $(BUILD)/esp_log_tcl.c $(TCL)/log/esp_log.c
TESTS += test_tcl_log_chip
SRCS_test_tcl_log_chip = $(SRCS_test_tcl_vm)
GEN_test_tcl_log_chip = $(BUILD)/esp_log_tcl.c
$(BUILD)/test_tcl_log_chip: test_tcl_log.c stubs/log/esp_log.h $(TCL)/log/esp_log.c
$(BUILD)/test_tcl_log_chip: private CPPFLAGS += -Istubs/log

$(BUILD)/esp_log_tcl.c $(BUILD)/esp_log_tcl.h: $(TCL)/log/esp_log.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/esp_log_tcl

# the commands vector of src/tcl/vector, with the heap of the stubs of DGX for the computer: the calls of malloc and
# aligned_alloc go through the test, which counts what is held and refuses some
TESTS += test_tcl_vector
SRCS_test_tcl_vector = $(SRCS_test_tcl_vm)
GEN_test_tcl_vector = $(BUILD)/dgx_vector_tcl.c $(BUILD)/take_tcl.c $(TCL)/vector/vector.c $(TCL)/vector/vector_for.c $(TCL)/vector/vector_kept.c $(ROOT)/src/vscreen/lut.c
$(BUILD)/test_tcl_vector: private CPPFLAGS := -I$(ROOT)/host/stubs $(CPPFLAGS)
$(BUILD)/test_tcl_vector: private LDLIBS += -Wl,--wrap=malloc,--wrap=aligned_alloc,--wrap=realloc,--wrap=dgxt_kept_find

# the same for the vector instructions of the chips that have them, done in C by vector_pie.c: for any number of elements,
# which on a chip have to be enough (DGXT_SIMD_FROM)
TESTS += test_tcl_vector_simd
SRCS_test_tcl_vector_simd = $(SRCS_test_tcl_vm)
GEN_test_tcl_vector_simd = $(GEN_test_tcl_vector) $(TCL)/vector/vector_simd.c vector_pie.c
$(BUILD)/test_tcl_vector_simd: test_tcl_vector.c
$(BUILD)/test_tcl_vector_simd: private CPPFLAGS := -I$(ROOT)/host/stubs $(CPPFLAGS) -DDGXT_SIMD=1 -DDGXT_SIMD_FROM=0
$(BUILD)/test_tcl_vector_simd: private LDLIBS += -Wl,--wrap=malloc,--wrap=aligned_alloc,--wrap=realloc,--wrap=dgxt_kept_find,--wrap=dgxt_simd_plan

$(BUILD)/dgx_vector_tcl.c $(BUILD)/dgx_vector_tcl.h: $(TCL)/vector/dgx_vector.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_vector_tcl

$(BUILD)/take_tcl.c $(BUILD)/take_tcl.h: take.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/take_tcl

# the commands dgx of src/tcl/draw, on screens in memory of DGX built for the computer as host/dgx_host.mk builds them,
# with a font of DGX: both of their sets, made by dgx_tclc -H as a build of ESP-IDF makes them. The stubs of ESP-IDF of
# DGX come before those here, which lack some of its codes of errors.
include $(ROOT)/host/dgx_host.mk
DRAW := $(TCL)/draw
TESTS += test_tcl_draw
SRCS_test_tcl_draw = $(SRCS_test_tcl_vm)
GEN_test_tcl_draw = $(BUILD)/dgx_draw_tcl.c $(BUILD)/dgx_vscreen_tcl.c $(BUILD)/dgx_image_tcl.c $(BUILD)/dgx_chart_tcl.c $(BUILD)/dgx_morph_tcl.c $(BUILD)/dgx_writing_tcl.c $(BUILD)/dgx_stroke_tcl.c $(BUILD)/dgx_qr_tcl.c $(BUILD)/dgx_jpeg_tcl.c $(BUILD)/dgx_vector_tcl.c $(TCL)/vector/vector.c $(TCL)/vector/vector_for.c $(TCL)/vector/vector_kept.c $(DRAW)/dgx_draw.c $(DRAW)/dgx_display.c $(DRAW)/dgx_vscreen.c $(DRAW)/dgx_lut.c $(DRAW)/dgx_image.c $(DRAW)/dgx_chart.c $(DRAW)/dgx_morph.c $(DRAW)/dgx_writing.c $(DRAW)/dgx_stroke.c $(DRAW)/dgx_qr.c $(DRAW)/dgx_jpeg.c $(DGX_HOST_SRCS_JPEG) $(DRAW)/draw_memory.c $(DGX_HOST_SRCS_SCREEN) \
                    $(DGX_HOST_SRCS_DRAW) $(DGX_HOST_SRCS_VSCREEN) $(DGX_HOST_SRCS_TEXT) $(DGX_HOST_SRCS_MORPH) $(DGX_ROOT)/src/fonts/CasusDotView.c $(DGX_ROOT)/src/fonts/font0ss.c $(DGX_ROOT)/src/fonts/GLCD5x7.c
$(BUILD)/test_tcl_draw: CPPFLAGS := $(DGX_HOST_CPPFLAGS) $(CPPFLAGS)
$(BUILD)/test_tcl_draw: CFLAGS += -Wno-sign-compare -Wno-format $(DGX_HOST_CFLAGS_JPEG)

$(BUILD)/dgx_draw_tcl.c $(BUILD)/dgx_draw_tcl.h: $(DRAW)/dgx_draw.tcmd $(DRAW)/dgx_vscreen.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -c $(DRAW)/dgx_vscreen.tcmd -o $(BUILD)/dgx_draw_tcl

$(BUILD)/dgx_vscreen_tcl.c $(BUILD)/dgx_vscreen_tcl.h: $(DRAW)/dgx_vscreen.tcmd $(DRAW)/dgx_draw.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -c $(DRAW)/dgx_draw.tcmd -o $(BUILD)/dgx_vscreen_tcl

$(BUILD)/dgx_image_tcl.c $(BUILD)/dgx_image_tcl.h: $(DRAW)/dgx_image.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_image_tcl

$(BUILD)/dgx_chart_tcl.c $(BUILD)/dgx_chart_tcl.h: $(DRAW)/dgx_chart.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_chart_tcl

$(BUILD)/dgx_morph_tcl.c $(BUILD)/dgx_morph_tcl.h: $(DRAW)/dgx_morph.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_morph_tcl

$(BUILD)/dgx_jpeg_tcl.c $(BUILD)/dgx_jpeg_tcl.h: $(DRAW)/dgx_jpeg.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_jpeg_tcl

$(BUILD)/dgx_writing_tcl.c $(BUILD)/dgx_writing_tcl.h: $(DRAW)/dgx_writing.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_writing_tcl

$(BUILD)/dgx_stroke_tcl.c $(BUILD)/dgx_stroke_tcl.h: $(DRAW)/dgx_stroke.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_stroke_tcl

$(BUILD)/dgx_qr_tcl.c $(BUILD)/dgx_qr_tcl.h: $(DRAW)/dgx_qr.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_qr_tcl

# the commands romfs of src/tcl/draw, which read a pack the program lends: a pack built here of files romfs_files.c writes
# and of a module of dgx_tclc, with the commands dgx that draw what is taken from it. The releases of the pictures and
# the fonts are wrapped, so that the test counts the calls of the interpreter.
ROMFS_TREE := $(BUILD)/romfs_tree
TESTS += test_tcl_romfs
SRCS_test_tcl_romfs = $(SRCS_test_tcl_vm)
GEN_test_tcl_romfs = $(BUILD)/dgx_romfs_tcl.c $(DRAW)/dgx_romfs.c $(filter-out $(BUILD)/build%, $(GEN_test_tcl_draw)) $(DGX_HOST_SRCS_ROMFS) $(DGX_ROOT)/src/fonts/TerminusTTFMedium12.c
$(BUILD)/test_tcl_romfs: private CPPFLAGS := $(DGX_HOST_CPPFLAGS) $(CPPFLAGS) -DROMFS_PACK='"$(BUILD)/test.romfs"'
$(BUILD)/test_tcl_romfs: private CFLAGS += -Wno-sign-compare -Wno-format $(DGX_HOST_CFLAGS_JPEG)
$(BUILD)/test_tcl_romfs: private LDLIBS += -Wl,--wrap=dgx_tcl_image_picture_release,--wrap=dgx_tcl_draw_font_release
run-test_tcl_romfs: $(BUILD)/test.romfs

SRCS_romfs_files :=
GEN_romfs_files = $(DGX_ROOT)/src/fonts/TerminusTTFMedium12.c
$(BUILD)/romfs_files: CPPFLAGS := $(DGX_HOST_CPPFLAGS) -I$(ROOT)/font2c $(CPPFLAGS)
$(BUILD)/romfs_files: $(ROOT)/font2c/dgxf_font.h $(ROOT)/font2c/dgxf_write.h ../images/dgxi_make.h ../host/test_jpeg_files.h

$(BUILD)/dgx_romfs_tcl.c $(BUILD)/dgx_romfs_tcl.h: $(DRAW)/dgx_romfs.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/dgx_romfs_tcl

$(BUILD)/test.romfs: $(BUILD)/romfs_files romfs_mod.tcl $(DRAW)/dgx_romfs.tcmd $(BUILD)/dgx_tclc $(ROOT)/tools/dgx_romfs.py
	rm -rf $(ROMFS_TREE)
	mkdir -p $(ROMFS_TREE)/tcl $(ROMFS_TREE)/void
	./$(BUILD)/romfs_files $(ROMFS_TREE)
	./$(BUILD)/dgx_tclc -c $(DRAW)/dgx_romfs.tcmd -o $(ROMFS_TREE)/tcl/mod.dgxt romfs_mod.tcl
	python3 $(ROOT)/tools/dgx_romfs.py pack $(ROMFS_TREE) $@ --volume test --version 1

# the options of dgx_tclc a build of ESP-IDF gives: what a module calls, the warning of a name made at run time, the
# tables kept, and files written only when they change
run-build: $(BUILD)/dgx_tclc
	./check_build.sh $(BUILD)/dgx_tclc $(BUILD)

# Tcl on a computer: a file, or lines typed
TOOLS += dgx_tclsh
SRCS_dgx_tclsh = $(SRCS_test_tcl_vm)
# with the commands esp_log
GEN_dgx_tclsh = $(BUILD)/esp_log_tcl.c $(TCL)/log/esp_log.c

# the cases, cases/*.cases: run here (run_cases.c), and the same scripts in tclsh 8.6 (oracle.py)
TOOLS += run_cases
SRCS_run_cases = $(SRCS_test_tcl_vm)
GEN_run_cases = $(BUILD)/cmds_tcl.c cmds_set.c $(BUILD)/inst_tcl.c inst_set.c $(BUILD)/obj_tcl.c obj_set.c
CASES := $(sort $(wildcard cases/*.cases))
# the cases of instances, with the set of inst.tcmd in place of that of cmds.tcmd, whose commands label and button it has too
INST_CASES := $(sort $(wildcard cases/inst/*.cases))

all: $(addprefix run-, $(TESTS))
all: $(addprefix $(BUILD)/, $(TOOLS))
all: run-cases run-cases-nolines run-cases-inst run-oracle run-gen run-libs run-build run-example run-lines run-consts run-phrases run-path-ways
all: run-tclc-build
ifeq ($(PAGES),0)
all: run-pages
endif

run-pages:
	$(MAKE) PAGES=1 BUILD=$(BUILD)/pages $(addprefix run-, $(TESTS)) run-cases run-cases-inst

# the methods C calls from threads under ThreadSanitizer, in $(BUILD)/race: a value one thread writes and another reads
# is read and written whole, or the sanitizer tells of the race and the test fails
all: run-race
run-race:
	+$(MAKE) BUILD=$(BUILD)/race CFLAGS="-O1 -g -fsanitize=thread -fno-omit-frame-pointer" TSAN_OPTIONS="halt_on_error=1" run-test_tcl_calls

# The tests and the cases built for 32 bits, as every chip has them, in $(BUILD)/32: a sum of sizes in size_t that
# wraps around there does not on 64 bits. i386 is no ESP32, but int, long and pointers are of 32 bits there too, char
# unsigned, int64_t and double aligned to 8 (-malign-double, which the C library of i386 is not built with: the tests
# hand it no structure with such members), and floats computed in SSE, rounded as a chip rounds them. There is no
# AddressSanitizer for 32 bits; UndefinedBehaviorSanitizer stops the program at a fault by itself, without a library.
# The C library for 32 bits is that of gcc-multilib; with only libc6-dev-i386 and lib32gcc-s1 the programs are
# linked by hand against the shared libgcc, LINK_HEAD and LINK_TAIL. Without either, all goes on without the build and
# says so, and run-32 asked by name fails. A program has 2 GB of memory at most, as ASan gives the others.
LIB32 := /usr/lib/i386-linux-gnu
CFLAGS_32 := -m32 -msse2 -mfpmath=sse -malign-double -funsigned-char -O1 -g -fno-omit-frame-pointer \
             -fsanitize=undefined -fsanitize-trap=undefined
all: run-32
run-32: | $(BUILD)
	@if printf 'int main(void){return 0;}\n' | $(CC) -m32 -x c - -o $(BUILD)/probe32 2>/dev/null; then \
	    head= tail=; \
	elif [ -f $(LIB32)/crt1.o ] && [ -f $(LIB32)/libc.so ] && [ -f /usr/lib32/libgcc_s.so.1 ] && \
	     printf 'int main(void){return 0;}\n' | $(CC) -m32 -nostdlib $(LIB32)/crt1.o $(LIB32)/crti.o -x c - -x none \
	         -lc /usr/lib32/libgcc_s.so.1 $(LIB32)/crtn.o -o $(BUILD)/probe32 2>/dev/null; then \
	    head="-nostdlib $(LIB32)/crt1.o $(LIB32)/crti.o" tail="-lc /usr/lib32/libgcc_s.so.1 $(LIB32)/crtn.o"; \
	else \
	    echo "run-32: no 32-bit C library for $(CC) -m32 here (gcc-multilib, or libc6-dev-i386 and lib32gcc-s1): the 32-bit build is not run" >&2; \
	    exit $(if $(filter run-32,$(MAKECMDGOALS)),1,0); \
	fi; \
	ulimit -v 2097152; \
	CFLAGS="$(CFLAGS_32)" $(MAKE) BUILD=$(BUILD)/32 LINK_HEAD="$$head" LINK_TAIL="$$tail" \
	    $(addprefix run-, $(TESTS)) run-cases run-cases-nolines run-cases-inst

# constants and enums across the files of a module, and dgx_tclc -p of them
run-consts: $(BUILD)/dgx_tclc
	./check_consts.sh $(BUILD)/dgx_tclc $(BUILD)

# the phrases of a module and their list, dgx_tclc -P, and modules run on the computer, dgx_tclc -r
run-phrases: $(BUILD)/dgx_tclc
	./check_phrases.sh $(BUILD)/dgx_tclc $(BUILD)

# the C files dgx_tclc -H makes, built as C and C++, and names it would make twice
run-gen: $(BUILD)/dgx_tclc
	./check_gen.sh $(BUILD)/dgx_tclc $(BUILD)

# modules that call the procedures of other modules, through dgx_tclc -m and the lines of dgx_tclsh
run-libs: $(BUILD)/dgx_tclc $(BUILD)/dgx_tclsh
	./check_libs.sh $(BUILD)/dgx_tclc $(BUILD)/dgx_tclsh $(BUILD)

# examples/tcl_host, a program in C that runs a script, built by its own Makefile with the flags here, and what it prints
run-example: | $(BUILD)
	+CFLAGS="$(CFLAGS) -Werror" MAKE="$(MAKE)" ./check_example.sh $(BUILD)

# tools/dgx_tclc_build.py and examples/tcl_host when the linker first on PATH builds for another machine, as with
# ESP-IDF activated: the script leaves its folder out, the Makefile says why it stops
run-tclc-build: | $(BUILD)
	+MAKE="$(MAKE)" ./check_tclc_build.sh $(BUILD)

# memory failing at each allocation runs a case many times over: a file of cases a target, so that make -j runs the
# files side by side
OOM_RUNS := $(CASES:cases/%.cases=run-oom-%)
run-cases: $(OOM_RUNS)
$(OOM_RUNS): run-oom-%: $(BUILD)/run_cases
	./$< -oom -c cmds.tcmd -c consts.tcmd -c obj.tcmd cases/$*.cases

# the same cases with modules without their tables of lines, the places of their errors turned back into lines
run-cases-nolines: $(BUILD)/run_cases
	./$< -nolines -c cmds.tcmd -c consts.tcmd -c obj.tcmd $(CASES)

run-cases-inst: $(BUILD)/run_cases
	./$< -oom -c inst.tcmd $(INST_CASES)
	./$< -nolines -c inst.tcmd $(INST_CASES)

# dgx_tclc -l and -w: a module without lines and its table, and the error of test_tcl_lines turned back into lines
run-lines: $(BUILD)/dgx_tclc $(BUILD)/test_tcl_lines
	./check_lines.sh $(BUILD)/dgx_tclc $(BUILD)/test_tcl_lines $(BUILD)

run-oracle:
	python3 oracle.py $(CASES)

# a path as an instruction beside the same path as a text
run-path-ways: $(BUILD)/dgx_tclsh
	python3 path_ways.py $< 1 40

run-%: $(BUILD)/%
	./$<

# what a link puts before the files and after the libraries: nothing but in a build for 32 bits linked by hand (run-32)
LINK_HEAD ?=
LINK_TAIL ?=

# a change of any header of the interpreter builds the tests again
DEPS := $(wildcard $(ROOT)/include/dgx_tcl*.h $(TCL)/*.h $(ROOT)/host/tcl/*.h) $(ROOT)/test/host/check.h cmds_set.h inst_set.h obj_set.h

$(BUILD)/dgx_tclc: $(ROOT)/tools/dgx_tclc.c $(addprefix $(TCL)/, $(SRCS_dgx_tclc)) $(DEPS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LINK_HEAD) $< $(addprefix $(TCL)/, $(SRCS_dgx_tclc)) $(LDLIBS) $(LINK_TAIL) -o $@

$(BUILD)/dgx_tclsh: $(ROOT)/tools/dgx_tclsh.c $(addprefix $(TCL)/, $(SRCS_dgx_tclsh)) $(GEN_dgx_tclsh) $(DEPS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LINK_HEAD) $< $(addprefix $(TCL)/, $(SRCS_dgx_tclsh)) $(GEN_dgx_tclsh) $(LDLIBS) $(LINK_TAIL) -o $@

# the C files of a set of commands in C, from its file of descriptions
$(BUILD)/%_tcl.c $(BUILD)/%_tcl.h: %.tcmd $(BUILD)/dgx_tclc
	./$(BUILD)/dgx_tclc -H $< -o $(BUILD)/$*_tcl

.SECONDEXPANSION:
$(BUILD)/%: %.c $$(addprefix $(TCL)/, $$(SRCS_$$*)) $$(GEN_$$*) $(DEPS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LINK_HEAD) $< $(addprefix $(TCL)/, $(SRCS_$*)) $(GEN_$*) $(LDLIBS) $(LINK_TAIL) -o $@

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean run-path-ways run-cases run-cases-nolines run-cases-inst run-oracle run-gen run-libs run-build run-pages run-race run-example run-lines run-consts run-phrases
.PHONY: run-tclc-build
.PHONY: run-32
.PHONY: $(OOM_RUNS)

.SECONDARY:

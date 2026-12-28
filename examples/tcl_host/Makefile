# tcl_host on the computer: a program in C, thermostat.c, that runs the Tcl script thermostat.tcl with commands, a
# structure, a reference and events of its own; and the tools of Tcl on the computer, the compiler dgx_tclc and the
# shell dgx_tclsh. make, then make run; make clean. Needs a shell without ESP-IDF activated: its linker does not link
# programs for the computer. DGX=<dgx> takes another checkout of DGX.
DGX   ?= ../..
BUILD := build-host

include $(DGX)/host/dgx_host.mk

# the compiler must build programs that run on the computer: in a shell with ESP-IDF activated the unprefixed linker
# and assembler of a chip come first on PATH, wherever ESP-IDF is installed, and it builds none
ifeq ($(filter clean,$(MAKECMDGOALS)),)
HOST_PROBE := $(shell mkdir -p $(BUILD) && printf 'int main(void) { return 0; }\n' >$(BUILD)/probe.c && \
                $(CC) $(BUILD)/probe.c -o $(BUILD)/probe >$(BUILD)/probe.txt 2>&1 && $(BUILD)/probe && echo ok)
ifneq ($(HOST_PROBE),ok)
$(error $(CC) builds no program that runs on this computer: $(shell head -n 1 $(BUILD)/probe.txt) (ld: $(shell command -v ld)). Build in a shell without ESP-IDF activated, whose linker is that of the computer)
endif
endif

# everything made lies under build-host/, an object where its source lies
OUT        := $(abspath $(BUILD))
obj         = $(patsubst /%.c,$(OUT)/obj/%.o,$(abspath $(1)))
PROG       := $(OUT)/thermostat
PROG_OBJS  := $(call obj,thermostat.c $(OUT)/thermostat_tcl.c $(DGX_HOST_SRCS_TCL))
TCLC       := $(OUT)/dgx_tclc
TCLC_OBJS  := $(call obj,$(DGX_ROOT)/tools/dgx_tclc.c $(DGX_HOST_SRCS_TCL))
TCLSH      := $(OUT)/dgx_tclsh
TCLSH_OBJS := $(call obj,$(DGX_ROOT)/tools/dgx_tclsh.c $(OUT)/esp_log_tcl.c $(DGX_HOST_SRCS_TCL_LOG) $(DGX_HOST_SRCS_TCL))

CFLAGS   ?= -O2 -g
CFLAGS   += $(DGX_HOST_CFLAGS) -MMD -MP
CPPFLAGS += $(DGX_HOST_CPPFLAGS) $(DGX_HOST_CPPFLAGS_TCL) -I. -I$(OUT)
LDLIBS   += $(DGX_HOST_LDLIBS)

all: $(PROG) $(TCLSH)

$(PROG): $(PROG_OBJS) $(OUT)/thermostat.dgxt
	$(CC) $(CFLAGS) $(PROG_OBJS) -o $@ $(LDLIBS)

# the compiler of scripts and the shell, made of the same sources as the interpreter
$(TCLC): $(TCLC_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

$(TCLSH): $(TCLSH_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

# of the descriptions: the table of the commands, the adapters that call the functions of thermostat.c, the
# description of the structure settings and the type of the references to rooms
$(OUT)/%_tcl.c $(OUT)/%_tcl.h: %.tcmd $(TCLC)
	$(TCLC) -H $< -o $(OUT)/$*_tcl

# the same for the commands esp_log of DGX, which the shell has
$(OUT)/%_tcl.c $(OUT)/%_tcl.h: $(DGX_ROOT)/src/tcl/log/%.tcmd $(TCLC)
	$(TCLC) -H $< -o $(OUT)/$*_tcl

# the module of the script, compiled against the same descriptions; -g keeps its text, which messages of errors quote
$(OUT)/thermostat.dgxt: thermostat.tcl thermostat.tcmd $(TCLC)
	$(TCLC) -c thermostat.tcmd -g -o $@ thermostat.tcl

$(call obj,thermostat.c): $(OUT)/thermostat_tcl.h
$(call obj,$(DGX_ROOT)/tools/dgx_tclsh.c $(DGX_HOST_SRCS_TCL_LOG)): $(OUT)/esp_log_tcl.h

$(OUT)/obj/%.o: /%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

run: all
	$(PROG) $(OUT)/thermostat.dgxt

clean:
	rm -rf $(OUT)

.PHONY: all run clean
.SECONDARY:

-include $(PROG_OBJS:.o=.d) $(TCLC_OBJS:.o=.d) $(TCLSH_OBJS:.o=.d)

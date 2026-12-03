# jpeg_demo on the computer: main/main.c as it is, in a window of SDL2 in place of the CYD (host/window of DGX), the two
# pictures embedded as the build for the board embeds them. make, then make run (or ./build-host/jpeg_demo);
# make clean. Needs SDL2 (sdl2-config) and a shell without ESP-IDF activated: its linker does not link programs for the
# computer. DGX=<dgx> takes another checkout of DGX.
DGX   ?= ../..
BUILD := build-host
PROG  := $(BUILD)/jpeg_demo

include $(DGX)/host/dgx_host.mk

ifneq ($(findstring .espressif,$(shell command -v ld)),)
$(error ld is ESP-IDF's ($(shell command -v ld)): build for the computer in a shell without ESP-IDF activated)
endif

CFLAGS   ?= -O2 -g
CFLAGS   += $(DGX_HOST_CFLAGS) $(DGX_HOST_CFLAGS_JPEG) -MMD -MP
CPPFLAGS += $(DGX_HOST_CPPFLAGS) $(DGX_HOST_WINDOW_CPPFLAGS)
LDLIBS   += $(DGX_HOST_LDLIBS) $(DGX_HOST_WINDOW_LDLIBS)

# an object of every source under build-host/, where the source lies
SRCS := $(abspath main/main.c) $(DGX_HOST_SRCS) $(DGX_HOST_SRCS_JPEG) $(DGX_HOST_WINDOW_SRCS)
OBJS := $(patsubst /%.c,$(BUILD)/obj/%.o,$(SRCS))

$(PROG): $(OBJS) $(BUILD)/pictures.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

# the pictures under the names the build for the board gives them, _binary_landscape_jpg_start and the like
$(BUILD)/pictures.o: main/landscape.jpg main/large.jpg
	@mkdir -p $(@D)
	printf '%s\n' '.section .rodata' \
	  '.global _binary_landscape_jpg_start, _binary_landscape_jpg_end, _binary_large_jpg_start, _binary_large_jpg_end' \
	  '_binary_landscape_jpg_start: .incbin "$(abspath main/landscape.jpg)"' '_binary_landscape_jpg_end:' \
	  '_binary_large_jpg_start: .incbin "$(abspath main/large.jpg)"' '_binary_large_jpg_end:' \
	  '.section .note.GNU-stack,"",@progbits' > $(BUILD)/pictures.S
	$(CC) -c $(BUILD)/pictures.S -o $@

$(BUILD)/obj/%.o: /%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

run: $(PROG)
	./$(PROG)

clean:
	rm -rf $(BUILD)

.PHONY: run clean

-include $(OBJS:.o=.d)

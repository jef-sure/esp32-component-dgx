# Host tests for the platform-independent parts of DGX.
# Run: make -C test/host

ROOT    := ../..
include $(ROOT)/host/dgx_host.mk
# make has a CC of its own, cc, which ?= would leave: gcc, unless the environment or the command line gives another
ifeq ($(origin CC),default)
CC      := gcc
endif
CFLAGS  ?= -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
# -Wno-format: ESP32 logs print size_t with %u, which is 32-bit only there.
CFLAGS  += $(DGX_HOST_CFLAGS) -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-format
# the tests include private headers of src/ as well
CPPFLAGS += $(DGX_HOST_CPPFLAGS) -I$(ROOT)/src
LDLIBS  += $(DGX_HOST_LDLIBS)

LIB_SRCS := $(DGX_HOST_SRCS)

TESTS := test_fb_area test_fb_tiles test_fb_flip test_pixels test_fill test_circle test_ellipse test_scroll test_panel_scroll test_matrix test_morph test_render test_fonts test_screen test_region test_bw test_texture test_bezier test_segment test_soft_circle test_soft_text test_bar_rows test_curve_rows test_hw_font test_hw_line test_hw_write test_hw_morph test_soft_pen test_gauge test_oriented test_p8 test_p8_lcdcam test_p8_idf6 test_st7920 test_ssd1306 test_ssd1309 test_sh1106 test_st7565r test_ssd1322 test_ssd1680 test_it8951 test_image test_lut test_overlay test_overlay_whole_rows test_alpha test_frame_to_panel test_life_panel test_scale test_transfer test_polygon test_ssd1351 test_bus_owner test_argb test_bus_fill test_spi test_spi_idf54 test_spi_ndebug test_spi_p4 test_sdspi test_st7789 test_st7796s test_st7735 test_co5300 test_nv3007 test_gc9b72 test_gc9107_ili9342 test_axs15231b test_texture_quad test_texture_quad8 test_shape test_vscreen_2h test_line_thick test_panel_streams test_rectangles test_vscreen_area test_vscreen_array test_vscreen_rows test_dsi_scan test_dsi_ppa test_fill_names test_polyline test_chart test_image_screens test_const_picture test_hw_context test_clip test_once test_moved test_rgb_advice test_rgb_panel test_results test_font_file test_image_file test_image_soft test_snapshot test_colors test_bands test_qspi_queue test_qr test_dither
# TJpgDec R0.03 as ChaN published it is in the repository, not in the package
ifneq ($(wildcard tjpgd/tjpgd.c),)
TESTS += test_jpeg
endif
BUILD := build

all: $(addprefix run-, $(TESTS)) run-examples_stack

run-%: $(BUILD)/%
	./$<

# every example gives the task that draws 8 KB of stack
run-examples_stack: examples_stack_check.py
	python3 examples_stack_check.py $(ROOT)/examples

# fonts written as files by font2c/dgxf_font.h, the writer font2c and font2bin share
$(BUILD)/test_qspi_queue: CPPFLAGS += -Itimer_stubs
$(BUILD)/test_font_file: CPPFLAGS += -I$(ROOT)/font2c
$(BUILD)/test_font_file: $(ROOT)/font2c/dgxf_font.h $(ROOT)/font2c/dgxf_write.h

# rows of a picture turned on the panel are made a few columns at a time, rows of a filled rectangle copied from the one above
# from a few pixels on, and a narrow rectangle counted by the rows of its band from a few rows on: so few that the small panels
# of the test cross all three
$(BUILD)/test_fb_area: CFLAGS += -DDGX_FB_AREA_TILE=4u -DDGX_FB_AREA_FILL_COPY=4u -DDGX_FB_AREA_COUNT_ROWS=8u

# the variants of the test of the SPI bus build test_spi.c with other settings
SPI_TESTS := $(addprefix $(BUILD)/, test_spi test_spi_idf54 test_spi_ndebug test_spi_p4)
$(SPI_TESTS): test_spi.c

# TJpgDec R0.03 as ChaN wrote it, the pixels DGX's own copy is held against; the copy is built as on the chip, overflows
# of spoiled data wrapping around
$(BUILD)/test_jpeg: CPPFLAGS += -Itjpgd
$(BUILD)/test_jpeg: CFLAGS += -fwrapv -pthread
$(BUILD)/test_jpeg: LDLIBS += -pthread
$(BUILD)/test_jpeg: $(wildcard tjpgd/*.[ch]) $(wildcard $(ROOT)/src/jpeg/*.[ch]) test_jpeg_files.h

# the rows of the soft bar of a segment against its whole box: segment.c is built into the test itself
$(BUILD)/test_bar_rows: LIB_SRCS := $(filter-out %/segment.c, $(DGX_HOST_SRCS))
# the numbers of the labels of a chart: chart.c is built into the test
$(BUILD)/test_chart: LIB_SRCS := $(filter-out %/chart.c, $(DGX_HOST_SRCS))
# QR codes against the encoder as Project Nayuki published it, version 1.8.0, linked beside DGX's own copy
$(BUILD)/test_qr: LIB_SRCS := $(DGX_HOST_SRCS) qrcodegen/qrcodegen.c
$(BUILD)/test_qr: LDLIBS += -Wl,--wrap=malloc
$(BUILD)/test_qr: $(wildcard qrcodegen/*.[ch])
# the same for the bar of a curve: bezier.c is built into the test
$(BUILD)/test_curve_rows: LIB_SRCS := $(filter-out %/bezier.c, $(DGX_HOST_SRCS))

# what the bench of the RGB bus found, read back: the one file of the bus that does not touch the chip
$(BUILD)/test_rgb_advice: LIB_SRCS := $(DGX_HOST_SRCS) $(ROOT)/src/bus/rgb_advice.c

# the colour drivers, with the levels of their pins and their waits recorded (panel_record.h)
PANEL_DRIVERS := $(addprefix $(ROOT)/src/drivers/, dgx_lcd_init.c panel.c ili9341.c st7789.c st7735.c gc9a01.c ssd1351.c nv3041a.c st77916.c)
$(BUILD)/test_panel_streams: LIB_SRCS := $(DGX_HOST_SRCS) $(PANEL_DRIVERS)
$(BUILD)/test_panel_streams: CFLAGS += -include panel_record.h
$(BUILD)/test_panel_streams: panel_record.h

# the memory for the tables of a dither is refused to it
$(BUILD)/test_dither: LDLIBS += -Wl,--wrap=malloc
# the memory for the pieces of a picture is refused to it
$(BUILD)/test_bands: LDLIBS += -Wl,--wrap=malloc
# the bus of a DSI display with the driver of a panel on it; what they take of ESP-IDF is in dsi_stubs
$(BUILD)/test_dsi_ppa: LIB_SRCS := $(DGX_HOST_SRCS) $(addprefix $(ROOT)/src/drivers/, dgx_lcd_init.c jd9365.c)
$(BUILD)/test_dsi_ppa: CPPFLAGS += -Idsi_stubs -include $(DGX_HOST_DIR)/stubs/driver/gpio.h
$(BUILD)/test_dsi_ppa: $(wildcard dsi_stubs/*.h dsi_stubs/*/*.h)

# the window on the computer, where SDL2 is: host/window/host_screen.c included as it is, the panel's driver beside it
ifneq ($(shell command -v sdl2-config),)
TESTS += test_host_screen
$(BUILD)/test_host_screen: LIB_SRCS := $(DGX_HOST_SRCS) $(filter-out %/host_screen.c, $(DGX_HOST_WINDOW_SRCS))
$(BUILD)/test_host_screen: CPPFLAGS += $(DGX_HOST_WINDOW_CPPFLAGS)
$(BUILD)/test_host_screen: LDLIBS += $(DGX_HOST_WINDOW_LDLIBS)
$(BUILD)/test_host_screen: $(wildcard $(DGX_HOST_DIR)/window/*.[ch] $(DGX_HOST_DIR)/window/stubs/*.h)
endif

# the headers, and the drivers and buses some tests include as they are: a change of any of them builds the tests again
DEPS := $(wildcard $(ROOT)/include/*.h $(ROOT)/include/*/*.h $(ROOT)/src/*/*.h $(ROOT)/src/drivers/*.c $(ROOT)/src/bus/*.c) $(wildcard *.h $(DGX_HOST_DIR)/stubs/*.h $(DGX_HOST_DIR)/stubs/*/*.h) $(DGX_HOST_DIR)/dgx_host.mk

$(BUILD)/%: %.c $(LIB_SRCS) $(DEPS) check.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LIB_SRCS) $(LDLIBS) -o $@

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean run-examples_stack

.SECONDARY:

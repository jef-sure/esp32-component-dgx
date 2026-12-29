# CONFIGURE_DEPENDS: a font added to src/fonts is built without a configure step of its own. ESP-IDF first reads
# this file in script mode to learn the requirements, where the option is an error and the sources are not needed.
if(CMAKE_BUILD_EARLY_EXPANSION)
	set(dgx_font_sources "")
else()
	file(GLOB dgx_font_sources CONFIGURE_DEPENDS
		"${COMPONENT_DIR}/src/fonts/*.c"
	)
endif()

# The sources by topic: what every screen does (screen/), drawing on any screen (draw/), virtual screens and
# what moves pictures between screens (vscreen/), text (text/), morphing (morph/); the buses (bus/), the
# panels (drivers/) and the fonts (fonts/) are enabled one by one below.
#
# hw_font.c, bezier.c and hw_morph.c stand together: a text is written by the first calling the second for
# every stroke, and the linker puts the code of an archive into flash in the order its files are needed. Code
# that lies 16 KB apart shares the lines of the 2-way flash cache of the ESP32; side by side the two do not.
set(srcs
	"src/drivers/dgx_lcd_init.c"
	"src/screen/screen.c" "src/screen/screen_bus.c" "src/screen/pixels.c" "src/screen/bitmap.c" "src/screen/snapshot.c"
	"src/draw/draw.c" "src/draw/lines.c" "src/draw/circles.c" "src/draw/polygons.c"
	"src/text/font.c" "src/text/hw_font.c" "src/draw/bezier.c" "src/text/hw_morph.c" "src/text/font_morph.c" "src/text/font_file.c"
	"src/draw/gauge.c" "src/draw/texture.c" "src/draw/ellipse.c" "src/draw/scroll.c" "src/draw/rectangles.c" "src/draw/segment.c" "src/draw/shape.c" "src/draw/chart.c" "src/draw/qr.c"
	"src/vscreen/lut.c" "src/vscreen/scale.c" "src/vscreen/overlay.c" "src/vscreen/image.c" "src/vscreen/image_file.c"
	"src/romfs/romfs.c" "src/romfs/romfs_file.c" "src/romfs/romfs_partition.c")

list(APPEND srcs ${dgx_font_sources})

# The linux target of ESP-IDF: the program runs on the computer, and its displays are windows of SDL2
# (host/window). The buses and the panels of a board are not built for it; the panel of a window is, with
# driver/gpio.h, which that target lacks, from host/esp-idf/include.
idf_build_get_property(dgx_target IDF_TARGET)
if(dgx_target STREQUAL "linux")
	set(dgx_linux TRUE)
	list(APPEND srcs "src/drivers/panel.c" "host/window/host_heap.c" "host/window/host_screen.c")
else()
	set(dgx_linux FALSE)
endif()

if(NOT dgx_linux)
# the bus of an SD card after a reset: a card may be on SPI beside a display on any bus
list(APPEND srcs "src/bus/sdspi_esp32.c")

if(CONFIG_DGX_ENABLE_SPI)
	list(APPEND srcs "src/bus/spi_esp32.c" "src/bus/qspi_esp32.c")
endif()

if(CONFIG_DGX_ENABLE_I2C)
	list(APPEND srcs "src/bus/i2c_esp32.c")
endif()

if(CONFIG_DGX_ENABLE_P8)
	list(APPEND srcs "src/bus/p8_esp32.c")
endif()

if(CONFIG_DGX_ENABLE_DSI)
	list(APPEND srcs "src/bus/dsi_esp32.c" "src/bus/fb_area.c" "src/bus/fb_tiles.c" "src/bus/fb_flip.c")
endif()

if(CONFIG_DGX_ENABLE_RGB)
	list(APPEND srcs "src/bus/rgb_esp32.c" "src/bus/rgb_advice.c" "src/drivers/rgb_panel.c")
	if(NOT CONFIG_DGX_ENABLE_DSI)
		list(APPEND srcs "src/bus/fb_area.c" "src/bus/fb_tiles.c" "src/bus/fb_flip.c")
	endif()
endif()

# a panel of the MIPI display command set made from its description: the drivers below are such descriptions, and a
# program may make one of its own, so it comes with the buses of such panels
if(CONFIG_DGX_ENABLE_SPI OR CONFIG_DGX_ENABLE_P8)
	list(APPEND srcs "src/drivers/panel.c")
endif()

if(CONFIG_DGX_ENABLE_SPI_ST7735)
	list(APPEND srcs "src/drivers/st7735.c")
endif()

if(CONFIG_DGX_ENABLE_SPI_ST7789)
	list(APPEND srcs "src/drivers/st7789.c")
endif()

if(CONFIG_DGX_ENABLE_SPI_ST7796S)
	list(APPEND srcs "src/drivers/st7796s.c")
endif()

if(CONFIG_DGX_ENABLE_SPI_GC9A01)
	list(APPEND srcs "src/drivers/gc9a01.c")
endif()

if(CONFIG_DGX_ENABLE_GC9B72)
	list(APPEND srcs "src/drivers/gc9b72.c")
endif()

if(CONFIG_DGX_ENABLE_GC9107)
	list(APPEND srcs "src/drivers/gc9107.c")
endif()

if(CONFIG_DGX_ENABLE_SPI_ILI_9341)
	list(APPEND srcs "src/drivers/ili9341.c")
endif()

if(CONFIG_DGX_ENABLE_ILI9342)
	list(APPEND srcs "src/drivers/ili9342.c")
endif()

if(CONFIG_DGX_ENABLE_NV3041A)
	list(APPEND srcs "src/drivers/nv3041a.c")
endif()

if(CONFIG_DGX_ENABLE_ST77916)
	list(APPEND srcs "src/drivers/st77916.c")
endif()

if(CONFIG_DGX_ENABLE_NV3007)
	list(APPEND srcs "src/drivers/nv3007.c")
endif()

if(CONFIG_DGX_ENABLE_CO5300)
	list(APPEND srcs "src/drivers/co5300.c")
endif()

if(CONFIG_DGX_ENABLE_AXS15231B)
	list(APPEND srcs "src/drivers/axs15231b.c")
endif()

# pictures by bands on QSPI: the TE line of the panel and the queue of the pieces
if(CONFIG_DGX_ENABLE_CO5300 OR CONFIG_DGX_ENABLE_AXS15231B)
	list(APPEND srcs "src/drivers/te.c" "src/bus/qspi_queue_esp32.c")
endif()

if(CONFIG_DGX_ENABLE_JD9165)
	list(APPEND srcs "src/drivers/jd9165.c")
endif()

if(CONFIG_DGX_ENABLE_JD9365)
	list(APPEND srcs "src/drivers/jd9365.c")
endif()

if(CONFIG_DGX_ENABLE_ST7701)
	list(APPEND srcs "src/drivers/st7701.c")
endif()

if(CONFIG_DGX_ENABLE_ST7920)
	list(APPEND srcs "src/drivers/st7920.c")
endif()

if(CONFIG_DGX_ENABLE_SSD1322)
	list(APPEND srcs "src/drivers/ssd1322.c")
endif()

if(CONFIG_DGX_ENABLE_SSD1680)
	list(APPEND srcs "src/drivers/ssd1680.c")
endif()

if(CONFIG_DGX_ENABLE_IT8951)
	list(APPEND srcs "src/drivers/it8951.c")
endif()

if(CONFIG_DGX_ENABLE_ST7565R)
	list(APPEND srcs "src/drivers/st7565r.c")
endif()

if(CONFIG_DGX_ENABLE_SSD1351)
	list(APPEND srcs "src/drivers/ssd1351.c")
endif()

if(CONFIG_DGX_ENABLE_SSD1306)
	list(APPEND srcs "src/drivers/ssd1306.c")
endif()

if(CONFIG_DGX_ENABLE_SSD1309)
	list(APPEND srcs "src/drivers/ssd1309.c")
endif()

if(CONFIG_DGX_ENABLE_SH1106)
	list(APPEND srcs "src/drivers/sh1106.c")
endif()
endif() # NOT dgx_linux

if(CONFIG_DGX_ENABLE_V_BW_SCREEN)
	list(APPEND srcs "src/vscreen/bw_screen.c")
endif()

if(CONFIG_DGX_ENABLE_VSCREEN)
	list(APPEND srcs "src/vscreen/vscreen.c" "src/vscreen/transfer.c" "src/vscreen/alpha.c" "src/screen/bands.c")
endif()

if(CONFIG_DGX_ENABLE_VSCREEN_2H)
	list(APPEND srcs "src/vscreen/vscreen_2h.c")
endif()

if(CONFIG_DGX_ENABLE_MORPH)
	list(APPEND srcs "src/morph/matrix.c" "src/morph/morph.c" "src/morph/morph_sources.c")
	if(CONFIG_DGX_ENABLE_VSCREEN)
		list(APPEND srcs "src/morph/morph_render.c")
	endif()
endif()

# The Tcl interpreter, include/dgx_tcl.h: what runs the modules of scripts, and the queue of events and the ring of
# messages of include/dgx_tcl_freertos.h. The compiler, which makes the modules on the computer, stays out unless
# DGX_TCL_COMPILER brings it to the chip: parse.c, compile*.c, tcmd.c, then eval.c and console.c, what compiles
# text that comes while the scripts run; unit_listing.c, which prints a module, and unit_lines.c, the tables of lines
# a module without them leaves beside it, stay out always. Of expr.c the
# check of a module reads the table of math functions, and the linker keeps only that. The interpreter calls nothing
# else of DGX. The table of the core commands kept, src/tcl/dgx_tcl_build.h, comes at the end of the configure step
# (project_include.cmake): src/tcl/build_all.c, every one, or that of the scripts of dgx_tcl_need(); without that
# step, build_all.c.
if(CONFIG_DGX_ENABLE_TCL)
	list(APPEND srcs
		"src/tcl/mem.c" "src/tcl/num.c" "src/tcl/wide.c" "src/tcl/text.c" "src/tcl/unicode.c" "src/tcl/value.c" "src/tcl/list.c"
		"src/tcl/dict.c" "src/tcl/struct.c" "src/tcl/expr.c" "src/tcl/unit.c" "src/tcl/vm.c" "src/tcl/context.c" "src/tcl/light.c"
		"src/tcl/cmd_core.c" "src/tcl/cmd_lists.c" "src/tcl/cmd_strings.c" "src/tcl/cmd_format.c" "src/tcl/cmd_binary.c"
		"src/tcl/cmd_dict.c" "src/tcl/cmd_struct.c" "src/tcl/cmd_info.c" "src/tcl/cdesc.c" "src/tcl/api.c" "src/tcl/link.c"
		"src/tcl/ref.c" "src/tcl/freertos.c")
	if(CONFIG_DGX_TCL_COMPILER)
		list(APPEND srcs
			"src/tcl/parse.c" "src/tcl/compile.c" "src/tcl/compile_var.c" "src/tcl/compile_flow.c" "src/tcl/compile_list.c"
			"src/tcl/compile_lists.c" "src/tcl/compile_dict.c" "src/tcl/compile_struct.c" "src/tcl/compile_errors.c"
			"src/tcl/compile_switch.c" "src/tcl/compile_after.c" "src/tcl/compile_c.c" "src/tcl/fold.c" "src/tcl/tcmd.c" "src/tcl/eval.c"
			"src/tcl/console.c")
	endif()
	if(DGX_FONTS_TOO_OLD)
		list(APPEND srcs "src/tcl/build_all.c")
	elseif(NOT dgx_linux)
		# the commands gpio, include/dgx_tcl_gpio.h, on a chip: their table is made at the end of the configure
		# step from src/tcl/gpio.tcmd, which dgx_tcl_commands() below declares
		list(APPEND srcs "src/tcl/gpio.c")
	endif()
	# the commands vector, include/dgx_tcl_vector.h: their table is made at the end of the configure step from
	# src/tcl/vector/dgx_vector.tcmd
	if(NOT DGX_FONTS_TOO_OLD)
		list(APPEND srcs "src/tcl/vector/vector.c" "src/tcl/vector/vector_for.c" "src/tcl/vector/vector_kept.c")
		# with the vector instructions of the chip, where it has them; DGXT_SIMD of vector_steps.h asks the same
		if(CONFIG_IDF_TARGET_ESP32S3 OR CONFIG_SOC_CPU_HAS_PIE)
			list(APPEND srcs "src/tcl/vector/vector_simd.c" "src/tcl/vector/vector_pie.S")
		endif()
	endif()
	# the commands esp_log, the log of ESP-IDF: their table is made at the end of the configure step from
	# src/tcl/log/esp_log.tcmd
	if(NOT DGX_FONTS_TOO_OLD)
		list(APPEND srcs "src/tcl/log/esp_log.c")
	endif()
	# the commands dgx, include/dgx_tcl_draw.h: their tables are made at the end of the configure step from
	# src/tcl/draw/dgx_draw.tcmd, dgx_image.tcmd, dgx_chart.tcmd, dgx_writing.tcmd, dgx_stroke.tcmd, dgx_qr.tcmd, dgx_romfs.tcmd, with DGX_ENABLE_VSCREEN
	# dgx_vscreen.tcmd and dgx_jpeg.tcmd, and with DGX_ENABLE_MORPH dgx_morph.tcmd, which dgx_tcl_commands() below declares; dgx_romfs.c
	# holds the commands romfs, of a pack
	if(NOT DGX_FONTS_TOO_OLD)
		list(APPEND srcs "src/tcl/draw/dgx_draw.c" "src/tcl/draw/dgx_display.c" "src/tcl/draw/dgx_image.c" "src/tcl/draw/dgx_chart.c" "src/tcl/draw/dgx_romfs.c"
			"src/tcl/draw/dgx_writing.c" "src/tcl/draw/dgx_stroke.c" "src/tcl/draw/dgx_qr.c" "src/tcl/draw/draw_memory.c")
		if(CONFIG_DGX_ENABLE_VSCREEN)
			list(APPEND srcs "src/tcl/draw/dgx_vscreen.c" "src/tcl/draw/dgx_lut.c" "src/tcl/draw/dgx_jpeg.c")
		endif()
		if(CONFIG_DGX_ENABLE_MORPH)
			list(APPEND srcs "src/tcl/draw/dgx_morph.c")
		endif()
	endif()
	# With -O2 the Tcl sources also get two passes of -O3 that do not grow the code: partial redundancy elimination on
	# the tree and global common subexpression elimination after register allocation. A step of the executor takes up to
	# 4.6% fewer instructions with them, counted on an emulator of the ESP32-S3; timed on the boards, a call of a
	# command in C is 2-4% faster on an ESP32-S3, and on an ESP32-P4 calls are 2-3% faster and arithmetic 7% slower. The
	# code changes by a few hundred bytes either way. With -Os GCC turns out the same code with or without them; -Og is
	# left as the debugger expects it, and clang does not have them.
	#
	# The loop of the executor, src/tcl/vm.c, also gets the simple order of blocks with -O2. GCC then keeps its handlers
	# in the order they are written, the common ones together, and lays the short way of each out straight, as vm.c
	# marks the labels of the general ways unlikely. Without it the Xtensa build keeps the written order but takes jumps
	# on many short ways, and the RISC-V one scatters the handlers anew with every change of the file. Timed on the
	# boards: single operations 7-8% faster on an ESP32-S3 and an ESP32 and a step of an actor 2.5-3% faster on the S3;
	# on an ESP32-P4 operations 2.5% faster and the code 2 KB smaller. With -Os it is left out: there it gains 1%.
	#
	# On the Xtensa chips it goes without global common subexpression elimination too, as the documentation of GCC advises
	# for programs with computed gotos: with it GCC works out the address of the next instruction ahead of each jump to a
	# handler, needed or not, and loads the address of the table of handlers at every step. The code is some 500 bytes
	# smaller without it; the RISC-V code gains nothing and would grow.
	if(CONFIG_COMPILER_OPTIMIZATION_PERF AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
		set(dgx_tcl_srcs ${srcs})
		list(FILTER dgx_tcl_srcs INCLUDE REGEX "^src/tcl/")
		set_property(SOURCE ${dgx_tcl_srcs} APPEND PROPERTY COMPILE_OPTIONS -fgcse-after-reload -ftree-partial-pre)
		set_property(SOURCE "src/tcl/vm.c" APPEND PROPERTY COMPILE_OPTIONS -freorder-blocks -freorder-blocks-algorithm=simple)
		if(CONFIG_IDF_TARGET_ARCH_XTENSA)
			set_property(SOURCE "src/tcl/vm.c" APPEND PROPERTY COMPILE_OPTIONS -fno-gcse)
		endif()
		# The opening and the description of a module, struct, info, upvar of a name the executor does not find by itself,
		# format, scan and binary are built for size: 8 KB of flash less. Read from flash through the instruction cache,
		# the shorter code of format and binary makes up for its 1% more instructions. The files of the instructions most
		# scripts run stay with -O2.
		foreach(file unit cdesc cmd_struct cmd_info cmd_binary cmd_format)
			set_property(SOURCE "src/tcl/${file}.c" APPEND PROPERTY COMPILE_OPTIONS -Os)
		endforeach()
	endif()
endif()

# ESP-IDF builds without tables of jumps, for the sake of code that runs while the flash is off. A step of vector for and
# vector reduce is one of some seventy cases, which without a table are told apart by a chain of comparisons: for one
# element at a time that chain takes longer than the step. This file runs from the flash, where its table lies.
if(NOT DGX_FONTS_TOO_OLD AND NOT dgx_linux AND "src/tcl/vector/vector_for.c" IN_LIST srcs)
	set_property(SOURCE "src/tcl/vector/vector_for.c" APPEND PROPERTY COMPILE_OPTIONS -fjump-tables)
endif()
# GCC 13.2.0, the compiler of ESP-IDF 5.2, stops at -O2 on src/text/hw_morph.c for the Xtensa chips with an internal
# error, "insn does not satisfy its constraints": in dgx_hw_morph_text_create() it loads a float zero into a register
# of floats straight from the table of constants, which the chip cannot do. With -Os it builds the file, so the file
# gets -Os under a GCC older than 14; later compilers build it at -O2.
if(CONFIG_COMPILER_OPTIMIZATION_PERF AND CONFIG_IDF_TARGET_ARCH_XTENSA AND CMAKE_C_COMPILER_ID STREQUAL "GNU"
   AND CMAKE_C_COMPILER_VERSION VERSION_LESS 14)
	set_property(SOURCE "src/text/hw_morph.c" APPEND PROPERTY COMPILE_OPTIONS -Os)
endif()

# A QR code is made once for many drawings, so its encoder goes for size: 9 KB on an ESP32 in place of 12.7.
if(CONFIG_COMPILER_OPTIMIZATION_PERF)
	set_property(SOURCE "src/draw/qr.c" APPEND PROPERTY COMPILE_OPTIONS -Os)
endif()

set(dgx_include_dirs "include")
if(dgx_linux)
	# esp_rom_sys.h and esp_timer.h are there; FreeRTOS, the log and heap_caps every component has
	set(dgx_requires esp_rom esp_timer)
	set(dgx_priv_requires "")
	list(APPEND dgx_include_dirs "host/window" "host/esp-idf/include")
# IDF 5.3 split "driver" into esp_driver_*; since IDF 6 "driver" no longer re-exports them.
elseif(IDF_VERSION_MAJOR GREATER 5 OR (IDF_VERSION_MAJOR EQUAL 5 AND IDF_VERSION_MINOR GREATER_EQUAL 3))
	set(dgx_requires esp_driver_gpio esp_driver_spi esp_driver_i2c)
else()
	set(dgx_requires driver)
endif()
if(NOT dgx_linux)
	# include/bus/dgx_p8_esp32.h includes the headers of esp_lcd, so a component that includes it needs them too
	list(APPEND dgx_requires esp_lcd)

	# the 2D DMA that copies between the frame buffers of a DSI display has its own component since IDF 6
	# esp_partition: a pack of files in a partition of the flash, src/romfs/romfs_partition.c
	set(dgx_priv_requires esp_mm esp_timer esp_partition)
	if(IDF_VERSION_MAJOR GREATER 5)
		list(APPEND dgx_priv_requires esp_driver_dma)
	endif()
	# the accelerator that fills rectangles of a DSI display, a component since IDF 5.3
	if(IDF_VERSION_MAJOR GREATER 5 OR (IDF_VERSION_MAJOR EQUAL 5 AND IDF_VERSION_MINOR GREATER_EQUAL 3))
		list(APPEND dgx_priv_requires esp_driver_ppa)
	endif()
	# the JPEG decoder of the chip, a component since IDF 5.3: dgx_jpeg_draw() is there on every ESP32-P4
	idf_build_get_property(dgx_jpeg_target IDF_TARGET)
	if(dgx_jpeg_target STREQUAL "esp32p4" AND (IDF_VERSION_MAJOR GREATER 5 OR (IDF_VERSION_MAJOR EQUAL 5 AND IDF_VERSION_MINOR GREATER_EQUAL 3)))
		list(APPEND dgx_priv_requires esp_driver_jpeg)
	endif()
endif()
# the ready-made ring of the messages of dgx_tcl_method_post(), src/tcl/freertos.c, is a ring buffer of ESP-IDF; the
# requirements are read before the configuration is, so it is one whether the build has Tcl or not, and costs nothing
# without it
list(APPEND dgx_priv_requires esp_ringbuf)

# The linker fragment. It has to name the archive, and the archive is named after the component, that is after
# its directory or by the component manager; so the fragment is written here.
# - The code marked DGX_HOT, what a display behind a bus runs for every window and the shapes made of such
#   windows, goes into flash in one piece: see src/dgx_hot_priv.h. The code every step of a Tcl script runs, marked
#   DGXT_HOT, joins it on the chips other than the ESP32: see src/tcl/dgx_tcl_priv.h.
# - The code marked DGX_ASIDE, what lies among the busy functions and most drawing never calls, goes into a piece of its
#   own: see src/dgx_hot_priv.h.
# - The loop of the executor of Tcl and what it calls most go into a piece of their own on the ESP32, and its table of
#   handlers across from it: DGXT_LOOP, DGXT_NEAR and DGXT_TABLE, there too.
# - Code kept in IRAM by request, past the flash cache: see docs/pen-en.md, and DGX_JPEG_IN_IRAM and DGX_TCL_IN_IRAM in
#   Kconfig.
set(dgx_ldfragments "")
if(NOT CMAKE_BUILD_EARLY_EXPANSION AND NOT dgx_linux)
	set(dgx_lf_entries "    * (dgx_hot_flash)\n    * (dgx_aside_flash)\n")
	if(CONFIG_DGX_HW_FONT_IN_IRAM)
		string(APPEND dgx_lf_entries "    hw_font (noflash_text)\n")
		string(APPEND dgx_lf_entries "    font:dgx_font_glyph (noflash_text)\n")
		string(APPEND dgx_lf_entries "    font:dgx_utf8_next (noflash_text)\n")
	endif()
	if(CONFIG_DGX_BEZIER_IN_IRAM)
		string(APPEND dgx_lf_entries "    bezier (noflash_text)\n")
		string(APPEND dgx_lf_entries "    segment (noflash_text)\n")
	endif()
	if(CONFIG_DGX_JPEG_IN_IRAM)
		string(APPEND dgx_lf_entries "    tjpgd (noflash_text)\n")
	endif()
	set(dgx_lf_step "")
	if(CONFIG_DGX_TCL_IN_IRAM)
		# the section of DGXT_STEP and DGXT_HOT: src/tcl/dgx_tcl_priv.h
		set(dgx_lf_step "[sections:dgxt_step]\nentries:\n    .dgxt_step+\n\n[scheme:dgxt_step_iram]\nentries:\n    dgxt_step -> iram0_text\n\n")
		string(APPEND dgx_lf_entries "    * (dgxt_step_iram)\n")
	elseif(CONFIG_DGX_ENABLE_TCL AND CONFIG_IDF_TARGET_ESP32)
		# The sections of DGXT_NEAR_FEW, DGXT_NEAR and DGXT_LOOP, in the order of their names, and a symbol where they
		# begin. No ALIGN() here: the Xtensa linker merges equal constants of functions up to 256 KB apart, and then
		# shrinks the code between them. A gap before an aligned address does not shrink with it, so a constant that
		# was just within reach is out of it at the end, and the firmware does not link.
		set(dgx_lf_step "[sections:dgxt_loop]\nentries:\n    .dgxt_loop+\n\n[scheme:dgxt_loop_flash]\nentries:\n    dgxt_loop -> flash_text\n\n")
		string(APPEND dgx_lf_entries "    * (dgxt_loop_flash);\n        dgxt_loop -> flash_text SORT(name) SURROUND(dgxt_loop)\n")
	endif()
	set(dgx_ldfragments "${CMAKE_CURRENT_BINARY_DIR}/dgx.lf")
	file(WRITE "${dgx_ldfragments}" "${dgx_lf_step}[sections:dgx_hot]\nentries:\n    .dgx_hot+\n\n[scheme:dgx_hot_flash]\nentries:\n    dgx_hot -> flash_text\n\n[sections:dgx_aside]\nentries:\n    .dgx_aside+\n\n[scheme:dgx_aside_flash]\nentries:\n    dgx_aside -> flash_text\n\n[mapping:dgx]\narchive: lib${COMPONENT_NAME}.a\nentries:\n${dgx_lf_entries}")
endif()

idf_component_register(
	SRCS "${srcs}"
	REQUIRES ${dgx_requires}
	PRIV_REQUIRES ${dgx_priv_requires}
	INCLUDE_DIRS ${dgx_include_dirs}
	LDFRAGMENTS ${dgx_ldfragments}
)
# The commands gpio of the scripts: dgx_tcl_init() adds them by dgx_tcl_gpio_init() when the scripts of the build call
# one, and a firmware whose scripts call none holds nothing of them.
if(CONFIG_DGX_ENABLE_TCL AND NOT DGX_FONTS_TOO_OLD AND NOT dgx_linux)
	dgx_tcl_commands(src/tcl/gpio.tcmd INIT dgx_tcl_gpio_init)
endif()
# The commands vector, arrays of numbers, and esp_log, the log of ESP-IDF: dgx_tcl_init() adds them as those above.
if(CONFIG_DGX_ENABLE_TCL AND NOT DGX_FONTS_TOO_OLD)
	dgx_tcl_commands(src/tcl/vector/dgx_vector.tcmd)
	dgx_tcl_commands(src/tcl/log/esp_log.tcmd)
endif()
# The commands dgx, which draw, those of the pictures of .dgxi files, of charts, of handwritten text, of lines drawn part by part and of QR codes, and the commands romfs of a
# pack of files: dgx_tcl_init() adds them when the scripts of the build call one, and a firmware whose scripts call
# none holds nothing of them. The commands of the screens in memory come with DGX_ENABLE_VSCREEN alone, and
# dgx morph with DGX_ENABLE_MORPH: without it a script that calls one does not build.
if(CONFIG_DGX_ENABLE_TCL AND NOT DGX_FONTS_TOO_OLD)
	dgx_tcl_commands(src/tcl/draw/dgx_draw.tcmd)
	dgx_tcl_commands(src/tcl/draw/dgx_image.tcmd)
	dgx_tcl_commands(src/tcl/draw/dgx_chart.tcmd)
	dgx_tcl_commands(src/tcl/draw/dgx_writing.tcmd)
	dgx_tcl_commands(src/tcl/draw/dgx_stroke.tcmd)
	dgx_tcl_commands(src/tcl/draw/dgx_qr.tcmd)
	dgx_tcl_commands(src/tcl/draw/dgx_romfs.tcmd)
	if(CONFIG_DGX_ENABLE_VSCREEN)
		dgx_tcl_commands(src/tcl/draw/dgx_vscreen.tcmd)
		dgx_tcl_commands(src/tcl/draw/dgx_jpeg.tcmd)
	endif()
	if(CONFIG_DGX_ENABLE_MORPH)
		dgx_tcl_commands(src/tcl/draw/dgx_morph.tcmd)
	endif()
endif()
if(dgx_ldfragments)
	# the sections of DGX_HOT and DGX_ASIDE have a place only with the fragment
	target_compile_definitions(${COMPONENT_LIB} PRIVATE DGX_HOT_SECTION=1)
	# An Xtensa linker gathers the constants of all functions at the start of the code in flash, far from the
	# functions that load them. Kept in the function, they lie in the same lines of the flash cache as its code,
	# and those of DGX_HOT in its piece.
	if(CONFIG_IDF_TARGET_ARCH_XTENSA)
		target_compile_options(${COMPONENT_LIB} PRIVATE -mtext-section-literals)
	endif()
endif()

# JPEG pictures, include/dgx_jpeg.h: by DGX's own TJpgDec, by the decoder of an ESP32-P4, and by esp_new_jpeg where
# CONFIG_DGX_JPEG_ESP_NEW_JPEG asks for it. A component is one of its own in the build, asked for by the program; DGX
# depends on none of them and takes the ones that are there, under the name the component manager gives them or that
# of their directory. What is not called is not linked.
if(NOT CMAKE_BUILD_EARLY_EXPANSION AND NOT dgx_linux)
	idf_build_get_property(dgx_build_components BUILD_COMPONENTS)
	set(dgx_jpeg_srcs "src/jpeg/jpeg.c" "src/jpeg/jpeg_tjpgd.c" "src/jpeg/tjpgd.c")
	foreach(dgx_jpeg_component espressif__esp_new_jpeg esp_new_jpeg esp_driver_jpeg)
		if(dgx_jpeg_component IN_LIST dgx_build_components)
			set(dgx_jpeg_name "")
			if(dgx_jpeg_component MATCHES "esp_new_jpeg$")
				if(CONFIG_DGX_JPEG_ESP_NEW_JPEG)
					set(dgx_jpeg_name "new")
				endif()
			elseif("esp_driver_jpeg" IN_LIST dgx_priv_requires)
				set(dgx_jpeg_name "p4")
			endif()
			if(dgx_jpeg_name)
				string(TOUPPER "${dgx_jpeg_name}" dgx_jpeg_upper)
				list(APPEND dgx_jpeg_srcs "src/jpeg/jpeg_${dgx_jpeg_name}.c")
				target_compile_definitions(${COMPONENT_LIB} PRIVATE "DGX_JPEG_${dgx_jpeg_upper}=1")
				idf_component_optional_requires(PRIVATE ${dgx_jpeg_component})
			endif()
		endif()
	endforeach()
	# the pixels of TJpgDec by the vector instructions of an ESP32-S3
	idf_build_get_property(dgx_jpeg_target IDF_TARGET)
	if(dgx_jpeg_target STREQUAL "esp32s3")
		list(APPEND dgx_jpeg_srcs "src/jpeg/tjpgd_pie.S")
	endif()
	list(REMOVE_DUPLICATES dgx_jpeg_srcs)
	target_sources(${COMPONENT_LIB} PRIVATE ${dgx_jpeg_srcs})
	# the arithmetic of a spoiled file wraps around, as the chip does it, and is not left undefined
	set_source_files_properties(src/jpeg/tjpgd.c PROPERTIES COMPILE_OPTIONS "-fwrapv")
elseif(NOT CMAKE_BUILD_EARLY_EXPANSION)
	# the window on the computer: DGX's TJpgDec alone, on one processor, as the chip has it
	target_sources(${COMPONENT_LIB} PRIVATE "src/jpeg/jpeg.c" "src/jpeg/jpeg_tjpgd.c" "src/jpeg/tjpgd.c")
	set_source_files_properties(src/jpeg/tjpgd.c PROPERTIES COMPILE_OPTIONS "-fwrapv")
endif()

# The window on the linux target: SDL2 from pkg-config; DGX_HOST_WINDOW for the program, which makes its screens
# so there; the linker sends malloc and its kin, pvPortMalloc() and vPortFree() of FreeRTOS, vTaskDelay() and
# app_main() of every component to the window.
if(dgx_linux AND NOT CMAKE_BUILD_EARLY_EXPANSION)
	find_package(PkgConfig REQUIRED)
	pkg_check_modules(DGX_SDL2 REQUIRED IMPORTED_TARGET GLOBAL sdl2)
	# the math of the C library of a chip is a library of its own on the computer
	target_link_libraries(${COMPONENT_LIB} PUBLIC PkgConfig::DGX_SDL2 m)
	target_compile_definitions(${COMPONENT_LIB} PUBLIC DGX_HOST_WINDOW)
	target_link_options(${COMPONENT_LIB} INTERFACE
		"LINKER:--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=pvPortMalloc,--wrap=vPortFree"
		"LINKER:--wrap=vTaskDelay,--wrap=app_main"
		# what the program is told of the memory left: the limits of the window, not a constant
		"LINKER:--wrap=heap_caps_get_free_size,--wrap=heap_caps_get_minimum_free_size,--wrap=heap_caps_get_largest_free_block"
		"LINKER:--wrap=esp_get_free_heap_size,--wrap=esp_get_minimum_free_heap_size"
		# app_main() of main is then wanted only by the window, whose library ESP-IDF 5.5 links after that of main
		"LINKER:--undefined=app_main")
endif()

# The driver of a DSI display got a new name for the moment a frame buffer is free, in IDF 5.5.5, 6.0.3 and 6.1:
# told by the header, for the release branches got it at different times.
if(CONFIG_DGX_ENABLE_DSI)
	idf_build_get_property(dgx_idf_path IDF_PATH)
	set(dgx_dsi_header "${dgx_idf_path}/components/esp_lcd/dsi/include/esp_lcd_mipi_dsi.h")
	if(EXISTS "${dgx_dsi_header}")
		file(STRINGS "${dgx_dsi_header}" dgx_dsi_frame_buf_complete REGEX "on_frame_buf_complete")
		if(dgx_dsi_frame_buf_complete)
			target_compile_definitions(${COMPONENT_LIB} PRIVATE DGX_DSI_FRAME_BUF_COMPLETE=1)
		endif()
	endif()
endif()
# On the ESP32-P4 the time of a hot loop depends on where it lies within 16 bytes: the same loop two bytes further
# on, moved there by a change elsewhere, took 14% longer. Every function starts on 16 bytes, so its loops keep their
# place whatever the code before it. -falign-functions does nothing at -Os; -fmin-function-alignment, from GCC 14
# (IDF 5.4), aligns at every level of optimization. Other RISC-V chips were not timed.
if(CONFIG_IDF_TARGET_ESP32P4)
	if(CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 14)
		target_compile_options(${COMPONENT_LIB} PRIVATE -fmin-function-alignment=16)
	else()
		target_compile_options(${COMPONENT_LIB} PRIVATE -falign-functions=16)
	endif()
endif()
#target_compile_options(${COMPONENT_LIB} PRIVATE -Ofast)

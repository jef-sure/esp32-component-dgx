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
	"src/draw/gauge.c" "src/draw/texture.c" "src/draw/ellipse.c" "src/draw/scroll.c" "src/draw/rectangles.c" "src/draw/segment.c" "src/draw/shape.c" "src/draw/chart.c"
	"src/vscreen/lut.c" "src/vscreen/scale.c" "src/vscreen/overlay.c" "src/vscreen/image.c" "src/vscreen/image_file.c")

list(APPEND srcs ${dgx_font_sources})

# The linux target of ESP-IDF: the program runs on the computer, and its displays are windows of SDL2
# (host/window). The buses and the panels of a board are not built for it; the panel of a window is, with
# driver/gpio.h, which that target lacks, from host/esp-idf/include.
idf_build_get_property(dgx_target IDF_TARGET)
if(dgx_target STREQUAL "linux")
	set(dgx_linux TRUE)
	list(APPEND srcs "src/drivers/panel.c" "host/window/host_screen.c")
else()
	set(dgx_linux FALSE)
endif()

if(NOT dgx_linux)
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

if(CONFIG_DGX_ENABLE_SPI_ILI_9341)
	list(APPEND srcs "src/drivers/ili9341.c")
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
	list(APPEND srcs "src/vscreen/vscreen.c" "src/vscreen/transfer.c" "src/vscreen/alpha.c")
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
	set(dgx_priv_requires esp_mm esp_timer)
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

# The linker fragment. It has to name the archive, and the archive is named after the component, that is after
# its directory or by the component manager; so the fragment is written here.
# - The code marked DGX_HOT, what a display behind a bus runs for every window and the shapes made of such
#   windows, goes into flash in one piece: see src/dgx_hot_priv.h.
# - Code kept in IRAM by request, past the flash cache: see docs/pen-en.md and DGX_JPEG_IN_IRAM in Kconfig.
set(dgx_ldfragments "")
if(NOT CMAKE_BUILD_EARLY_EXPANSION AND NOT dgx_linux)
	set(dgx_lf_entries "    * (dgx_hot_flash)\n")
	if(CONFIG_DGX_HW_FONT_IN_IRAM)
		string(APPEND dgx_lf_entries "    hw_font (noflash_text)\n")
		string(APPEND dgx_lf_entries "    font:dgx_font_find_glyph (noflash_text)\n")
		string(APPEND dgx_lf_entries "    font:dgx_utf8_next (noflash_text)\n")
	endif()
	if(CONFIG_DGX_BEZIER_IN_IRAM)
		string(APPEND dgx_lf_entries "    bezier (noflash_text)\n")
		string(APPEND dgx_lf_entries "    segment (noflash_text)\n")
	endif()
	if(CONFIG_DGX_JPEG_IN_IRAM)
		string(APPEND dgx_lf_entries "    tjpgd (noflash_text)\n")
	endif()
	set(dgx_ldfragments "${CMAKE_CURRENT_BINARY_DIR}/dgx.lf")
	file(WRITE "${dgx_ldfragments}" "[sections:dgx_hot]\nentries:\n    .dgx_hot+\n\n[scheme:dgx_hot_flash]\nentries:\n    dgx_hot -> flash_text\n\n[mapping:dgx]\narchive: lib${COMPONENT_NAME}.a\nentries:\n${dgx_lf_entries}")
endif()

idf_component_register(
	SRCS "${srcs}"
	REQUIRES ${dgx_requires}
	PRIV_REQUIRES ${dgx_priv_requires}
	INCLUDE_DIRS ${dgx_include_dirs}
	LDFRAGMENTS ${dgx_ldfragments}
)
if(dgx_ldfragments)
	# the section of DGX_HOT has a place only with the fragment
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

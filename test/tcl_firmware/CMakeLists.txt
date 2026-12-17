# A firmware with a Tcl script compiled with it, and an extension with commands in C, built in CI for several chips and
# versions of ESP-IDF:
#   idf.py -C test/tcl_firmware set-target <chip> build
#   python3 test/tcl_firmware/check.py test/tcl_firmware/build
# The script calls puts of the core, two commands of the extension, and one subcommand of a class of instances of it;
# check.py finds in the firmware no other command of the core, none of the extension, no other subcommand of the
# class, and nothing else of DGX. DGX is the checkout this directory lies in, or DGX_DIR.
# With -D TCL_FIRMWARE_DRAW=1 the script is draw.tcl instead, one command dgx that draws a line on a screen in memory the
# program lends, and check.py finds no other command dgx, no font, no JPEG and no curve in the firmware: build it apart,
#   idf.py -C test/tcl_firmware -B test/tcl_firmware/build-draw -D TCL_FIRMWARE_DRAW=1 set-target <chip> build
#   python3 test/tcl_firmware/check.py test/tcl_firmware/build-draw
# Its sdkconfig lies in its build directory, made from sdkconfig.defaults and sdkconfig.defaults.draw.
# With -D TCL_FIRMWARE_RELEASE=1 the module leaves out its tables of lines, DGX_TCL_RELEASE, and check.py finds the
# module so and the tables beside it, in a build directory of its own too, made with sdkconfig.defaults.release:
#   idf.py -C test/tcl_firmware -B test/tcl_firmware/build-release -D TCL_FIRMWARE_RELEASE=1 set-target <chip> build
#   python3 test/tcl_firmware/check.py test/tcl_firmware/build-release
# With -D TCL_FIRMWARE_COMPILER=1 the firmware has the compiler on the chip, DGX_TCL_COMPILER, and is optimized for speed,
# -O2, made with sdkconfig.defaults.compiler: the build alone is the check, with the warnings of -O2 that -Os does not
# give, which ESP-IDF makes errors; check.py is not for it, as the compiler on the chip keeps every command of the core:
#   idf.py -C test/tcl_firmware -B test/tcl_firmware/build-compiler -D TCL_FIRMWARE_COMPILER=1 set-target <chip> build
cmake_minimum_required(VERSION 3.16)
if(TCL_FIRMWARE_DRAW OR TCL_FIRMWARE_RELEASE OR TCL_FIRMWARE_COMPILER)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults")
    if(TCL_FIRMWARE_DRAW)
        list(APPEND SDKCONFIG_DEFAULTS "sdkconfig.defaults.draw")
    endif()
    if(TCL_FIRMWARE_RELEASE)
        list(APPEND SDKCONFIG_DEFAULTS "sdkconfig.defaults.release")
    endif()
    if(TCL_FIRMWARE_COMPILER)
        list(APPEND SDKCONFIG_DEFAULTS "sdkconfig.defaults.compiler")
    endif()
endif()
if(NOT DEFINED DGX_DIR)
    get_filename_component(DGX_DIR ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
endif()
set(EXTRA_COMPONENT_DIRS ${DGX_DIR})
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# the name of DGX among the components, that of its directory, which the extension requires
get_filename_component(tcl_firmware_dgx ${DGX_DIR} REALPATH)
get_filename_component(tcl_firmware_dgx ${tcl_firmware_dgx} NAME)
idf_build_set_property(TCL_FIRMWARE_DGX ${tcl_firmware_dgx})
project(tcl_firmware)

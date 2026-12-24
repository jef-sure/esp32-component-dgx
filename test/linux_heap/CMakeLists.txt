# Tasks that allocate and free at once on the linux target of ESP-IDF; built and run by check.sh.
# DGX is the checkout this directory lies in, or DGX_DIR.
cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED DGX_DIR)
	get_filename_component(DGX_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()
set(EXTRA_COMPONENT_DIRS "${DGX_DIR}")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# only main, DGX and what they ask for: the linux target of ESP-IDF has no components for the drivers of a chip
get_filename_component(dgx_name "${DGX_DIR}" NAME)
set(COMPONENTS main ${dgx_name})
project(linux_heap)

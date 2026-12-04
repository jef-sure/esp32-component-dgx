# DGX built for one chip with every option of its Kconfig, for every chip and version of ESP-IDF in CI:
#   idf.py -C test/chips set-target <chip> build
# DGX is the checkout this directory lies in, or DGX_DIR.
cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED DGX_DIR)
    get_filename_component(DGX_DIR ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
endif()
set(EXTRA_COMPONENT_DIRS ${DGX_DIR})
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

idf_build_get_property(chips_python PYTHON)
# every option of DGX is set in sdkconfig.defaults, or left out by a line that says so
execute_process(COMMAND ${chips_python} ${CMAKE_CURRENT_LIST_DIR}/chips.py options ${DGX_DIR} ${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults
                RESULT_VARIABLE chips_result)
if(chips_result)
    message(FATAL_ERROR "test/chips: sdkconfig.defaults does not name every option of DGX")
endif()

project(chips)

# The sources DGX compiles here, for this chip and these options: the component is the one in DGX_DIR, under the
# name of its directory or the name the component manager gives it.
idf_build_get_property(chips_components BUILD_COMPONENTS)
set(chips_sources "")
foreach(chips_component ${chips_components})
    idf_component_get_property(chips_dir ${chips_component} COMPONENT_DIR)
    get_filename_component(chips_dir ${chips_dir} REALPATH)
    get_filename_component(chips_dgx ${DGX_DIR} REALPATH)
    if(chips_dir STREQUAL chips_dgx)
        idf_component_get_property(chips_lib ${chips_component} COMPONENT_LIB)
        get_target_property(chips_sources ${chips_lib} SOURCES)
    endif()
endforeach()
if(NOT chips_sources)
    message(FATAL_ERROR "test/chips: DGX in ${DGX_DIR} is not a component of this build")
endif()
set(chips_made ${CMAKE_BINARY_DIR}/chips)
list(TRANSFORM chips_sources PREPEND "${DGX_DIR}/" REGEX "^[^/]")
execute_process(COMMAND ${chips_python} ${CMAKE_CURRENT_LIST_DIR}/chips.py calls ${DGX_DIR} ${chips_made} ${chips_sources}
                RESULT_VARIABLE chips_result)
if(chips_result)
    message(FATAL_ERROR "test/chips: a call of the headers of DGX has no definition")
endif()
idf_component_get_property(chips_main main COMPONENT_LIB)
target_sources(${chips_main} PRIVATE ${chips_made}/chips_calls.c)
target_include_directories(${chips_main} PRIVATE ${chips_made})

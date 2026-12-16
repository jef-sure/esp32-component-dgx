# DGX: the fonts a project needs, generated once for all of them.
#
# ESP-IDF includes this file before the CMakeLists of every component, so the program and any component can
# declare the fonts they need in their own CMakeLists:
#
#     dgx_font_need(text SIZE 12pt MONO TEXTS assets/ru.po assets/pop.pot)   # a face picked by the rules, with the characters of the texts
#     dgx_font_need(hand DGX font0ss TEXTS assets/ru.po EXCEPT "{}")          # one of DGX's fonts, used as is; its characters are checked
#     dgx_font_need(time FILE fonts/PxCgaThin8.c LETTERS "0123456789:")       # a font of the program, used as is
#     dgx_font_need(title SIZE 4.5mm POSTSCRIPT DejaVuSans TEXTS title.txt)  # an exact face at a size in millimeters
#     dgx_font_need(label SIZE 16px POSTSCRIPT DejaVuSans BITS 4 TEXTS ui.po) # 4 bits a pixel: soft edges
#     dgx_font_need(note SOURCE fonts/Note.ttf SIZE 30px TEXTS note.txt)      # a font file of the program, rendered at 30 px
#     dgx_font_need(menu SIZE 9px FAMILY "Droid Sans" PATCH fixes/menu.patch.json TEXTS menu.po)  # with the fixes of the font editor
#
# or keep them in a file with the same keywords, dgx_font_needs_file(fonts.needs), which a program's host build can
# read as well (dgx_fonts.py build fonts.needs OUT --scale 4 ...). The program declares, once, the board the sizes
# are for and the rules that pick faces (see font2c/dgx_fonts.py):
#
#     dgx_fonts_board(PIXELS 1280 800 MM 217 136)   # the display, for sizes in millimeters
#     dgx_fonts_scale(4)                             # display pixels per point of the frame, for sizes in points; 1 by default
#     dgx_fonts_scale(FIT 320 200)                   # or: the largest whole scale at which a 320x200 frame fits the display
#     dgx_fonts_scale(FIT 320 240 FRACTION)          # or: the largest one in sixteenths, 1.3125 on a display of 480x320
#     dgx_fonts_rules(fonts.rules)                   # required by any need without an exact face
#     dgx_fonts_files()                              # every font also as a file of bytes, .dgxf, beside dgx_fonts.c,
#                                                    # embedded as dgx_asset_<name> of dgx_assets.h
#
# The pictures of PNG files a project needs are declared the same way, by dgx_image_need() and
# dgx_image_needs_file(): see their part at the end of this file.
#
# At the end of the configure step one build rule is created for all the needs: font2c/dgx_fonts.py of DGX generates
# dgx_fonts.c and dgx_fonts.h in the build directory, one font per face and size with the characters of every need
# that uses it, and a function dgx_font_<need>() for each need; the files are compiled into the DGX library and the
# header is on its include path. They are regenerated only when a need's texts, its fonts, the rules, a list or the
# tool change, and rewritten only when they differ. The fonts include the faces that fontconfig and the rules found:
# the script names the files it took in a depfile, which CMake 3.20 and later read. A face installed anew, or put into
# a directory the rules take faces from, is not seen until one of those files changes: touch the rules to make the
# fonts again. A project with no needs generates nothing and requires nothing of the
# host; one with needs builds font2c from its source on the host (FreeType) and finds faces with fontconfig. Paths
# are resolved from the CMakeLists that gives them. Beside the two files, fonts-used.txt lists every font the program
# uses, with what its file says of its license; a deny in the rules keeps a font out however it is asked for.
#
# A font rendered from a face takes its patch, the fixes made to it in the font editor of DGX: the one PATCH names,
# or else a .patch.json with a part for the font, which names it by the name font2c gives it (family, style and
# size), found beside the CMakeLists that declares the need, beside its SOURCE, or in src/fonts of DGX. A patch added
# or changed there makes the fonts again.

set(DGX_FONTS_COMPONENT_DIR "${COMPONENT_DIR}")
set(DGX_FONTS_COMPONENT_NAME "${COMPONENT_NAME}")

# cmake_language(DEFER) gathers the needs at the end of the configure step; it came with CMake 3.19. The CMake of
# ESP-IDF's tools is newer; an older one of the system stops at the first need with this message, and a project
# without needs is not affected.
if(CMAKE_VERSION VERSION_LESS 3.19)
    set(DGX_FONTS_TOO_OLD "the fonts made at build time need CMake 3.19 or later, and this is CMake ${CMAKE_VERSION}")
endif()

# The depfile of the rule names files by their absolute paths, which Ninja takes when CMake rewrites the depfile for it
# (CMP0116). The policy holds for this file and its functions only: include() gives the file a policy scope of its own.
if(POLICY CMP0116)
    cmake_policy(SET CMP0116 NEW)
endif()

# A record of a need waits in a CMake list until it is written: the brackets and semicolons among its characters are
# hidden on the way, or CMake would split and join the list at them.
function(_dgx_fonts_encode out text)
    string(REPLACE "[" "@DGX_LB@" text "${text}")
    string(REPLACE "]" "@DGX_RB@" text "${text}")
    string(REPLACE ";" "@DGX_SEMI@" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(_dgx_fonts_decode out text)
    string(REPLACE "@DGX_LB@" "[" text "${text}")
    string(REPLACE "@DGX_RB@" "]" text "${text}")
    string(REPLACE "@DGX_SEMI@" ";" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# the patches of the font editor in a directory; one added or removed there configures the project again
function(_dgx_fonts_patches_in out dir)
    file(GLOB found CONFIGURE_DEPENDS "${dir}/*.patch.json")
    set(${out} "${found}" PARENT_SCOPE)
endfunction()

function(_dgx_font_absolute out path)
    get_filename_component(abs "${path}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_LIST_DIR}")
    set(${out} "${abs}" PARENT_SCOPE)
endfunction()

# A font a component or the program needs: its name, the characters it must contain (TEXTS, LETTERS) and where it comes from.
function(dgx_font_need name)
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "dgx_font_need(${name}): ${DGX_FONTS_TOO_OLD}")
    endif()
    if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "dgx_font_need: the name of a need must be a C identifier, not '${name}'")
    endif()
    # The arguments are read here, not by cmake_parse_arguments, which takes any argument equal to a keyword for that
    # keyword: CMake drops the quotes before a function sees its arguments, so LETTERS "DGX" would lose its letters to
    # the keyword DGX. A keyword with one value takes the next argument as it is, whatever it says; TEXTS takes the
    # arguments up to the next keyword.
    set(one SIZE BITS FAMILY POSTSCRIPT DGX FILE SOURCE LETTERS EXCEPT PATCH)
    foreach(key IN LISTS one)
        unset(N_${key})
    endforeach()
    set(N_MONO FALSE)
    set(N_TEXTS "")
    set(unknown "")
    set(seen "")
    set(texts FALSE)
    set(i 1)
    while(i LESS ARGC)
        set(arg "${ARGV${i}}")
        if(arg STREQUAL "TEXTS")
            set(texts TRUE)
        elseif(arg STREQUAL "MONO" OR arg IN_LIST one)
            # a keyword given twice would keep its last value in silence
            if(arg IN_LIST seen)
                message(FATAL_ERROR "dgx_font_need(${name}): ${arg} given twice")
            endif()
            list(APPEND seen "${arg}")
            set(texts FALSE)
            if(arg STREQUAL "MONO")
                set(N_MONO TRUE)
            else()
                math(EXPR i "${i} + 1")
                if(NOT i LESS ARGC)
                    message(FATAL_ERROR "dgx_font_need(${name}): ${arg} without a value")
                endif()
                set(N_${arg} "${ARGV${i}}")
            endif()
        elseif(texts)
            list(APPEND N_TEXTS "${arg}")
        else()
            list(APPEND unknown "${arg}")
        endif()
        math(EXPR i "${i} + 1")
    endwhile()
    if(unknown)
        message(FATAL_ERROR "dgx_font_need(${name}): unknown keywords ${unknown}")
    endif()
    set(lines "need ${name} ${CMAKE_CURRENT_LIST_FILE}")
    set(inputs "")
    if(DEFINED N_SIZE)
        list(APPEND lines "size ${N_SIZE}")
    endif()
    if(DEFINED N_BITS)
        list(APPEND lines "bits ${N_BITS}")
    endif()
    if(N_MONO)
        list(APPEND lines "mono 1")
    endif()
    foreach(key FAMILY POSTSCRIPT LETTERS EXCEPT DGX)
        if(DEFINED N_${key})
            string(TOLOWER "${key}" low)
            _dgx_fonts_encode(value "${N_${key}}")
            list(APPEND lines "${low} ${value}")
        endif()
    endforeach()
    if(DEFINED N_DGX)
        if(NOT EXISTS "${DGX_FONTS_COMPONENT_DIR}/src/fonts/${N_DGX}.c")
            message(FATAL_ERROR "dgx_font_need(${name}): DGX has no font ${N_DGX}; its fonts are the .c files of ${DGX_FONTS_COMPONENT_DIR}/src/fonts")
        endif()
        list(APPEND inputs "${DGX_FONTS_COMPONENT_DIR}/src/fonts/${N_DGX}.c")
    endif()
    foreach(key FILE SOURCE PATCH)
        if(DEFINED N_${key})
            string(TOLOWER "${key}" low)
            _dgx_font_absolute(abs "${N_${key}}")
            if(NOT EXISTS "${abs}")
                message(FATAL_ERROR "dgx_font_need(${name}): ${key} ${abs} does not exist")
            endif()
            list(APPEND lines "${low} ${abs}")
            list(APPEND inputs "${abs}")
        endif()
    endforeach()
    # the patches its font may find by its name: beside this CMakeLists and beside its SOURCE
    _dgx_fonts_patches_in(patches "${CMAKE_CURRENT_LIST_DIR}")
    list(APPEND inputs ${patches})
    if(DEFINED N_SOURCE)
        _dgx_font_absolute(abs "${N_SOURCE}")
        get_filename_component(dir "${abs}" DIRECTORY)
        _dgx_fonts_patches_in(patches "${dir}")
        list(APPEND inputs ${patches})
    endif()
    foreach(text IN LISTS N_TEXTS)
        _dgx_font_absolute(abs "${text}")
        if(NOT EXISTS "${abs}")
            message(FATAL_ERROR "dgx_font_need(${name}): TEXTS ${abs} does not exist")
        endif()
        list(APPEND lines "text ${abs}")
        list(APPEND inputs "${abs}")
    endforeach()
    string(JOIN "\n" record ${lines})
    set_property(GLOBAL APPEND PROPERTY DGX_FONT_NEEDS "${record}")
    set_property(GLOBAL APPEND PROPERTY DGX_FONT_INPUTS ${inputs})
endfunction()

# The display the fonts are made for: PIXELS w h and MM w h (for sizes in mm). Declared once, by the program or its board file.
function(dgx_fonts_board)
    cmake_parse_arguments(PARSE_ARGV 0 B "" "" "PIXELS;MM")
    if(B_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "dgx_fonts_board: unknown keywords ${B_UNPARSED_ARGUMENTS}; expected PIXELS w h, MM w h (the scale is declared with dgx_fonts_scale(n))")
    endif()
    set(lines "")
    foreach(key PIXELS MM)
        if(DEFINED B_${key})
            list(LENGTH B_${key} count)
            if(NOT count EQUAL 2)
                message(FATAL_ERROR "dgx_fonts_board: ${key} takes the width and the height")
            endif()
            string(TOLOWER "${key}" low)
            string(REPLACE ";" " " pair "${B_${key}}")
            list(APPEND lines "board ${low} ${pair}")
        endif()
    endforeach()
    if(NOT lines)
        message(FATAL_ERROR "dgx_fonts_board: expected PIXELS w h, MM w h")
    endif()
    set_property(GLOBAL APPEND PROPERTY DGX_FONTS_SETTINGS ${lines})
endfunction()

# The frame scale: display pixels per point of the frame, for sizes in points; 1 by default. Declared once, by the program:
# a number, dgx_fonts_scale(4); or a rule the fonts are made by on the display of dgx_fonts_board(PIXELS ... MM ...),
# dgx_fonts_scale(FIT 320 200), the largest whole scale at which a frame of 320x200 points fits the display,
# dgx_fonts_scale(FIT 320 240 FRACTION), the largest one in sixteenths, and dgx_fonts_scale(MM 0.3), the whole scale
# at which a point is about 0.3 mm. Without a display a rule gives 1. The program gets the number as DGX_FONTS_SCALE
# of dgx_fonts.h, and in sixteenths as DGX_FONTS_SCALE16.
function(dgx_fonts_scale)
    set(words ${ARGN})
    list(LENGTH words count)
    if(count EQUAL 1 AND words MATCHES "^[0-9]+(\\.[0-9]+)?$")
        set(line "scale ${words}")
    elseif(count EQUAL 3 AND words MATCHES "^FIT;[0-9]+;[0-9]+$")
        list(GET words 1 w)
        list(GET words 2 h)
        set(line "scale fit ${w} ${h}")
    elseif(count EQUAL 4 AND words MATCHES "^FIT;[0-9]+;[0-9]+;FRACTION$")
        list(GET words 1 w)
        list(GET words 2 h)
        set(line "scale fit ${w} ${h} fraction")
    elseif(count EQUAL 2 AND words MATCHES "^MM;[0-9]+(\\.[0-9]+)?$")
        list(GET words 1 x)
        set(line "scale mm ${x}")
    else()
        message(FATAL_ERROR "dgx_fonts_scale: expected a number, FIT <w> <h>, FIT <w> <h> FRACTION or MM <x>, not '${ARGN}'")
    endif()
    set_property(GLOBAL APPEND PROPERTY DGX_FONTS_SETTINGS "${line}")
endfunction()

# Every font of the program also as a file of bytes, <name>.dgxf, beside dgx_fonts.c, and dgx_fonts-files.txt there,
# a line "<name in C> <file>" for every name a font is taken by: for a program that reads fonts as bytes
# (dgx_font_file.h). The fonts font2c makes, every font of DGX and the fonts of C of the program; the last two are
# compiled on the host to be written. Declared once, by the program; without it no file of bytes is made.
function(dgx_fonts_files)
    if(ARGN)
        message(FATAL_ERROR "dgx_fonts_files: takes nothing, not ${ARGN}")
    endif()
    set_property(GLOBAL APPEND PROPERTY DGX_FONTS_SETTINGS "files")
endfunction()

# The rules that pick faces for needs without an exact face (the file format: font2c/dgx_fonts.py). Declared once.
function(dgx_fonts_rules path)
    get_property(told GLOBAL PROPERTY DGX_FONTS_RULES)
    if(told)
        message(FATAL_ERROR "dgx_fonts_rules: declared twice")
    endif()
    _dgx_font_absolute(abs "${path}")
    set_property(GLOBAL PROPERTY DGX_FONTS_RULES "${abs}")
endfunction()

# The needs of a file, one keyword per line, the same keywords dgx_font_need() takes (the format is described in
# font2c/dgx_fonts.py): for a program that is also built on the host, where dgx_fonts.py generates the same fonts
# from the same file without CMake. Paths in the file are resolved from its directory; rules, scale and board lines
# in it count as dgx_fonts_rules(), dgx_fonts_scale() and dgx_fonts_board().
function(dgx_font_needs_file path)
    _dgx_font_absolute(abs "${path}")
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "dgx_font_needs_file(${path}): ${DGX_FONTS_TOO_OLD}")
    endif()
    if(NOT EXISTS "${abs}")
        message(FATAL_ERROR "dgx_font_needs_file: ${abs} does not exist")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${abs}")
    get_filename_component(dir "${abs}" DIRECTORY)
    # read whole and split here: a bracket among the characters of a line would make CMake join the lines of a list
    file(READ "${abs}" content)
    string(ASCII 239 187 191 bom)
    string(SUBSTRING "${content}" 0 3 head)
    if(head STREQUAL bom)
        string(SUBSTRING "${content}" 3 -1 content)
    endif()
    string(REPLACE "\r" "" content "${content}")
    _dgx_fonts_encode(content "${content}")
    string(REPLACE "\n" ";" lines "${content}")
    set(record "")
    set(inputs "")
    set(number 0)
    foreach(line IN LISTS lines)
        math(EXPR number "${number} + 1")
        string(REGEX REPLACE "^[ \t]+" "" line "${line}")
        if(line MATCHES "^[ \t]*$" OR line MATCHES "^#")
            continue()
        endif()
        if(line MATCHES "^need[ \t]+([A-Za-z_][A-Za-z0-9_]*)[ \t]*$")
            if(record)
                set_property(GLOBAL APPEND PROPERTY DGX_FONT_NEEDS "${record}")
            endif()
            set(record "need ${CMAKE_MATCH_1} ${abs}:${number}")
        elseif(line MATCHES "^(text|file|source|patch)[ \t]+(.+)$")
            set(key "${CMAKE_MATCH_1}")
            string(STRIP "${CMAKE_MATCH_2}" given)
            _dgx_fonts_decode(given "${given}")
            get_filename_component(p "${given}" ABSOLUTE BASE_DIR "${dir}")
            if(NOT EXISTS "${p}")
                message(FATAL_ERROR "${abs}:${number}: ${key} ${p} does not exist")
            endif()
            if(key STREQUAL "source")
                get_filename_component(sdir "${p}" DIRECTORY)
                _dgx_fonts_patches_in(patches "${sdir}")
                list(APPEND inputs ${patches})
            endif()
            _dgx_fonts_encode(p "${p}")
            string(APPEND record "\n${key} ${p}")
            list(APPEND inputs "${p}")
        elseif(line MATCHES "^dgx[ \t]+([A-Za-z_][A-Za-z0-9_]*)[ \t]*$")
            if(NOT EXISTS "${DGX_FONTS_COMPONENT_DIR}/src/fonts/${CMAKE_MATCH_1}.c")
                message(FATAL_ERROR "${abs}:${number}: DGX has no font ${CMAKE_MATCH_1}; its fonts are the .c files of ${DGX_FONTS_COMPONENT_DIR}/src/fonts")
            endif()
            string(APPEND record "\ndgx ${CMAKE_MATCH_1}")
            list(APPEND inputs "${DGX_FONTS_COMPONENT_DIR}/src/fonts/${CMAKE_MATCH_1}.c")
        elseif(line MATCHES "^rules[ \t]+(.+)$")
            get_property(told GLOBAL PROPERTY DGX_FONTS_RULES)
            if(told)
                message(FATAL_ERROR "${abs}:${number}: the rules are declared twice")
            endif()
            string(STRIP "${CMAKE_MATCH_1}" given)
            _dgx_fonts_decode(given "${given}")
            get_filename_component(p "${given}" ABSOLUTE BASE_DIR "${dir}")
            set_property(GLOBAL PROPERTY DGX_FONTS_RULES "${p}")
        elseif(line MATCHES "^board[ \t]+(pixels|mm)[ \t]+" OR line MATCHES "^scale[ \t]+")
            string(STRIP "${line}" line)
            set_property(GLOBAL APPEND PROPERTY DGX_FONTS_SETTINGS "${line}")
        elseif(line MATCHES "^(letters|except)[ \t]")
            if(NOT record)
                message(FATAL_ERROR "${abs}:${number}: '${line}' comes before any need")
            endif()
            string(APPEND record "\n${line}")
        elseif(line MATCHES "^(size|bits|mono|family|postscript)[ \t]")
            if(NOT record)
                message(FATAL_ERROR "${abs}:${number}: '${line}' comes before any need")
            endif()
            string(STRIP "${line}" line)
            string(APPEND record "\n${line}")
        else()
            _dgx_fonts_decode(line "${line}")
            message(FATAL_ERROR "${abs}:${number}: not a keyword of a need: '${line}'")
        endif()
    endforeach()
    if(record)
        set_property(GLOBAL APPEND PROPERTY DGX_FONT_NEEDS "${record}")
    endif()
    # the patches its fonts may find by their names beside it
    _dgx_fonts_patches_in(patches "${dir}")
    list(APPEND inputs ${patches})
    set_property(GLOBAL APPEND PROPERTY DGX_FONT_INPUTS ${inputs})
endfunction()

# A list of fonts for font2c -jo, passed through as is: one font per line, [-n name] [-f letters] [-p patch]
# [-P dir] fontfile size [first last]..., paths resolved from the directory of the list. Its fonts go into the same dgx_fonts.c and their
# functions are declared in dgx_fonts.h: for a component or a program that names its font files and characters
# itself, alongside the needs.
function(dgx_font_list path)
    _dgx_font_absolute(abs "${path}")
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "dgx_font_list(${path}): ${DGX_FONTS_TOO_OLD}")
    endif()
    if(NOT EXISTS "${abs}")
        message(FATAL_ERROR "dgx_font_list: ${abs} does not exist")
    endif()
    # the files of the list are read here: a file it names anew is an input once the project is configured again
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${abs}")
    get_filename_component(dir "${abs}" DIRECTORY)
    set(inputs "${abs}")
    file(STRINGS "${abs}" lines ENCODING UTF-8)
    foreach(line IN LISTS lines)
        string(REGEX REPLACE "#.*$" "" line "${line}")
        separate_arguments(words NATIVE_COMMAND "${line}")
        # every word that names a file, whatever its ending: the font files and the files of -f
        foreach(word IN LISTS words)
            if(word MATCHES "^-" OR word MATCHES "^(0[xX][0-9A-Fa-f]+|[0-9]+)$")
                continue()
            endif()
            get_filename_component(p "${word}" ABSOLUTE BASE_DIR "${dir}")
            if(EXISTS "${p}" AND NOT IS_DIRECTORY "${p}")
                list(APPEND inputs "${p}")
            elseif(IS_DIRECTORY "${p}")
                # a directory of -P: the patches font2c may find in it
                _dgx_fonts_patches_in(patches "${p}")
                list(APPEND inputs ${patches})
            endif()
        endforeach()
    endforeach()
    set_property(GLOBAL APPEND PROPERTY DGX_FONT_NEEDS "list ${abs}")
    set_property(GLOBAL APPEND PROPERTY DGX_FONT_INPUTS ${inputs})
endfunction()

# The single build rule for all the needs, created at the end of the configure step.
function(_dgx_fonts_finish)
    get_property(needs GLOBAL PROPERTY DGX_FONT_NEEDS)
    if(NOT needs)
        return()
    endif()
    get_property(board GLOBAL PROPERTY DGX_FONTS_SETTINGS)
    get_property(rules GLOBAL PROPERTY DGX_FONTS_RULES)
    get_property(inputs GLOBAL PROPERTY DGX_FONT_INPUTS)
    # the fixes DGX keeps for the faces it knows, taken by every font made of one of them
    _dgx_fonts_patches_in(patches "${DGX_FONTS_COMPONENT_DIR}/src/fonts")
    list(APPEND inputs ${patches})
    set(out "${CMAKE_BINARY_DIR}/dgx_fonts")
    file(MAKE_DIRECTORY "${out}")
    set(content "# the needs of the project, gathered from its CMakeLists files at configure time; generated, do not edit\ncomponent ${DGX_FONTS_COMPONENT_DIR}\n")
    foreach(line IN LISTS board)
        string(APPEND content "${line}\n")
    endforeach()
    if(rules)
        string(APPEND content "rules ${rules}\n")
        list(APPEND inputs "${rules}")
    endif()
    string(JOIN "\n" all ${needs})
    _dgx_fonts_decode(all "${all}")
    string(APPEND content "${all}\n")
    set(needs_file "${out}/needs.txt")
    set(old "")
    if(EXISTS "${needs_file}")
        file(READ "${needs_file}" old)
    endif()
    if(NOT old STREQUAL content)
        file(WRITE "${needs_file}" "${content}")
    endif()
    idf_build_get_property(python PYTHON)
    set(tool "${DGX_FONTS_COMPONENT_DIR}/font2c/dgx_fonts.py")
    # the files the fonts were made of that are known only when they are made, the faces fontconfig and the rules
    # found: the script names them in a depfile, which CMake takes from 3.20 on, with every generator
    set(depfile_args "")
    set(depfile_option "")
    if(NOT CMAKE_VERSION VERSION_LESS 3.20)
        set(depfile_args --depfile "${out}/dgx_fonts.d")
        set(depfile_option DEPFILE "${out}/dgx_fonts.d")
    endif()
    # with the fonts as files, their index too: written again whenever one of the files is, see _dgx_assets_finish
    set(files_index "")
    if("files" IN_LIST board)
        set(files_index "${out}/dgx_fonts-files.txt")
    endif()
    add_custom_command(OUTPUT "${out}/dgx_fonts.c" "${out}/dgx_fonts.h" "${out}/fonts-used.txt" ${files_index}
        COMMAND ${python} "${tool}" build "${needs_file}" "${out}" ${depfile_args}
        DEPENDS "${tool}" "${DGX_FONTS_COMPONENT_DIR}/font2c/font2c.c" "${DGX_FONTS_COMPONENT_DIR}/font2c/dgxf_write.h"
                "${DGX_FONTS_COMPONENT_DIR}/font2c/dgxf_font.h" "${needs_file}" ${inputs}
        ${depfile_option}
        COMMENT "DGX: the fonts of the program by its needs"
        VERBATIM)
    add_custom_target(dgx_fonts_made DEPENDS "${out}/dgx_fonts.c" "${out}/dgx_fonts.h")
    if("files" IN_LIST board)
        # every font file is embedded too, as dgx_asset_<its name>, by the rule of _dgx_assets_finish
        set_property(GLOBAL PROPERTY DGX_ASSETS_FONTS "${out}/dgx_fonts-files.txt")
        set_property(GLOBAL PROPERTY DGX_ASSETS_FONTS_MADE "${out}/dgx_fonts.c" "${files_index}")
    endif()
    idf_component_get_property(lib ${DGX_FONTS_COMPONENT_NAME} COMPONENT_LIB)
    set_source_files_properties("${out}/dgx_fonts.c" "${out}/dgx_fonts.h" TARGET_DIRECTORY ${lib} PROPERTIES GENERATED TRUE)
    target_sources(${lib} PRIVATE "${out}/dgx_fonts.c")
    target_include_directories(${lib} PUBLIC "${out}")
    add_dependencies(${lib} dgx_fonts_made)
    set(count 0)
    set(listed 0)
    foreach(n IN LISTS needs)
        if(n MATCHES "^list ")
            math(EXPR listed "${listed} + 1")
        else()
            math(EXPR count "${count} + 1")
        endif()
    endforeach()
    message(STATUS "DGX fonts: ${count} need(s) and ${listed} list(s), generated into ${out}; "
        "the fonts used and their licenses are listed in ${out}/fonts-used.txt: make sure you may use every one of them")
endfunction()

if(NOT DGX_FONTS_TOO_OLD)
    cmake_language(DEFER CALL _dgx_fonts_finish)
endif()

# ---- DGX: the pictures a project needs, made once for all of them ----
#
#     dgx_image_need(wifi PNG art/wifi0.png art/wifi1.png art/wifi2.png BITS 1)   # a set of states of an icon, 1 bit
#     dgx_image_need(logo PNG art/logo.png BITS 16 BACKGROUND 000000)              # RGB565, the transparent painted black
#     dgx_image_need(bell SVG art/bell.svg SIZE 6mm 0 BITS 8 MASK)                 # an SVG 6 mm wide, with soft edges
#     dgx_image_needs_file(images.txt)                                              # a need a line, the same words
#
# The words are those of tools/dgx_images.py, which tells them: PNG <file>..., JPEG <file>..., SVG <file>... or
# GIF <file>, SIZE <w> <h> or SCALE <k> of an SVG, BITS, INDEXED, PIXELS or MASK, REDUCE, DITHER, INK DARK|LIGHT,
# ALPHA, BACKGROUND <rrggbb>, ORIGIN <x> <y>, DELAY <ms>, LOOPS <n>. Sizes are those of the fonts: in points of the
# frame, mm and px, by dgx_fonts_board() and dgx_fonts_scale(), and in % of the display. Paths are resolved from the
# CMakeLists that gives them, or from the file of needs. The needs are checked by the tool as the project is configured, and a mistake stops
# it with the file and the line. At the end of the configure step one build rule makes all of them into
# build/dgx_images/: <name>.dgxi of every need and dgx_images-files.txt, a line "<name> <file>" each. They are made
# again when a PNG, a need or the tool changes; a file of needs changed configures the project again. The pictures
# are read with dgx_image_file.h.
#
# Every file of a picture, and with dgx_fonts_files() every file of a font, is embedded by build/dgx_assets/dgx_assets.S
# as dgx_asset_<name>, its length dgx_asset_<name>_size, declared in dgx_assets.h: at an address divisible by 4, on any
# version of ESP-IDF, and in a section of its own, which the linker leaves out when the program does not name it. A
# font is named by its file, dgx_asset_TerminusTTFMedium12; two files of one name stop the build.

function(dgx_image_need name)
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "dgx_image_need(${name}): the pictures made at build time need CMake 3.19 or later, and this is CMake ${CMAKE_VERSION}")
    endif()
    if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "dgx_image_need: the name of a need must be a C identifier, not '${name}'")
    endif()
    # a line of a file of needs, every word in double quotes, the paths of PNG made absolute; FROM tells the tool
    # where the need was given, for its errors
    set(keywords PNG JPEG SVG GIF SIZE SCALE BITS INDEXED PIXELS MASK REDUCE DITHER INK ALPHA BACKGROUND ORIGIN DELAY LOOPS)
    set(line "${name} FROM \"${CMAKE_CURRENT_LIST_FILE}\"")
    set(paths FALSE)
    foreach(word IN LISTS ARGN)
        if(word MATCHES "\"")
            message(FATAL_ERROR "dgx_image_need(${name}): a word with a double quote in it: ${word}")
        endif()
        if(word IN_LIST keywords)
            string(APPEND line " ${word}")
            set(paths FALSE)
            if(word STREQUAL "PNG" OR word STREQUAL "JPEG" OR word STREQUAL "SVG" OR word STREQUAL "GIF")
                set(paths TRUE)
            endif()
        elseif(paths)
            get_filename_component(abs "${word}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_LIST_DIR}")
            string(APPEND line " \"${abs}\"")
        else()
            string(APPEND line " \"${word}\"")
        endif()
    endforeach()
    _dgx_fonts_encode(line "${line}")
    set_property(GLOBAL APPEND PROPERTY DGX_IMAGE_LINES "${line}")
endfunction()

# The needs of pictures in a file, a need a line, for a program whose CMakeLists is written once and its needs by a tool
# (the builder of dgx-ui) or by hand; dgx_images.py build reads the same file on the host.
function(dgx_image_needs_file path)
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "dgx_image_needs_file(${path}): the pictures made at build time need CMake 3.19 or later, and this is CMake ${CMAKE_VERSION}")
    endif()
    _dgx_font_absolute(abs "${path}")
    if(NOT EXISTS "${abs}")
        message(FATAL_ERROR "dgx_image_needs_file: ${abs} does not exist")
    endif()
    if(abs MATCHES "\"")
        message(FATAL_ERROR "dgx_image_needs_file: a path with a double quote in it: ${abs}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${abs}")
    _dgx_fonts_encode(line "needs \"${abs}\"")
    set_property(GLOBAL APPEND PROPERTY DGX_IMAGE_LINES "${line}")
endfunction()

# The single build rule for all the needs of pictures, created at the end of the configure step.
function(_dgx_images_finish)
    get_property(lines GLOBAL PROPERTY DGX_IMAGE_LINES)
    if(NOT lines)
        return()
    endif()
    set(out "${CMAKE_BINARY_DIR}/dgx_images")
    set(tool "${DGX_FONTS_COMPONENT_DIR}/tools/dgx_images.py")
    file(MAKE_DIRECTORY "${out}")
    string(JOIN "\n" all ${lines})
    _dgx_fonts_decode(all "${all}")
    set(content "# the needs of pictures of the project, gathered from its CMakeLists files at configure time; generated, do not edit\n${all}\n")
    set(needs "${out}/needs.txt")
    set(old "")
    if(EXISTS "${needs}")
        file(READ "${needs}" old)
    endif()
    if(NOT old STREQUAL content)
        file(WRITE "${needs}" "${content}")
    endif()
    # the display of the fonts, for the sizes of SVG pictures
    get_property(settings GLOBAL PROPERTY DGX_FONTS_SETTINGS)
    set(board "")
    foreach(setting IN LISTS settings)
        if(setting MATCHES "^board (pixels|mm) ([^ ]+) ([^ ]+)$")
            list(APPEND board "--${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}" "${CMAKE_MATCH_3}")
        elseif(setting MATCHES "^scale (.+)$")
            separate_arguments(words UNIX_COMMAND "${CMAKE_MATCH_1}")
            list(APPEND board --scale ${words})
        endif()
    endforeach()
    idf_build_get_property(python PYTHON)
    execute_process(COMMAND ${python} "${tool}" check "${needs}" --depends "${out}/depends.txt" ${board}
        RESULT_VARIABLE failed ERROR_VARIABLE told OUTPUT_QUIET)
    if(failed)
        string(STRIP "${told}" told)
        message(FATAL_ERROR "${told}")
    endif()
    file(STRINGS "${out}/depends.txt" depends ENCODING UTF-8)
    set(made "")
    set(pngs "")
    set(files "")
    foreach(d IN LISTS depends)
        if(d MATCHES "^need (.+)$")
            list(APPEND made "${out}/${CMAKE_MATCH_1}.dgxi")
        elseif(d MATCHES "^png (.+)$")
            list(APPEND pngs "${CMAKE_MATCH_1}")
        elseif(d MATCHES "^needs (.+)$" AND NOT CMAKE_MATCH_1 STREQUAL needs)
            list(APPEND files "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    # a file of needs taken by another one configures the project again when it changes, as the ones it names do
    set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${files})
    set(outputs ${made} "${out}/dgx_images-files.txt")
    add_custom_command(OUTPUT ${outputs}
        COMMAND ${python} "${tool}" build "${needs}" "${out}" --no-assets ${board}
        DEPENDS "${tool}" "${needs}" ${pngs} ${files}
        COMMENT "DGX: the pictures of the program by its needs"
        VERBATIM)
    add_custom_target(dgx_images_made DEPENDS ${outputs})
    set_property(GLOBAL PROPERTY DGX_ASSETS_IMAGES "${out}/dgx_images-files.txt")
    set_property(GLOBAL PROPERTY DGX_ASSETS_IMAGES_MADE ${outputs})
    list(LENGTH made count)
    message(STATUS "DGX images: ${count} need(s), made into ${out}; dgx_assets.h names them")
endfunction()

# The rule that embeds the files of the pictures and of the fonts, created after the rules that make them.
function(_dgx_assets_finish)
    get_property(images GLOBAL PROPERTY DGX_ASSETS_IMAGES)
    get_property(fonts GLOBAL PROPERTY DGX_ASSETS_FONTS)
    if(NOT images AND NOT fonts)
        return()
    endif()
    get_property(images_made GLOBAL PROPERTY DGX_ASSETS_IMAGES_MADE)
    get_property(fonts_made GLOBAL PROPERTY DGX_ASSETS_FONTS_MADE)
    set(out "${CMAKE_BINARY_DIR}/dgx_assets")
    set(tool "${DGX_FONTS_COMPONENT_DIR}/tools/dgx_images.py")
    file(MAKE_DIRECTORY "${out}")
    set(lists "")
    if(images)
        list(APPEND lists --images "${images}")
    endif()
    if(fonts)
        list(APPEND lists --fonts "${fonts}")
    endif()
    idf_build_get_property(python PYTHON)
    add_custom_command(OUTPUT "${out}/dgx_assets.S" "${out}/dgx_assets.h"
        COMMAND ${python} "${tool}" assets "${out}" ${lists}
        DEPENDS "${tool}" ${images_made} ${fonts_made}
        COMMENT "DGX: the files of the pictures and the fonts embedded"
        VERBATIM)
    add_custom_target(dgx_assets_made DEPENDS "${out}/dgx_assets.S" "${out}/dgx_assets.h")
    idf_component_get_property(lib ${DGX_FONTS_COMPONENT_NAME} COMPONENT_LIB)
    set_source_files_properties("${out}/dgx_assets.S" "${out}/dgx_assets.h" TARGET_DIRECTORY ${lib} PROPERTIES GENERATED TRUE)
    # the files .incbin takes are no dependency CMake sees in the assembly; its text names a digest of each, so it
    # changes, and is assembled again, when one of them does
    target_sources(${lib} PRIVATE "${out}/dgx_assets.S")
    target_include_directories(${lib} PUBLIC "${out}")
    add_dependencies(${lib} dgx_assets_made)
endfunction()

if(NOT DGX_FONTS_TOO_OLD)
    cmake_language(DEFER CALL _dgx_images_finish)
    cmake_language(DEFER CALL _dgx_assets_finish)
endif()

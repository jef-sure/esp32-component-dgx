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
#     dgx_font_need(big SIZE 40px POSTSCRIPT DejaVuSans LETTERS "0123456789" ROMFS res)      # into the pack of the partition res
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
# dgx_image_needs_file(): see their part of this file. The last part, dgx_romfs_create_partition_image(), packs a
# directory of the project into a partition of the flash; a need of a font, of a picture or of a Tcl module with ROMFS
# <partition> goes into that pack in place of the firmware.
#
# At the end of the configure step one build rule is created for all the needs: font2c/dgx_fonts.py of DGX generates
# dgx_fonts.c and dgx_fonts.h in the build directory, one font per face and size with the characters of every need
# that uses it, and a constant dgx_font_<need> for each need; the files are compiled into the DGX library and the
# header is on its include path. A need with ROMFS <partition> is written as a file of bytes into the pack of that
# partition instead, and has no constant. The two files are regenerated only when a need's texts, its fonts, the
# rules, a list or the tool change, and rewritten only when they differ. The fonts include the faces that fontconfig
# and the rules found: the script names the files it took in a depfile, which CMake 3.20 and later read. A face
# installed anew, or put into a directory the rules take faces from, is not seen until one of those files changes:
# touch the rules to make the fonts again. A project with no needs generates nothing and requires nothing of the
# host; one with needs builds font2c from its source on the host (FreeType) and finds faces with fontconfig. Paths
# are resolved from the CMakeLists that gives them. Beside the two files, fonts-used.txt lists every font the
# program uses, with what its file says of its license; a deny in the rules keeps a font out however it is asked
# for.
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

# the labels given to ROMFS of a need: one partition
function(_dgx_romfs_label call labels)
    list(LENGTH labels count)
    if(count EQUAL 0)
        message(FATAL_ERROR "${call}: ROMFS without a label")
    elseif(NOT count EQUAL 1)
        message(FATAL_ERROR "${call}: ROMFS takes one label, not: ${labels}")
    elseif(NOT labels MATCHES "^[A-Za-z0-9_.+-]+$")
        message(FATAL_ERROR "${call}: ROMFS '${labels}': a label of letters, digits and _ . + - only")
    endif()
endfunction()

# The partition of a font need with ROMFS, to be looked for when every pack is declared; need is what a message names.
function(_dgx_font_romfs partition need)
    _dgx_fonts_encode(need "${need}")
    set_property(GLOBAL APPEND PROPERTY DGX_FONT_ROMFS "${partition}|${need}")
endfunction()

# A font a component or the program needs: its name, the characters it must contain (TEXTS, LETTERS) and where it comes
# from. With ROMFS <partition> the font goes into the pack of that partition, which dgx_romfs_create_partition_image()
# declares, as fonts/<name>.dgxf, and not into the firmware: there is no dgx_font_<name>, and dgx_assets.h has the path
# as DGX_ROMFS_<name>.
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
    set(N_ROMFS "")
    set(unknown "")
    set(seen "")
    set(texts FALSE)
    set(romfs FALSE)
    set(i 1)
    while(i LESS ARGC)
        set(arg "${ARGV${i}}")
        if(arg STREQUAL "TEXTS")
            set(texts TRUE)
            set(romfs FALSE)
        elseif(arg STREQUAL "ROMFS")
            if(arg IN_LIST seen)
                message(FATAL_ERROR "dgx_font_need(${name}): ROMFS given twice")
            endif()
            list(APPEND seen "${arg}")
            set(texts FALSE)
            set(romfs TRUE)
        elseif(arg STREQUAL "MONO" OR arg IN_LIST one)
            # a keyword given twice would keep its last value in silence
            if(arg IN_LIST seen)
                message(FATAL_ERROR "dgx_font_need(${name}): ${arg} given twice")
            endif()
            list(APPEND seen "${arg}")
            set(texts FALSE)
            set(romfs FALSE)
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
        elseif(romfs)
            list(APPEND N_ROMFS "${arg}")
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
    if("ROMFS" IN_LIST seen)
        _dgx_romfs_label("dgx_font_need(${name})" "${N_ROMFS}")
        list(APPEND lines "romfs ${N_ROMFS}")
        _dgx_font_romfs("${N_ROMFS}" "${CMAKE_CURRENT_LIST_FILE}: dgx_font_need(${name})")
    endif()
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

# Every font of the firmware also as a file of bytes, <name>.dgxf, beside dgx_fonts.c, and dgx_fonts-files.txt there,
# a line "<name in C> <file>" for every name a font is taken by: for a program that reads fonts as bytes
# (dgx_font_file.h). The fonts font2c makes, every font of DGX and the fonts of C of the program; the last two are
# compiled on the host to be written. Declared once, by the program; without it no file of bytes is made but those of
# the needs with ROMFS, which go into their packs and are not embedded.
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
            set(need "${CMAKE_MATCH_1}")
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
        elseif(line MATCHES "^romfs([ \t]+(.*))?$")
            string(STRIP "${CMAKE_MATCH_2}" label)
            if(NOT record)
                message(FATAL_ERROR "${abs}:${number}: 'romfs' comes before any need")
            endif()
            _dgx_fonts_decode(label "${label}")
            _dgx_romfs_label("${abs}:${number}: ${need}" "${label}")
            string(APPEND record "\nromfs ${label}")
            _dgx_font_romfs("${label}" "${abs}:${number}: ${need}")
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
    get_property(romfs GLOBAL PROPERTY DGX_FONT_ROMFS)
    foreach(entry IN LISTS romfs)
        string(REGEX MATCH "^([^|]*)\\|(.*)$" _ "${entry}")
        set(partition "${CMAKE_MATCH_1}")
        _dgx_fonts_decode(need "${CMAKE_MATCH_2}")
        _dgx_romfs_declared("${partition}" "${need}")
    endforeach()
    # the files of packs of a build before, when no need goes into one now: the script, which removes them otherwise,
    # may not run again. The stamp of its rule goes with them, so that the rule runs when a need returns as it was and
    # the file of needs is not written anew
    if(NOT romfs AND EXISTS "${CMAKE_BINARY_DIR}/dgx_fonts/pack")
        file(REMOVE_RECURSE "${CMAKE_BINARY_DIR}/dgx_fonts/pack")
        file(REMOVE "${CMAKE_BINARY_DIR}/dgx_fonts/dgx_fonts.stamp")
    endif()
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
    # with the fonts as files, or with fonts of packs, their index too: written again whenever one of the files is, see
    # _dgx_assets_finish
    set(files_index "")
    if("files" IN_LIST board OR romfs)
        set(files_index "${out}/dgx_fonts-files.txt")
    endif()
    # The script writes its files only when they change, so that the library is not compiled again for nothing; the
    # output of the rule is a stamp it touches at every run, or the Makefile generators, which compare times, would run
    # the rule at every build after a change that left the files as they were
    set(stamp "${out}/dgx_fonts.stamp")
    add_custom_command(OUTPUT "${stamp}"
        BYPRODUCTS "${out}/dgx_fonts.c" "${out}/dgx_fonts.h" "${out}/fonts-used.txt" ${files_index}
        COMMAND ${python} "${tool}" build "${needs_file}" "${out}" --stamp "${stamp}" ${depfile_args}
        DEPENDS "${tool}" "${DGX_FONTS_COMPONENT_DIR}/tools/dgx_romfs.py" "${DGX_FONTS_COMPONENT_DIR}/font2c/font2c.c"
                "${DGX_FONTS_COMPONENT_DIR}/font2c/dgxf_write.h" "${DGX_FONTS_COMPONENT_DIR}/font2c/dgxf_font.h"
                "${needs_file}" ${inputs}
        ${depfile_option}
        COMMENT "DGX: the fonts of the program by its needs"
        VERBATIM)
    add_custom_target(dgx_fonts_made DEPENDS "${stamp}")
    if("files" IN_LIST board OR romfs)
        # every font file is embedded too, as dgx_asset_<its name>, by the rule of _dgx_assets_finish, and every font of
        # a pack is named in dgx_assets.h and put into the pack by _dgx_romfs_finish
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
# build/dgx_images/: <name>.dgxi of every need and dgx_images-files.txt, a line "<name> <file>" each, with the
# partition after them for a need with ROMFS. They are made
# again when a PNG, a need or the tool changes; a file of needs changed configures the project again. The pictures
# are read with dgx_image_file.h.
#
# Every file of a picture, every Tcl module of dgx_tcl_need(), and with dgx_fonts_files() every file of a font, is embedded by build/dgx_assets/dgx_assets.S
# as dgx_asset_<name>, its length dgx_asset_<name>_size, declared in dgx_assets.h: at an address divisible by 4, on any
# version of ESP-IDF, and in a section of its own, which the linker leaves out when the program does not name it. A
# font is named by its file, dgx_asset_TerminusTTFMedium12; two files of one name stop the build.
#
#     dgx_image_need(wifi PNG art/wifi.png BITS 1 ROMFS res)   # into the pack of the partition res
#     dgx_tcl_need(menu.tcl ROMFS res)
#
# With ROMFS <partition>, a word of a need of a picture or of a font, in a file of needs too (romfs <partition> in one
# of fonts), and of dgx_tcl_need(), the file is not embedded: it goes into the pack of that partition, which
# dgx_romfs_create_partition_image() declares, before or after the need, as pictures/<name>.dgxi, fonts/<name>.dgxf or
# tcl/<name>.dgxt. In place of dgx_asset_<name>, dgx_assets.h has that path as DGX_ROMFS_<name>, so that a program
# naming a need that is not there does not compile. Two needs of one name, a picture and a module say, cannot both go
# into packs, and a path that a file of the directory of the pack has stops the build.

# whether the pack of the partition of a need with ROMFS is declared; asked at the end of the configure step, when
# every dgx_romfs_create_partition_image() of the build is done
function(_dgx_romfs_declared partition need)
    get_property(partitions GLOBAL PROPERTY DGX_ROMFS_PARTITIONS)
    if(NOT partition IN_LIST partitions)
        message(FATAL_ERROR "${need}: ROMFS ${partition}: no dgx_romfs_create_partition_image(${partition}) declares that partition")
    endif()
endfunction()

function(dgx_image_need name)
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "dgx_image_need(${name}): the pictures made at build time need CMake 3.19 or later, and this is CMake ${CMAKE_VERSION}")
    endif()
    if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "dgx_image_need: the name of a need must be a C identifier, not '${name}'")
    endif()
    # a line of a file of needs, every word in double quotes, the paths of PNG made absolute; FROM tells the tool
    # where the need was given, for its errors
    set(keywords PNG JPEG SVG GIF SIZE SCALE BITS INDEXED PIXELS MASK REDUCE DITHER INK ALPHA BACKGROUND ORIGIN DELAY LOOPS ROMFS)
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
# (the builder of DGX-UI) or by hand; dgx_images.py build reads the same file on the host.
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
        elseif(d MATCHES "^romfs ([^ ]+) ([^ ]+) (.+)$")
            set(partition "${CMAKE_MATCH_1}")
            set(name "${CMAKE_MATCH_2}")
            set(need "${CMAKE_MATCH_3}")
            # a line of a file of needs does not name the need by itself, as "dgx_image_need(<name>)" does
            if(need MATCHES ":[0-9]+$")
                string(APPEND need ": ${name}")
            endif()
            _dgx_romfs_declared("${partition}" "${need}")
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
        DEPENDS "${tool}" "${DGX_FONTS_COMPONENT_DIR}/tools/dgx_romfs.py" "${needs}" ${pngs} ${files}
        COMMENT "DGX: the pictures of the program by its needs"
        VERBATIM)
    add_custom_target(dgx_images_made DEPENDS ${outputs})
    set_property(GLOBAL PROPERTY DGX_ASSETS_IMAGES "${out}/dgx_images-files.txt")
    set_property(GLOBAL PROPERTY DGX_ASSETS_IMAGES_MADE ${outputs})
    list(LENGTH made count)
    message(STATUS "DGX images: ${count} need(s), made into ${out}; dgx_assets.h names them")
endfunction()

# The rule that embeds the files of the pictures, of the fonts and of the Tcl modules, created after the rules that make them.
function(_dgx_assets_finish)
    get_property(images GLOBAL PROPERTY DGX_ASSETS_IMAGES)
    get_property(fonts GLOBAL PROPERTY DGX_ASSETS_FONTS)
    get_property(modules GLOBAL PROPERTY DGX_ASSETS_MODULES)
    if(NOT images AND NOT fonts AND NOT modules)
        return()
    endif()
    get_property(images_made GLOBAL PROPERTY DGX_ASSETS_IMAGES_MADE)
    get_property(fonts_made GLOBAL PROPERTY DGX_ASSETS_FONTS_MADE)
    get_property(modules_made GLOBAL PROPERTY DGX_ASSETS_MODULES_MADE)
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
    if(modules)
        list(APPEND lists --modules "${modules}")
    endif()
    idf_build_get_property(python PYTHON)
    add_custom_command(OUTPUT "${out}/dgx_assets.S" "${out}/dgx_assets.h"
        COMMAND ${python} "${tool}" assets "${out}" ${lists}
        DEPENDS "${tool}" "${DGX_FONTS_COMPONENT_DIR}/tools/dgx_romfs.py" ${images_made} ${fonts_made} ${modules_made}
        COMMENT "DGX: the files of the pictures, the fonts and the Tcl modules embedded"
        VERBATIM)
    add_custom_target(dgx_assets_made DEPENDS "${out}/dgx_assets.S" "${out}/dgx_assets.h")
    # after the targets that make those files: a Makefile generator copies into a target the rule of every file it takes
    # that no target before it has, and make -j would run the copies at once
    if(images)
        add_dependencies(dgx_assets_made dgx_images_made)
    endif()
    if(fonts)
        add_dependencies(dgx_assets_made dgx_fonts_made)
    endif()
    if(modules)
        add_dependencies(dgx_assets_made dgx_tcl_made)
    endif()
    idf_component_get_property(lib ${DGX_FONTS_COMPONENT_NAME} COMPONENT_LIB)
    set_source_files_properties("${out}/dgx_assets.S" "${out}/dgx_assets.h" TARGET_DIRECTORY ${lib} PROPERTIES GENERATED TRUE)
    # the files .incbin takes are no dependency CMake sees in the assembly; its text names a digest of each, so it
    # changes, and is assembled again, when one of them does
    target_sources(${lib} PRIVATE "${out}/dgx_assets.S")
    target_include_directories(${lib} PUBLIC "${out}")
    add_dependencies(${lib} dgx_assets_made)
endfunction()

# ---- DGX: the Tcl scripts a project needs, compiled with the firmware ----
#
#     dgx_tcl_need(lamp.tcl menu.tcl)                     # one module of both files, embedded as dgx_asset_lamp
#     dgx_tcl_need(menu.tcl lamp.tcl NAME lamp)           # menu.tcl runs first, and the module is dgx_asset_lamp all the same
#     dgx_tcl_need(blink.tcl)                             # a library of procedures, dgx_asset_blink
#     dgx_tcl_need(lamp.tcl LIBRARIES blink)              # a module that calls the procedures of the library blink
#     dgx_tcl_need(guard.tcl CONSTANTS level1.tcmd)       # with the constants and the members of enums of level1.tcmd
#     dgx_tcl_need(menu.tcl KEEP lsort pressed)           # the commands the files may call by a name made when they run
#     dgx_tcl_need(console.tcl KEEP ALL)                  # every command, for scripts that come while the program runs
#     dgx_tcl_need(menu.tcl LIBRARIES blink ROMFS res)    # into the pack of the partition res, not into the firmware
#
#     dgx_tcl_commands(adc.tcmd)                          # the commands in C of a file of descriptions, added by dgx_tcl_init()
#     dgx_tcl_commands(gpio.tcmd INIT dgx_tcl_gpio_init)  # added by a function of the component, which sets up what they need
#     dgx_tcl_commands(adc.tcmd MANUAL)                   # added by the program, dgx_tcl_add_commands() with a ctx of its own
#     dgx_tcl_commands(adc.tcmd OLD 1.0/adc.tcmd)         # and modules compiled with the descriptions of an earlier version run too
#
# A need is declared in the CMakeLists of the program, a file of descriptions in that of the component whose functions
# its commands call, both after idf_component_register(), with DGX_ENABLE_TCL on. Paths are resolved from the
# CMakeLists that gives them.
#
# The files of a need are compiled together into one module, named by the first file, with the descriptions of every
# dgx_tcl_commands() of the build: a call of a command in C is checked and laid out by its description. The files of
# descriptions share their enums of numbers and their constants, whatever the order they are declared in. LIBRARIES
# names needs whose modules the module calls the procedures of, in the order the program loads them (dgx_tclc -m).
# CONSTANTS names files of descriptions of lines const and enum only, whose constants and members every file of the module
# sees; they are read after those of the sets, which declare the enums. Each makes build/dgx_tcl/constants/<name>_tcl.h,
# the same constants as macros of C, for the component that declares the need. An error in a script stops the build with its file and line. Every module is embedded by build/dgx_assets/dgx_assets.S
# as dgx_asset_<name>, its length dgx_asset_<name>_size, declared in dgx_assets.h, as the pictures and the fonts are;
# with ROMFS <partition> it goes into that pack instead, as tcl/<name>.dgxt, DGX_ROMFS_<name> (see the part of the
# pictures above). The firmware keeps the commands it calls all the same, and a library may be in the firmware and its
# user in a pack, or the other way round: the program loads them in the order of the LIBRARIES.
# With DGX_TCL_RELEASE the modules leave out their tables of lines, an error naming places in the module instead, and
# the build writes the tables beside each module, build/dgx_tcl/<name>.lines, for dgx_tclc -w to turn such an error
# back into lines. The modules never keep the text of their scripts (dgx_tclc -g).
# Beside each module, of a pack too, the build writes the list of its procedures, classes, methods and declarations,
# build/dgx_tcl/<name>.procs (dgx_tclc -p). A rule of the program that reads it depends on the file and on the target
# dgx_tcl_modules_made, which makes the modules.
#
# From each file of descriptions the build makes <name>_tcl.h and <name>_tcl.c in build/dgx_tcl/<component>/, the
# header of the functions of its commands and their table, compiled with the component that declares it. With needs,
# the firmware keeps only the commands the modules of the build call: the table of a set holds only those, and the
# commands of the core are those of a table made in the component of the first need, build/dgx_tcl/dgx_tcl_build.c,
# so the linker leaves the functions of the others out. A command that a script names only when it runs ($cmd, a
# callback or a script made at run time) is not known at build time: the build warns of such a call, and KEEP names
# the commands it may reach, a command of the core or in C (a command with subcommands: all of them), or ALL; naming
# the procedures it calls tells that it needs nothing more, and a name that is none of them stops the build. With
# DGX_TCL_RELEASE a module keeps the names of only the procedures a name reaches while the scripts run: KEEP also
# names those the program finds by their names, dgx_tcl_proc_find(); a library keeps all of its own. The
# subcommands of a class of instances the modules call are kept as the commands are: KEEP names one as "label
# configure", and a class whole by its name, label, which keeps the command label with all its subcommands too. A
# module from elsewhere that calls a command left out is refused when it is loaded, with the name of the command. With
# the compiler on the chip, DGX_TCL_COMPILER, the firmware keeps every command of the core, as a text compiled there
# may call any of them; the commands in C a text that comes then may call are those kept, and KEEP names more.
# dgx_tcl_init() adds every set of the table that has a command kept: by the function INIT names, dgx_tcl_status_t
# function(dgx_tcl_t *tcl), called by every dgx_tcl_init() of the program, or else with no ctx; MANUAL leaves the set
# to the program. Without needs every command is kept, and the program adds the sets itself.
#
# The compiler, dgx_tclc, is built from the sources of DGX into build/dgx_tcl/ by a C compiler of the computer (cc,
# or the one CC names); a module is compiled again when one of its files, a file of descriptions or a library
# changes, and a file made is written only when what it holds changes.

function(_dgx_tcl_absolute out path)
    get_filename_component(abs "${path}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_LIST_DIR}")
    set(${out} "${abs}" PARENT_SCOPE)
endfunction()

# Scripts the program needs, compiled into one module: the files, then NAME, LIBRARIES, CONSTANTS, KEEP and ROMFS.
function(dgx_tcl_need)
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "dgx_tcl_need(${ARGV0}): the scripts compiled at build time need CMake 3.19 or later, and this is CMake ${CMAKE_VERSION}")
    endif()
    if(NOT CONFIG_DGX_ENABLE_TCL)
        message(FATAL_ERROR "dgx_tcl_need(${ARGV0}): the Tcl interpreter is off; turn on DGX_ENABLE_TCL in the menu of DGX")
    endif()
    if(NOT COMPONENT_LIB)
        message(FATAL_ERROR "dgx_tcl_need(${ARGV0}): declared before idf_component_register(); it comes after it")
    endif()
    set(files "")
    set(libraries "")
    set(constants "")
    set(keep "")
    set(keep_given FALSE)
    set(romfs "")
    set(romfs_given FALSE)
    set(names "")
    set(name_given FALSE)
    set(into files)
    foreach(word IN LISTS ARGN)
        if(word STREQUAL "LIBRARIES")
            set(into libraries)
        elseif(word STREQUAL "CONSTANTS")
            set(into constants)
        elseif(word STREQUAL "KEEP")
            set(into keep)
            set(keep_given TRUE)
        elseif(word STREQUAL "ROMFS")
            if(romfs_given)
                message(FATAL_ERROR "dgx_tcl_need(${ARGV0}): ROMFS given twice")
            endif()
            set(into romfs)
            set(romfs_given TRUE)
        elseif(word STREQUAL "NAME")
            set(into names)
            set(name_given TRUE)
        elseif(into STREQUAL "files" OR into STREQUAL "constants")
            _dgx_tcl_absolute(abs "${word}")
            if(NOT EXISTS "${abs}")
                message(FATAL_ERROR "dgx_tcl_need: ${abs} does not exist")
            endif()
            list(APPEND ${into} "${abs}")
        else()
            list(APPEND ${into} "${word}")
        endif()
    endforeach()
    if(NOT files)
        message(FATAL_ERROR "dgx_tcl_need(): no file of a script")
    endif()
    if(keep_given AND NOT keep)
        message(FATAL_ERROR "dgx_tcl_need(${ARGV0}): KEEP without the commands the files may call by names made when they run")
    endif()
    if(romfs_given)
        _dgx_romfs_label("dgx_tcl_need(${ARGV0})" "${romfs}")
    endif()
    if(name_given)
        list(LENGTH names count)
        if(NOT count EQUAL 1)
            message(FATAL_ERROR "dgx_tcl_need(${ARGV0}): NAME takes one name")
        endif()
        set(name "${names}")
        if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
            message(FATAL_ERROR "dgx_tcl_need(${ARGV0}): NAME ${name}: dgx_asset_${name} is no name in C")
        endif()
    else()
        list(GET files 0 first)
        get_filename_component(name "${first}" NAME_WE)
        if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
            message(FATAL_ERROR "dgx_tcl_need: the module is named by its first file, ${first}, and dgx_asset_${name} is no name in C")
        endif()
    endif()
    get_property(needs GLOBAL PROPERTY DGX_TCL_NEEDS)
    if(name IN_LIST needs)
        get_property(other GLOBAL PROPERTY DGX_TCL_NEED_${name}_FROM)
        message(FATAL_ERROR "dgx_tcl_need: two modules named ${name}, of ${CMAKE_CURRENT_LIST_FILE} and of ${other}")
    endif()
    set_property(GLOBAL APPEND PROPERTY DGX_TCL_NEEDS "${name}")
    set_property(GLOBAL PROPERTY DGX_TCL_NEED_${name}_FILES "${files}")
    set_property(GLOBAL PROPERTY DGX_TCL_NEED_${name}_LIBRARIES "${libraries}")
    set_property(GLOBAL PROPERTY DGX_TCL_NEED_${name}_CONSTANTS "${constants}")
    set_property(GLOBAL PROPERTY DGX_TCL_NEED_${name}_KEEP "${keep}")
    set_property(GLOBAL PROPERTY DGX_TCL_NEED_${name}_ROMFS "${romfs}")
    set_property(GLOBAL PROPERTY DGX_TCL_NEED_${name}_FROM "${CMAKE_CURRENT_LIST_FILE}")
    set_property(GLOBAL PROPERTY DGX_TCL_NEED_${name}_LIB "${COMPONENT_LIB}")
    # the table of the commands kept goes into the component of the first need
    get_property(holder GLOBAL PROPERTY DGX_TCL_HOLDER)
    if(NOT holder)
        set_property(GLOBAL PROPERTY DGX_TCL_HOLDER "${COMPONENT_LIB}")
    endif()
endfunction()

# A file of descriptions of commands in C of a component, made into its C files: then INIT function or MANUAL.
function(dgx_tcl_commands path)
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "dgx_tcl_commands(${path}): the commands made at build time need CMake 3.19 or later, and this is CMake ${CMAKE_VERSION}")
    endif()
    if(NOT CONFIG_DGX_ENABLE_TCL)
        message(FATAL_ERROR "dgx_tcl_commands(${path}): the Tcl interpreter is off; turn on DGX_ENABLE_TCL in the menu of DGX")
    endif()
    if(NOT COMPONENT_LIB)
        message(FATAL_ERROR "dgx_tcl_commands(${path}): declared before idf_component_register(); it comes after it")
    endif()
    cmake_parse_arguments(PARSE_ARGV 1 C "MANUAL" "INIT" "OLD")
    if(C_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "dgx_tcl_commands(${path}): unknown words ${C_UNPARSED_ARGUMENTS}; expected INIT <function>, MANUAL or OLD <file>...")
    endif()
    set(olds "")
    foreach(old IN LISTS C_OLD)
        _dgx_tcl_absolute(old_abs "${old}")
        if(NOT EXISTS "${old_abs}")
            message(FATAL_ERROR "dgx_tcl_commands(${path}): OLD ${old_abs} does not exist")
        endif()
        list(APPEND olds "${old_abs}")
    endforeach()
    if(C_MANUAL AND C_INIT)
        message(FATAL_ERROR "dgx_tcl_commands(${path}): INIT and MANUAL together; a set is added by its function or by the program")
    endif()
    if(DEFINED C_INIT AND NOT C_INIT MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "dgx_tcl_commands(${path}): INIT takes the name of a function in C, not '${C_INIT}'")
    endif()
    _dgx_tcl_absolute(abs "${path}")
    if(NOT EXISTS "${abs}")
        message(FATAL_ERROR "dgx_tcl_commands: ${abs} does not exist")
    endif()
    get_property(all GLOBAL PROPERTY DGX_TCL_COMMANDS)
    if(abs IN_LIST all)
        message(FATAL_ERROR "dgx_tcl_commands: ${abs} declared twice")
    endif()
    get_filename_component(stem "${abs}" NAME_WE)
    foreach(other IN LISTS all)
        get_property(other_lib GLOBAL PROPERTY DGX_TCL_COMMANDS_${other}_LIB)
        get_filename_component(other_stem "${other}" NAME_WE)
        if(other_lib STREQUAL COMPONENT_LIB AND other_stem STREQUAL stem)
            message(FATAL_ERROR "dgx_tcl_commands: ${abs} and ${other} would both make ${stem}_tcl.c in one component")
        endif()
    endforeach()
    set_property(GLOBAL APPEND PROPERTY DGX_TCL_COMMANDS "${abs}")
    set_property(GLOBAL PROPERTY DGX_TCL_COMMANDS_${abs}_LIB "${COMPONENT_LIB}")
    set_property(GLOBAL PROPERTY DGX_TCL_COMMANDS_${abs}_COMPONENT "${COMPONENT_NAME}")
    set_property(GLOBAL PROPERTY DGX_TCL_COMMANDS_${abs}_INIT "${C_INIT}")
    set_property(GLOBAL PROPERTY DGX_TCL_COMMANDS_${abs}_MANUAL "${C_MANUAL}")
    set_property(GLOBAL PROPERTY DGX_TCL_COMMANDS_${abs}_OLD "${olds}")
endfunction()

# The rules of the scripts and of the descriptions, created at the end of the configure step.
function(_dgx_tcl_finish)
    get_property(needs GLOBAL PROPERTY DGX_TCL_NEEDS)
    get_property(described GLOBAL PROPERTY DGX_TCL_COMMANDS)
    idf_component_get_property(dgx_lib ${DGX_FONTS_COMPONENT_NAME} COMPONENT_LIB)
    set(dgx "${DGX_FONTS_COMPONENT_DIR}")
    if(NOT needs)
        # every command kept, and no set added by dgx_tcl_init(): src/tcl/dgx_tcl_build.h
        if(CONFIG_DGX_ENABLE_TCL)
            target_sources(${dgx_lib} PRIVATE "${dgx}/src/tcl/build_all.c")
        endif()
        if(NOT described)
            return()
        endif()
    endif()
    set(out "${CMAKE_BINARY_DIR}/dgx_tcl")
    file(MAKE_DIRECTORY "${out}")

    # the compiler, for the computer, from the sources of the interpreter but the queue of FreeRTOS and the commands gpio
    idf_build_get_property(python PYTHON)
    set(tclc "${out}/dgx_tclc${CMAKE_HOST_EXECUTABLE_SUFFIX}")
    set(builder "${dgx}/tools/dgx_tclc_build.py")
    file(GLOB sources CONFIGURE_DEPENDS "${dgx}/src/tcl/*.c" "${dgx}/src/tcl/*.h")
    add_custom_command(OUTPUT "${tclc}"
        COMMAND ${python} "${builder}" "${dgx}" "${tclc}"
        DEPENDS "${builder}" "${dgx}/tools/dgx_tclc.c" "${dgx}/include/dgx_tcl.h" ${sources}
        COMMENT "DGX: the compiler of Tcl scripts, dgx_tclc, built for the computer"
        VERBATIM)
    # A Makefile generator copies into a target the rule of every file it takes that no target before it has, and
    # make -j runs the copies at once: every target whose rules take a file made here comes after the one that makes it
    add_custom_target(dgx_tclc_made DEPENDS "${tclc}")

    # every file of descriptions, given to each module and to each made file
    set(cargs "")
    foreach(file IN LISTS described)
        list(APPEND cargs -c "${file}")
    endforeach()
    # what the modules call, and the commands kept
    set(used "")
    set(kargs "")
    set(modules "")
    set(index "")
    foreach(name IN LISTS needs)
        get_property(keep GLOBAL PROPERTY DGX_TCL_NEED_${name}_KEEP)
        foreach(k IN LISTS keep)
            list(APPEND kargs -k "${k}")
        endforeach()
    endforeach()
    # with the compiler on the chip a text that comes later may call any command of the core
    if(CONFIG_DGX_TCL_COMPILER)
        list(APPEND kargs -k CORE)
    endif()
    # the needs others name among their LIBRARIES, whose procedures keep their names for those to call
    set(library_needs "")
    foreach(name IN LISTS needs)
        get_property(libraries GLOBAL PROPERTY DGX_TCL_NEED_${name}_LIBRARIES)
        list(APPEND library_needs ${libraries})
    endforeach()
    foreach(name IN LISTS needs)
        get_property(files GLOBAL PROPERTY DGX_TCL_NEED_${name}_FILES)
        get_property(libraries GLOBAL PROPERTY DGX_TCL_NEED_${name}_LIBRARIES)
        get_property(constants GLOBAL PROPERTY DGX_TCL_NEED_${name}_CONSTANTS)
        get_property(keep GLOBAL PROPERTY DGX_TCL_NEED_${name}_KEEP)
        get_property(from GLOBAL PROPERTY DGX_TCL_NEED_${name}_FROM)
        set(margs "")
        set(mdeps "")
        foreach(library IN LISTS libraries)
            if(NOT library IN_LIST needs)
                message(FATAL_ERROR "${from}: dgx_tcl_need(${name}): LIBRARIES ${library} is no need of the project; a library is a need of its own")
            endif()
            if(library STREQUAL name)
                message(FATAL_ERROR "${from}: dgx_tcl_need(${name}) names itself among its LIBRARIES")
            endif()
            # a library compiled after the module that names it would make a loop of needs
            set(seen "${name}")
            set(next "${library}")
            while(next)
                list(POP_FRONT next n)
                if(n IN_LIST seen)
                    message(FATAL_ERROR "${from}: dgx_tcl_need(${name}): the LIBRARIES of the needs go round to ${n}")
                endif()
                list(APPEND seen "${n}")
                get_property(more GLOBAL PROPERTY DGX_TCL_NEED_${n}_LIBRARIES)
                list(APPEND next ${more})
            endwhile()
            list(APPEND margs -m "${out}/${library}.dgxt")
            list(APPEND mdeps "${out}/${library}.dgxt")
        endforeach()
        set(own "")
        foreach(k IN LISTS keep)
            list(APPEND own -k "${k}")
        endforeach()
        # every procedure keeps its name in a library, and where a text compiled on the chip may call it
        if(name IN_LIST library_needs OR CONFIG_DGX_TCL_COMPILER)
            list(APPEND own -L)
        endif()
        # the constants and the members of enums of the module, after the descriptions of the sets that declare the enums
        foreach(file IN LISTS constants)
            list(APPEND own -c "${file}")
        endforeach()
        # the scripts by their paths in the project, as the module keeps them for its errors, so that no path of the
        # machine that built it goes into the flash; a script outside the project keeps its whole path
        set(names "")
        foreach(file IN LISTS files)
            file(RELATIVE_PATH rel "${CMAKE_SOURCE_DIR}" "${file}")
            if(rel MATCHES "^\\.\\./")
                set(rel "${file}")
            endif()
            list(APPEND names "${rel}")
        endforeach()
        # what _dgx_romfs_kit() compiles a library of a kit with
        set_property(GLOBAL PROPERTY DGX_TCL_NEED_${name}_ARGUMENTS ${cargs} ${margs} ${own})
        # a release build leaves the tables of lines out of the module, and writes them beside it for dgx_tclc -w
        set(lines "")
        set(lines_out "")
        if(CONFIG_DGX_TCL_RELEASE)
            set(lines -l "${out}/${name}.lines")
            set(lines_out "${out}/${name}.lines")
        endif()
        add_custom_command(OUTPUT "${out}/${name}.dgxt" "${out}/${name}.used" "${out}/${name}.procs" ${lines_out}
            COMMAND "${tclc}" ${cargs} ${margs} ${own} -u "${out}/${name}.used" -p "${out}/${name}.procs" ${lines} -o "${out}/${name}.dgxt" ${names}
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            DEPENDS "${tclc}" ${files} ${constants} ${described} ${mdeps}
            COMMENT "DGX: the Tcl module ${name}"
            VERBATIM)
        list(APPEND used -u "${out}/${name}.used")
        list(APPEND modules "${out}/${name}.dgxt" "${out}/${name}.used" "${out}/${name}.procs")
        get_property(romfs GLOBAL PROPERTY DGX_TCL_NEED_${name}_ROMFS)
        set(packed "")
        if(NOT romfs STREQUAL "")
            _dgx_romfs_declared("${romfs}" "${from}: dgx_tcl_need(${name})")
            set(packed " ${romfs}")
        endif()
        string(APPEND index "${name} ${name}.dgxt${packed}\n")
    endforeach()
    set(uses "")
    foreach(name IN LISTS needs)
        list(APPEND uses "${out}/${name}.used")
    endforeach()

    # the header of each file of constants, its constants and the members it gives as macros for the C of the
    # component whose need names it, read after the descriptions and the files of constants before it in the need
    set(cdir "${out}/constants")
    foreach(name IN LISTS needs)
        get_property(constants GLOBAL PROPERTY DGX_TCL_NEED_${name}_CONSTANTS)
        get_property(lib GLOBAL PROPERTY DGX_TCL_NEED_${name}_LIB)
        get_property(from GLOBAL PROPERTY DGX_TCL_NEED_${name}_FROM)
        set(before "")
        set(before_files "")
        foreach(file IN LISTS constants)
            get_filename_component(stem "${file}" NAME_WE)
            get_property(made_from GLOBAL PROPERTY DGX_TCL_CONSTANTS_${stem}_FILE)
            if(NOT made_from)
                foreach(other IN LISTS described)
                    get_filename_component(other_stem "${other}" NAME_WE)
                    if(other_stem STREQUAL stem)
                        message(FATAL_ERROR "${from}: dgx_tcl_need(${name}): CONSTANTS ${file} and the description ${other} would both make ${stem}_tcl.h")
                    endif()
                endforeach()
                set_property(GLOBAL PROPERTY DGX_TCL_CONSTANTS_${stem}_FILE "${file}")
                file(MAKE_DIRECTORY "${cdir}")
                add_custom_command(OUTPUT "${cdir}/${stem}_tcl.h"
                    COMMAND "${tclc}" -H "${file}" ${cargs} ${before} -o "${cdir}/${stem}_tcl"
                    DEPENDS "${tclc}" ${described} ${before_files} "${file}"
                    COMMENT "DGX: the constants in C of ${stem}.tcmd"
                    VERBATIM)
                add_custom_target(dgx_tcl_constants_${stem}_made DEPENDS "${cdir}/${stem}_tcl.h")
                add_dependencies(dgx_tcl_constants_${stem}_made dgx_tclc_made)
            elseif(NOT made_from STREQUAL file)
                message(FATAL_ERROR "${from}: dgx_tcl_need(${name}): CONSTANTS ${file} and ${made_from} would both make ${stem}_tcl.h")
            endif()
            target_include_directories(${lib} PUBLIC "${cdir}")
            add_dependencies(${lib} dgx_tcl_constants_${stem}_made)
            list(APPEND before -c "${file}")
            list(APPEND before_files "${file}")
        endforeach()
    endforeach()

    if(needs)
        add_custom_target(dgx_tcl_modules_made DEPENDS ${modules})
        add_dependencies(dgx_tcl_modules_made dgx_tclc_made)
    endif()

    # Modules built apart from the program may be compiled with the old descriptions of the commands: a program that
    # keeps commands by name, whose modules lie in a pack, or without a need takes such; one whose modules are all
    # embedded has them all compiled with the descriptions now
    set(apart FALSE)
    if(NOT needs)
        set(apart TRUE)
    endif()
    foreach(name IN LISTS needs)
        get_property(keep GLOBAL PROPERTY DGX_TCL_NEED_${name}_KEEP)
        get_property(romfs GLOBAL PROPERTY DGX_TCL_NEED_${name}_ROMFS)
        if(NOT "${keep}${romfs}" STREQUAL "")
            set(apart TRUE)
        endif()
    endforeach()

    # the C files of each file of descriptions, compiled with its component
    set(made ${modules})
    set(targs "")
    foreach(file IN LISTS described)
        get_property(lib GLOBAL PROPERTY DGX_TCL_COMMANDS_${file}_LIB)
        get_property(component GLOBAL PROPERTY DGX_TCL_COMMANDS_${file}_COMPONENT)
        get_property(init GLOBAL PROPERTY DGX_TCL_COMMANDS_${file}_INIT)
        get_property(manual GLOBAL PROPERTY DGX_TCL_COMMANDS_${file}_MANUAL)
        get_property(olds GLOBAL PROPERTY DGX_TCL_COMMANDS_${file}_OLD)
        set(oargs "")
        if(apart)
            foreach(old IN LISTS olds)
                list(APPEND oargs -O "${old}")
            endforeach()
        else()
            set(olds "")
        endif()
        get_filename_component(stem "${file}" NAME_WE)
        set(dir "${out}/${component}")
        file(MAKE_DIRECTORY "${dir}")
        set(others "")
        foreach(other IN LISTS described)
            if(NOT other STREQUAL file)
                list(APPEND others -c "${other}")
            endif()
        endforeach()
        add_custom_command(OUTPUT "${dir}/${stem}_tcl.c" "${dir}/${stem}_tcl.h"
            COMMAND "${tclc}" -H "${file}" ${oargs} ${others} ${used} ${kargs} -o "${dir}/${stem}_tcl"
            DEPENDS "${tclc}" ${described} ${olds} ${uses}
            COMMENT "DGX: the commands in C of ${stem}.tcmd"
            VERBATIM)
        add_custom_target(dgx_tcl_${component}_${stem}_made DEPENDS "${dir}/${stem}_tcl.c" "${dir}/${stem}_tcl.h")
        add_dependencies(dgx_tcl_${component}_${stem}_made dgx_tclc_made)
        if(needs)
            add_dependencies(dgx_tcl_${component}_${stem}_made dgx_tcl_modules_made)
        endif()
        set_source_files_properties("${dir}/${stem}_tcl.c" "${dir}/${stem}_tcl.h" TARGET_DIRECTORY ${lib} PROPERTIES GENERATED TRUE)
        target_sources(${lib} PRIVATE "${dir}/${stem}_tcl.c")
        target_include_directories(${lib} PUBLIC "${dir}")
        add_dependencies(${lib} dgx_tcl_${component}_${stem}_made)
        list(APPEND targs -c "${file}")
        if(init)
            list(APPEND targs -i "${init}")
        elseif(manual)
            list(APPEND targs -n)
        endif()
    endforeach()

    if(needs)
        # the commands kept, and the sets dgx_tcl_init() adds, in the component of the first need
        get_property(holder GLOBAL PROPERTY DGX_TCL_HOLDER)
        set(table "${out}/dgx_tcl_build.c")
        add_custom_command(OUTPUT "${table}"
            COMMAND "${tclc}" -T "${table}" ${targs} ${used} ${kargs}
            DEPENDS "${tclc}" ${described} ${uses}
            COMMENT "DGX: the commands of Tcl the modules call"
            VERBATIM)
        list(APPEND made "${table}")
        set_source_files_properties("${table}" TARGET_DIRECTORY ${holder} PROPERTIES GENERATED TRUE
            INCLUDE_DIRECTORIES "${dgx}/src/tcl;${dgx}/include")
        target_sources(${holder} PRIVATE "${table}")
        # the table is linked whatever the order of the libraries: DGX takes it, and nothing of the component names it
        idf_build_get_property(target IDF_TARGET)
        if(target STREQUAL "linux" AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
            target_link_libraries(${holder} INTERFACE "-Wl,-u,_dgxt_build")
        else()
            target_link_libraries(${holder} INTERFACE "-u dgxt_build")
        endif()
        # the modules, embedded as dgx_asset_<name> by the rule of _dgx_assets_finish
        set(list "${out}/dgx_tcl-files.txt")
        set(old "")
        if(EXISTS "${list}")
            file(READ "${list}" old)
        endif()
        if(NOT old STREQUAL index)
            file(WRITE "${list}" "${index}")
        endif()
        set_property(GLOBAL PROPERTY DGX_ASSETS_MODULES "${list}")
        # the list is written here, at configure time, and says which modules are embedded: a change of it alone
        # makes dgx_assets.S and .h again
        set_property(GLOBAL PROPERTY DGX_ASSETS_MODULES_MADE ${modules} "${list}")
    endif()
    if(needs)
        add_custom_target(dgx_tcl_made DEPENDS ${made})
        add_dependencies(dgx_tcl_made dgx_tcl_modules_made)
        add_dependencies(${holder} dgx_tcl_made)
    endif()
    list(LENGTH needs count)
    list(LENGTH described ndescribed)
    message(STATUS "DGX Tcl: ${count} module(s) and ${ndescribed} file(s) of descriptions, made into ${out}")
endfunction()

# ---- DGX: a pack of files in a partition of the flash, include/dgx_romfs.h ----
#
#     dgx_romfs_create_partition_image(res res/ FLASH_IN_PROJECT)          # res/ as the pack of the partition res
#     dgx_romfs_create_partition_image(res res/ VERSION "1.4" ALIGN 64)    # with a version, the data of files at 64 bytes
#     dgx_romfs_create_partition_image(res res/ PROGRAM panel43 2)         # made for the program panel43, of number 2 or more
#     dgx_romfs_create_partition_image(res FLASH_IN_PROJECT VOLUME empty)  # no directory: a pack of no files
#     dgx_romfs_create_partition_image(res pack/files PROGRAM panel43 2 KIT pack)  # and idf.py res-kit, see below
#
#     dgx_romfs_create_partition_image(<partition> [<dir>] [FLASH_IN_PROJECT] [VOLUME <name>] [VERSION <v>]
#                                      [PROGRAM <name> <number>] [ALIGN <n>] [KIT <dir>])
#
# As spiffs_create_partition_image() of ESP-IDF, declared in the CMakeLists of the program or of a component, once for
# a partition; in a component the call comes after idf_component_register(). The partition is one of type data in the
# partition table, any subtype: "res, data, undefined, , 1M". The directory is resolved from the CMakeLists that gives
# it. VOLUME is the name of the volume, the label of the partition if not given; VERSION the version of the pack, none
# if not given; neither may be empty. PROGRAM is the program the pack is made for, dgx_romfs_program(): a name of
# letters, digits and _ . + -, up to 31, and a number from 0 to 4294967295; none if not given. ALIGN is the alignment of
# the data of every file, a power of two from 16 to 4096, 16 if not given. The files of the needs with ROMFS <partition>
# go into the pack beside those of the directory.
#
# Every build packs the directory and those files by tools/dgx_romfs.py into build/dgx_romfs/<partition>.romfs, which
# is written again only when it differs, and stops if the pack is larger than the partition or the table has no data
# partition of that label. idf.py <partition>-flash writes that partition alone; with FLASH_IN_PROJECT idf.py flash
# writes it too. The linux target of ESP-IDF has no partition table and no flash: the pack is made in the same place,
# and the program finds it with DGX_ROMFS_DIR naming build/dgx_romfs/. The program opens the pack with
# dgx_romfs_open_partition().
#
# With KIT idf.py <partition>-kit makes build/dgx_romfs/<name>-<number>-kit.zip of PROGRAM, with which packs for the
# program are made without ESP-IDF, by tools/dgx_kit.py. The directory of KIT is the sources of the pack: main.tcl, any
# other scripts beside it, images.needs, fonts.needs and files/. The build of the program makes its pack of the same,
#
#     dgx_image_needs_file(pack/images.needs)
#     dgx_font_needs_file(pack/fonts.needs)
#     dgx_tcl_need(pack/main.tcl KEEP ALL ROMFS res)
#
# and the configure stops when a kit would make another module: the pack has one, main, of the scripts of the directory
# in the order of their names, main.tcl the last of them, dgx_tcl_need(pack/clock.tcl pack/main.tcl NAME main ...). One
# need of the project has KEEP ALL, for a new script may call any command. The linux target of ESP-IDF makes no kit.

function(dgx_romfs_create_partition_image partition)
    set(call "dgx_romfs_create_partition_image(${partition})")
    if(DGX_FONTS_TOO_OLD)
        message(FATAL_ERROR "${call}: the packs made at build time need CMake 3.19 or later, and this is CMake ${CMAKE_VERSION}")
    endif()
    # the label names a target and a file
    if(NOT partition MATCHES "^[A-Za-z0-9_.+-]+$")
        message(FATAL_ERROR "${call}: a label of letters, digits and _ . + - only")
    endif()
    # read here, as dgx_font_need() reads its own: a keyword with one value takes the next argument as it is
    set(one VOLUME VERSION ALIGN KIT)
    set(flash FALSE)
    set(volume "${partition}")
    set(align 16)
    set(seen "")
    set(unknown "")
    set(i 1)
    # the directory, if any, is the argument after the partition
    if(ARGC GREATER 1 AND NOT "${ARGV1}" STREQUAL "FLASH_IN_PROJECT" AND NOT "${ARGV1}" STREQUAL "PROGRAM" AND NOT "${ARGV1}" IN_LIST one)
        set(i 2)
        _dgx_font_absolute(dir "${ARGV1}")
        # an empty name would resolve to the directory of the CMakeLists
        if("${ARGV1}" STREQUAL "" OR NOT IS_DIRECTORY "${dir}")
            message(FATAL_ERROR "${call}: no directory '${ARGV1}' in ${CMAKE_CURRENT_LIST_DIR}")
        endif()
    else()
        set(dir "-")
    endif()
    while(i LESS ARGC)
        set(arg "${ARGV${i}}")
        if(arg STREQUAL "FLASH_IN_PROJECT" OR arg STREQUAL "PROGRAM" OR arg IN_LIST one)
            if(arg IN_LIST seen)
                message(FATAL_ERROR "${call}: ${arg} given twice")
            endif()
            list(APPEND seen "${arg}")
            if(arg STREQUAL "FLASH_IN_PROJECT")
                set(flash TRUE)
            elseif(arg STREQUAL "PROGRAM")
                # the two arguments after it, as they are
                math(EXPR i "${i} + 1")
                math(EXPR next "${i} + 1")
                if(NOT next LESS ARGC)
                    message(FATAL_ERROR "${call}: PROGRAM without a name and a number")
                endif()
                set(program "${ARGV${i}}")
                set(number "${ARGV${next}}")
                set(i "${next}")
            else()
                math(EXPR i "${i} + 1")
                if(NOT i LESS ARGC)
                    message(FATAL_ERROR "${call}: ${arg} without a value")
                endif()
                string(TOLOWER "${arg}" key)
                set(${key} "${ARGV${i}}")
            endif()
        else()
            list(APPEND unknown "${arg}")
        endif()
        math(EXPR i "${i} + 1")
    endwhile()
    if(unknown)
        message(FATAL_ERROR "${call}: unknown words ${unknown}; expected a directory after the partition, FLASH_IN_PROJECT, VOLUME <name>, VERSION <v>, PROGRAM <name> <number>, ALIGN <n> or KIT <dir>")
    endif()
    # an empty value is most likely a variable that is not set
    foreach(key VERSION VOLUME)
        string(TOLOWER "${key}" value)
        if(key IN_LIST seen AND "${${value}}" STREQUAL "")
            message(FATAL_ERROR "${call}: ${key} is empty")
        endif()
    endforeach()
    if("PROGRAM" IN_LIST seen)
        if(program STREQUAL "" OR number STREQUAL "")
            message(FATAL_ERROR "${call}: PROGRAM is empty")
        endif()
        if(NOT program MATCHES "^[A-Za-z0-9_.+-]+$")
            message(FATAL_ERROR "${call}: PROGRAM ${program}: a name of letters, digits and _ . + - only")
        endif()
        if(NOT number MATCHES "^[0-9]+$" OR number GREATER 4294967295)
            message(FATAL_ERROR "${call}: PROGRAM ${program} ${number}: a number from 0 to 4294967295")
        endif()
    endif()
    set(power 1)
    if(align MATCHES "^[1-9][0-9]*$")
        math(EXPR power "${align} & (${align} - 1)")
    endif()
    if(NOT align MATCHES "^[1-9][0-9]*$" OR align LESS 16 OR align GREATER 4096 OR NOT power EQUAL 0)
        message(FATAL_ERROR "${call}: ALIGN ${align}: a power of two from 16 to 4096")
    endif()
    if("KIT" IN_LIST seen)
        _dgx_font_absolute(kit_dir "${kit}")
        if(kit STREQUAL "" OR NOT IS_DIRECTORY "${kit_dir}")
            message(FATAL_ERROR "${call}: KIT: no directory '${kit}' in ${CMAKE_CURRENT_LIST_DIR}")
        endif()
        if(NOT "PROGRAM" IN_LIST seen)
            message(FATAL_ERROR "${call}: KIT without PROGRAM; the packs of a kit are for one program, whose name and number they carry")
        endif()
    endif()
    get_property(partitions GLOBAL PROPERTY DGX_ROMFS_PARTITIONS)
    if(partition IN_LIST partitions)
        message(FATAL_ERROR "${call}: declared twice")
    endif()
    set_property(GLOBAL APPEND PROPERTY DGX_ROMFS_PARTITIONS "${partition}")
    foreach(key dir flash volume align)
        set_property(GLOBAL PROPERTY DGX_ROMFS_${partition}_${key} "${${key}}")
    endforeach()
    if("VERSION" IN_LIST seen)
        set_property(GLOBAL PROPERTY DGX_ROMFS_${partition}_version "${version}")
    endif()
    if("PROGRAM" IN_LIST seen)
        set_property(GLOBAL PROPERTY DGX_ROMFS_${partition}_program "${program} ${number}")
    endif()
    if("KIT" IN_LIST seen)
        set_property(GLOBAL PROPERTY DGX_ROMFS_${partition}_kit "${kit_dir}")
    endif()
endfunction()

# KIT of a pack: stops the configure when the module of the pack is not the one a kit makes of the directory kit.
function(_dgx_romfs_kit_check partition kit)
    set(call "dgx_romfs_create_partition_image(${partition}): KIT")
    get_property(needs GLOBAL PROPERTY DGX_TCL_NEEDS)
    set(all FALSE)
    set(packed "")
    foreach(name IN LISTS needs)
        get_property(keep GLOBAL PROPERTY DGX_TCL_NEED_${name}_KEEP)
        if("ALL" IN_LIST keep)
            set(all TRUE)
        endif()
        get_property(romfs GLOBAL PROPERTY DGX_TCL_NEED_${name}_ROMFS)
        if(romfs STREQUAL partition)
            list(APPEND packed "${name}")
        endif()
    endforeach()
    set(expected "a kit makes one, main: dgx_tcl_need(<dir>/main.tcl KEEP ALL ROMFS ${partition})")
    list(LENGTH packed count)
    list(JOIN packed " " told)
    if(count EQUAL 0)
        message(FATAL_ERROR "${call}: the pack has no Tcl module, and ${expected}")
    elseif(count GREATER 1)
        message(FATAL_ERROR "${call}: the pack has the Tcl modules ${told}, and ${expected}")
    elseif(NOT all)
        message(FATAL_ERROR "${call}: no dgx_tcl_need() has KEEP ALL, and a script of a new pack may call a command the program does not have")
    endif()
    # the scripts as tools/dgx_pack.py takes them; a bracket, a star or a question mark in the path stands for itself
    string(REGEX REPLACE "([[*?])" "[\\1]" pattern "${kit}")
    file(GLOB scripts CONFIGURE_DEPENDS LIST_DIRECTORIES false "${pattern}/*.tcl")
    list(TRANSFORM scripts REPLACE "^.*/" "")
    list(FILTER scripts EXCLUDE REGEX "^\\.")
    if(NOT "main.tcl" IN_LIST scripts)
        message(FATAL_ERROR "${call}: no main.tcl in ${kit}")
    endif()
    list(REMOVE_ITEM scripts main.tcl)
    list(SORT scripts)
    list(APPEND scripts main.tcl)
    list(JOIN scripts " " ours)
    list(TRANSFORM scripts PREPEND "${kit}/")
    get_property(files GLOBAL PROPERTY DGX_TCL_NEED_${packed}_FILES)
    get_property(from GLOBAL PROPERTY DGX_TCL_NEED_${packed}_FROM)
    if(NOT files STREQUAL scripts)
        list(JOIN files " " theirs)
        message(FATAL_ERROR "${call}: a kit makes the module main of ${ours} in ${kit}, in this order, and dgx_tcl_need() in ${from} of ${theirs}; give it the same files, and NAME main when main.tcl is not the first")
    endif()
    if(NOT packed STREQUAL "main")
        message(FATAL_ERROR "${call}: the Tcl module of the pack is ${packed}, and a kit makes main: add NAME main to its dgx_tcl_need() in ${from}")
    endif()
endfunction()

# The target <partition>-kit, which runs tools/dgx_kit.py on a description of the program and its pack, written here.
function(_dgx_romfs_kit partition kit image size encrypted)
    partition_table_get_partition_info(offset "--partition-name ${partition}" "offset")
    foreach(key volume align program)
        get_property(${key} GLOBAL PROPERTY DGX_ROMFS_${partition}_${key})
    endforeach()
    idf_build_get_property(target IDF_TARGET)
    idf_build_get_property(python PYTHON)
    get_property(needs GLOBAL PROPERTY DGX_TCL_NEEDS)
    get_property(described GLOBAL PROPERTY DGX_TCL_COMMANDS)
    get_property(constants GLOBAL PROPERTY DGX_TCL_NEED_main_CONSTANTS)
    get_property(libraries GLOBAL PROPERTY DGX_TCL_NEED_main_LIBRARIES)
    get_property(settings GLOBAL PROPERTY DGX_FONTS_SETTINGS)
    get_property(rules GLOBAL PROPERTY DGX_FONTS_RULES)
    # as _dgx_tcl_finish() gives -L
    set(names 0)
    if(CONFIG_DGX_TCL_COMPILER)
        set(names 1)
    endif()
    foreach(name IN LISTS needs)
        get_property(others GLOBAL PROPERTY DGX_TCL_NEED_${name}_LIBRARIES)
        if("main" IN_LIST others)
            set(names 1)
        endif()
    endforeach()
    if(encrypted)
        set(encrypted 1)
    else()
        set(encrypted 0)
    endif()
    set(text "dgx ${DGX_FONTS_COMPONENT_DIR}\nprogram ${program}\npartition ${partition}\noffset ${offset}\nsize ${size}\n")
    string(APPEND text "encrypted ${encrypted}\nchip ${target}\nvolume ${volume}\nalign ${align}\nnames ${names}\n")
    string(APPEND text "pack ${kit}\nimage ${image}\n")
    foreach(file IN LISTS described)
        string(APPEND text "commands ${file}\n")
    endforeach()
    foreach(file IN LISTS constants)
        string(APPEND text "constants ${file}\n")
    endforeach()
    # a module keeps the paths of its scripts, whole ones for those outside the project: the libraries are compiled for
    # the kit of copies, by names that tell nothing of this computer
    set(made "${CMAKE_BINARY_DIR}/dgx_romfs/${partition}-kit")
    file(MAKE_DIRECTORY "${made}")
    set(commands "")
    foreach(library IN LISTS libraries)
        get_property(files GLOBAL PROPERTY DGX_TCL_NEED_${library}_FILES)
        get_property(arguments GLOBAL PROPERTY DGX_TCL_NEED_${library}_ARGUMENTS)
        set(copies "")
        foreach(file IN LISTS files)
            list(LENGTH copies n)
            get_filename_component(name "${file}" NAME)
            list(APPEND copies "${library}/${n}/${name}")
            list(APPEND commands COMMAND ${CMAKE_COMMAND} -E make_directory "${library}/${n}"
                                 COMMAND ${CMAKE_COMMAND} -E copy "${file}" "${library}/${n}/${name}")
        endforeach()
        list(APPEND commands COMMAND "${CMAKE_BINARY_DIR}/dgx_tcl/dgx_tclc${CMAKE_HOST_EXECUTABLE_SUFFIX}" ${arguments} -o "${library}.dgxt" ${copies})
        string(APPEND text "library ${made}/${library}.dgxt\n")
    endforeach()
    foreach(line IN LISTS settings)
        if(line MATCHES "^(scale|board)[ \t]")
            string(APPEND text "${line}\n")
        endif()
    endforeach()
    if(rules)
        string(APPEND text "rules ${rules}\n")
    endif()
    set(description "${CMAKE_BINARY_DIR}/dgx_romfs/${partition}-kit.txt")
    file(WRITE "${description}" "${text}")
    string(REPLACE " " "-" stem "${program}")
    add_custom_target(${partition}-kit
        ${commands}
        COMMAND ${python} "${DGX_FONTS_COMPONENT_DIR}/tools/dgx_kit.py" "${description}" "${CMAKE_BINARY_DIR}/dgx_romfs/${stem}-kit.zip"
        BYPRODUCTS "${CMAKE_BINARY_DIR}/dgx_romfs/${stem}-kit.zip"
        WORKING_DIRECTORY "${made}"
        COMMENT "DGX: the kit that makes packs for ${program}"
        VERBATIM)
    add_dependencies(${partition}-kit dgx_romfs_${partition})
endfunction()

# The rules of the packs, created at the end of the configure step, after those of the needs.
function(_dgx_romfs_finish)
    get_property(partitions GLOBAL PROPERTY DGX_ROMFS_PARTITIONS)
    if(NOT partitions)
        return()
    endif()
    idf_build_get_property(target IDF_TARGET)
    idf_build_get_property(python PYTHON)
    set(tool "${DGX_FONTS_COMPONENT_DIR}/tools/dgx_romfs.py")
    set(out "${CMAKE_BINARY_DIR}/dgx_romfs")
    file(MAKE_DIRECTORY "${out}")
    # the lists of the files of the needs, those of each partition taken by the packer, and the targets that make them
    set(lists "")
    set(made "")
    foreach(kind IN ITEMS "pictures IMAGES dgx_images_made" "tcl MODULES dgx_tcl_made" "fonts FONTS dgx_fonts_made")
        separate_arguments(kind UNIX_COMMAND "${kind}")
        list(GET kind 0 directory)
        list(GET kind 1 property)
        list(GET kind 2 maker)
        get_property(list GLOBAL PROPERTY DGX_ASSETS_${property})
        if(list)
            list(APPEND lists "${directory}" "${list}")
            list(APPEND made ${maker})
        endif()
    endforeach()
    foreach(partition IN LISTS partitions)
        foreach(key dir flash volume align)
            get_property(${key} GLOBAL PROPERTY DGX_ROMFS_${partition}_${key})
        endforeach()
        get_property(kit GLOBAL PROPERTY DGX_ROMFS_${partition}_kit)
        if(kit)
            _dgx_romfs_kit_check(${partition} "${kit}")
            if(TARGET ${partition}-kit)
                message(FATAL_ERROR "dgx_romfs_create_partition_image(${partition}): KIT: the target ${partition}-kit is there already")
            endif()
        endif()
        set(image "${out}/${partition}.romfs")
        set(options --align "${align}")
        get_property(program GLOBAL PROPERTY DGX_ROMFS_${partition}_program)
        if(program)
            list(APPEND options --program "${program}")
        endif()
        set(left "${lists}")
        while(left)
            list(POP_FRONT left directory list)
            list(APPEND options --list "${directory}:${partition}:${list}")
        endwhile()
        if(NOT target STREQUAL "linux")
            if(TARGET ${partition}-flash)
                message(FATAL_ERROR "dgx_romfs_create_partition_image(${partition}): the target ${partition}-flash is there already")
            endif()
            set(wrong "")
            partition_table_get_partition_info(size "--partition-name ${partition}" "size")
            if(NOT size)
                set(wrong "has no partition ${partition}")
            else()
                # data is type 1; a pack in a partition of another type would be written over what is there, and
                # dgx_romfs_open_partition() would not find it
                partition_table_get_partition_info(type "--partition-name ${partition}" "type")
                if(NOT type EQUAL 1)
                    set(wrong "has a partition ${partition} that is not of type data")
                endif()
            endif()
            if(wrong)
                set(advice "Add to a custom table a line such as:")
                set(line "${partition}, data, undefined, , 1M")
                if(size)
                    # the label is taken
                    set(advice "Give the pack a partition of type data, under a label of its own, in a custom table:")
                    set(line "<label>, data, undefined, , 1M")
                endif()
                # the build fails, not the configure, so that idf.py menuconfig opens to choose the table
                fail_at_build_time(dgx_romfs_${partition}
                    "dgx_romfs_create_partition_image(${partition}): the partition table ${PARTITION_CSV_PATH} ${wrong}."
                    "${advice}"
                    "${line}"
                    "The table is chosen in idf.py menuconfig, under Partition Table.")
                add_custom_target(${partition}-flash)
                set(targets ${partition}-flash)
                if(flash)
                    list(APPEND targets flash)
                endif()
                if(kit)
                    add_custom_target(${partition}-kit)
                    list(APPEND targets ${partition}-kit)
                endif()
                foreach(t IN LISTS targets)
                    add_dependencies(${t} dgx_romfs_${partition})
                    if(TARGET encrypted-${t})
                        add_dependencies(encrypted-${t} dgx_romfs_${partition})
                    endif()
                endforeach()
                continue()
            endif()
            list(APPEND options --max "${size}")
        endif()
        # Run at every build: the files of a directory are no dependency CMake can watch. The volume and the version are
        # given quoted, never through a list, which a ";" or a bracket in them would cut or join.
        get_property(versioned GLOBAL PROPERTY DGX_ROMFS_${partition}_version SET)
        if(versioned)
            get_property(version GLOBAL PROPERTY DGX_ROMFS_${partition}_version)
            add_custom_target(dgx_romfs_${partition} ALL
                COMMAND ${python} "${tool}" pack "${dir}" "${image}" --volume "${volume}" --version "${version}" ${options}
                BYPRODUCTS "${image}"
                COMMENT "DGX: the pack of the partition ${partition}"
                VERBATIM)
        else()
            add_custom_target(dgx_romfs_${partition} ALL
                COMMAND ${python} "${tool}" pack "${dir}" "${image}" --volume "${volume}" ${options}
                BYPRODUCTS "${image}"
                COMMENT "DGX: the pack of the partition ${partition}"
                VERBATIM)
        endif()
        if(made)
            add_dependencies(dgx_romfs_${partition} ${made})
        endif()
        if(target STREQUAL "linux")
            continue()
        endif()
        idf_component_get_property(main_args esptool_py FLASH_ARGS)
        idf_component_get_property(sub_args esptool_py FLASH_SUB_ARGS)
        # written as plain bytes unless the table marks the partition as encrypted
        esptool_py_partition_needs_encryption(encrypted ${partition})
        if(kit)
            _dgx_romfs_kit(${partition} "${kit}" "${image}" "${size}" "${encrypted}")
        endif()
        set(plaintext "")
        if(NOT encrypted)
            set(plaintext ALWAYS_PLAINTEXT)
        endif()
        esptool_py_flash_target(${partition}-flash "${main_args}" "${sub_args}" ${plaintext})
        esptool_py_flash_to_partition(${partition}-flash ${partition} "${image}")
        set(targets ${partition}-flash)
        if(flash)
            esptool_py_flash_to_partition(flash ${partition} "${image}")
            list(APPEND targets flash)
        endif()
        foreach(t IN LISTS targets)
            add_dependencies(${t} dgx_romfs_${partition})
            if(TARGET encrypted-${t})
                add_dependencies(encrypted-${t} dgx_romfs_${partition})
            endif()
        endforeach()
    endforeach()
endfunction()

if(NOT DGX_FONTS_TOO_OLD)
    cmake_language(DEFER CALL _dgx_tcl_finish)
    cmake_language(DEFER CALL _dgx_images_finish)
    cmake_language(DEFER CALL _dgx_assets_finish)
    cmake_language(DEFER CALL _dgx_romfs_finish)
endif()

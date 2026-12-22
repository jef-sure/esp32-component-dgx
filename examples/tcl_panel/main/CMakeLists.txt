idf_component_register(SRCS "main.c" "card.c")

# The name and the number of this program. A pack names the program it is made for, and the program runs a pack of its
# own name and of no later number. Give the program the next number when it gets something new that scripts may use, a
# command for example: a pack that needs it is then refused by the older programs, and the older packs still run.
set(PANEL_NAME cyd_panel)
set(PANEL_NUMBER 1)
target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_NAME="${PANEL_NAME}" PANEL_NUMBER=${PANEL_NUMBER})

# the font of what the program itself says, one of DGX, built into it: it has to work without a pack
dgx_font_need(message DGX GLCD5x7)

# ../pack is the pack of the partition res, none of it in the program:
# the script, as tcl/main.dgxt. KEEP ALL: the program has every command of Tcl and of DGX, so that a later script may
# call one this script does not
dgx_tcl_need(../pack/main.tcl KEEP ALL ROMFS res)
# the icon, as pictures/icon.dgxi, and the font, as fonts/body.dgxf
dgx_image_needs_file(../pack/images.needs)
dgx_font_needs_file(../pack/fonts.needs)
# those and the files of pack/files, packed into build/dgx_romfs/res.romfs. KIT: idf.py res-kit makes
# build/dgx_romfs/cyd_panel-1-kit.zip, with which others make packs for this program without ESP-IDF
dgx_romfs_create_partition_image(res ../pack/files FLASH_IN_PROJECT VERSION 1.0 PROGRAM ${PANEL_NAME} ${PANEL_NUMBER}
    KIT ../pack)

idf_component_register(SRCS "main.c" "card.c")

# The name and the number of this program. A pack names the program it is made for, and the program runs a pack of its
# own name and of no later number. Give the program the next number when it gets something new that scripts may use, a
# command for example: a pack that needs it is then refused by the older programs, and the older packs still run.
set(PANEL_NAME cyd_panel)
set(PANEL_NUMBER 1)
target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_NAME="${PANEL_NAME}" PANEL_NUMBER=${PANEL_NUMBER})

# the font of what the program itself says, one of DGX, built into it: it has to work without a pack
dgx_font_need(message DGX GLCD5x7)

# Everything below goes into the pack of the partition res, none of it into the program:
# the script, as tcl/main.dgxt. KEEP ALL: the program has every command of Tcl and of DGX, so that a later script may
# call one this script does not
dgx_tcl_need(../pack/main.tcl KEEP ALL ROMFS res)
# the icon, a mask of 4 bits a pixel, how much of each pixel it covers, as pictures/icon.dgxi
dgx_image_need(icon PNG ../pack/icon.png BITS 4 MASK ROMFS res)
# DejaVu Sans of 18 px and 4 bits a pixel, as fonts/body.dgxf, with the letters of the script and of the text it shows,
# and all of printable ASCII
dgx_font_need(body SIZE 18px POSTSCRIPT DejaVuSans BITS 4 TEXTS ../pack/main.tcl ../pack/files/texts/hello.txt
    LETTERS [==[ !"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\]^_`abcdefghijklmnopqrstuvwxyz{|}~]==]
    ROMFS res)

# the files of the needs above and those of pack/files, packed into build/dgx_romfs/res.romfs
dgx_romfs_create_partition_image(res ../pack/files FLASH_IN_PROJECT VERSION 1.0 PROGRAM ${PANEL_NAME} ${PANEL_NUMBER})

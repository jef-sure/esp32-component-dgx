idf_component_register(SRCS "main.c")

# The version of the pack: the one the pack is made with, and the one the program accepts. Give it a new number when
# a change of the pack needs a new program, so that a program does not run a pack made for another one.
set(RES_VERSION "1")
target_compile_definitions(${COMPONENT_LIB} PRIVATE RES_VERSION="${RES_VERSION}")

# the font of the messages about the pack, one of DGX, built into the program: it has to work without the pack
dgx_font_need(message DGX GLCD5x7)

# what goes into the pack of the partition res instead of the program:
# the icon, a mask of 4 bits a pixel, how much of each pixel it covers, as pictures/icon.dgxi
dgx_image_need(icon PNG icon.png BITS 4 MASK ROMFS res)
# DejaVu Sans of 14 px and 4 bits a pixel, as fonts/body.dgxf, with the letters of the script and of the text it
# shows, and all of printable ASCII, which a new text or the name of a new file may need
dgx_font_need(body SIZE 14px POSTSCRIPT DejaVuSans BITS 4 TEXTS demo.tcl ../res/texts/help.txt
    LETTERS [==[ !"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\]^_`abcdefghijklmnopqrstuvwxyz{|}~]==]
    ROMFS res)
# the script, compiled into a module of bytecode, as tcl/demo.dgxt; the program keeps the commands it calls
dgx_tcl_need(demo.tcl ROMFS res)

# the directory res/ of the project and the files of the needs above, packed into build/dgx_romfs/res.romfs
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT VERSION "${RES_VERSION}")

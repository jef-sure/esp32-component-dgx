idf_component_register(SRCS "main.c")
# a font, a picture and a Tcl module needed by the program, into the pack of the partition res instead of the firmware:
# fonts/hand.dgxf, pictures/icon.dgxi and tcl/script.dgxt there, their paths DGX_ROMFS_hand, DGX_ROMFS_icon and
# DGX_ROMFS_script of dgx_assets.h
dgx_font_need(hand DGX font0ss LETTERS "0123456789" ROMFS res)
dgx_image_need(icon PNG ../icon.png BITS 4 MASK ROMFS res)
dgx_tcl_need(../script.tcl ROMFS res)
# res/ of the project and the files of those needs, packed into build/dgx_romfs/res.romfs and written to the partition
# res by idf.py flash
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)

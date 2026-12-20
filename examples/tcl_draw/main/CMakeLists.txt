idf_component_register(SRCS "main.c")

# the script, compiled with the firmware into the module dgx_asset_draw; the firmware keeps only the commands it calls
dgx_tcl_need(draw.tcl)

# the CYD: a 320x240 ILI9341 of 57.6x43.2 mm, used in landscape
dgx_fonts_board(PIXELS 320 240 MM 57.6 43.2)
# the fonts the program lends the script: DejaVu Sans of 4 bits a pixel, with the characters the script writes
dgx_font_need(title SIZE 22px POSTSCRIPT DejaVuSans-Bold BITS 4 LETTERS "Tcl draws on DGX")
dgx_font_need(body SIZE 14px POSTSCRIPT DejaVuSans BITS 4 LETTERS " abcdefghijklmnopqrstuvwxyz0123456789")
# the icon the program lends the script: a mask of 4 bits a pixel, how much of each pixel it covers
dgx_image_need(icon PNG icon.png BITS 4 MASK)

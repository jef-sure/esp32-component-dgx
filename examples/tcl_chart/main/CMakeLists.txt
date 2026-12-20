idf_component_register(SRCS "main.c")

# the script, compiled with the firmware into the module dgx_asset_chart; the firmware keeps only the commands it calls
dgx_tcl_need(chart.tcl)

# the CYD: a 320x240 ILI9341 of 57.6x43.2 mm, used in landscape
dgx_fonts_board(PIXELS 320 240 MM 57.6 43.2)
# the font the program lends the script for the title and the labels of the axes: DejaVu Sans of 4 bits a pixel
dgx_font_need(body SIZE 12px POSTSCRIPT DejaVuSans BITS 4 LETTERS " 0123456789.-°%Temperaturendhiy")

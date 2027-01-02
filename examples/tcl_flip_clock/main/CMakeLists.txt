idf_component_register(SRCS "main.c")

# the script, compiled with the firmware into the module dgx_asset_flip_clock; the firmware keeps only the commands it calls
dgx_tcl_need(flip_clock.tcl)

# Font sizes are in points of a 320x240 design, scaled to the display as make_layout of flip_clock.tcl scales the cards.
# The CYD's display is 320x240, so a point is a pixel here.
dgx_fonts_board(PIXELS 320 240)
dgx_fonts_scale(FIT 320 240 FRACTION)
# the card digits and the date, 4 bits per pixel for smooth edges
dgx_font_need(digits SIZE 100pt BITS 4 POSTSCRIPT DejaVuSansCondensed-Bold LETTERS "0123456789")
dgx_font_need(small SIZE 19pt BITS 4 POSTSCRIPT DejaVuSans
              LETTERS "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ,.-")
# generate settings.h, with settings_form in it, from the form in settings.html
board_setup_form(settings.html)

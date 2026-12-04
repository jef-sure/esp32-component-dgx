idf_component_register(SRCS "main.c" "cxx.cpp" INCLUDE_DIRS "." EMBED_FILES "TerminusTTFMedium12.dgxf")
# a need, with every font of the program written as a file of bytes beside dgx_fonts.c
dgx_font_need(digits DGX TerminusTTFMedium12 LETTERS "0123456789")
dgx_fonts_files()
# the scale by a rule on the display of the board
dgx_fonts_board(PIXELS 320 240 MM 57.6 43.2)
dgx_fonts_scale(FIT 160 120)

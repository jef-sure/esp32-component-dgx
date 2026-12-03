# the photo, embedded as it is: dgx_jpeg_draw() decodes it on the board
idf_component_register(SRCS "main.c" EMBED_FILES photo.jpg)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)

# the icon, made while the program is built from its PNG: how much of each pixel it covers, in 4 bits, for soft edges
# in any color; embedded as dgx_asset_icon
dgx_image_need(icon PNG icon.png BITS 4 MASK)

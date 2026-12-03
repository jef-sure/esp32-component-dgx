# the two pictures of make_photos.py, embedded as they are: dgx_jpeg_draw() decodes them on the board
idf_component_register(SRCS "main.c" EMBED_FILES landscape.jpg large.jpg)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)

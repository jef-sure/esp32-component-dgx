idf_component_register(SRCS "main.c")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)

# Softer letters and your language, when you want them: take the # off the line below. The greeting is then written by
# a font made while the program is built, DejaVu Sans of 32 pixels, 4 bits a pixel for soft edges, with these letters
# and no others; a name in another language needs its letters here too. The build needs FreeType, fontconfig and the
# DejaVu fonts on the computer then: see docs/first-steps-en.md of DGX.
# dgx_font_need(greeting SIZE 32px POSTSCRIPT DejaVuSans BITS 4 LETTERS " !,.-'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyzАБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯабвгдеёжзийклмнопрстуфхцчшщъыьэюя")

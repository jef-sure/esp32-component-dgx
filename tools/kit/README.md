# Packs for @PROGRAM@

The display runs a program that stays as it is. All it shows comes in a pack: scripts, pictures, fonts and texts. This kit makes such packs. It needs Python 3.8 or later and a text editor; ESP-IDF and the sources of the program are not needed.

The kit is for the program `@PROGRAM@` of number @NUMBER@ and for the later ones of that name. The program refuses a pack made for another program. The kit is of DGX @DGX@.

## The first pack

`pack/` has the sources of the pack the program came with. Copy the folder, change something in the copy, a text or a color in `main.tcl` for example, and run in the folder of the kit:

```sh
python3 dgx_pack.py my_pack --version 1.1
```

On Windows the command begins with `py` in place of `python3`. The pack is `@PARTITION@.rom`, in the current folder; `-o FILE` gives another name. The version is for the program to show and may be left out.

A mistake in a script is told with its file and line, and no pack is written:

```
my_pack/main.tcl:12: wrong # args: should be "dgx fill screen color"
dgx_pack: @PARTITION@.rom is not written
```

## The folder of a pack

Table 1. The files of the folder

| File | What it is |
| --- | --- |
| `main.tcl` | the script the program runs; the only file that has to be there |
| other `*.tcl` beside it | scripts of procedures, taken before `main.tcl` in the order of their names |
| `images.needs` | the pictures, a line each |
| `fonts.needs` | the fonts |
| `files/` | goes into the pack as it is: `files/texts/a.txt` is `texts/a.txt` there |

A line of `images.needs` is a name, the files and how the picture is kept: `icon PNG icon.png BITS 4 MASK`. The script finds it as `pictures/icon.dgxi`. PNG and GIF need nothing else. JPEG needs Pillow (`pip install pillow`), SVG needs resvg (`pip install resvg-py`). All the words are in [Pictures](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/pictures-en.md).

`fonts.needs` has a few lines for each font, and the script finds this one as `fonts/body.dgxf`:

```
need body
size 18px
bits 4
postscript DejaVuSans
text main.tcl
text files/texts/hello.txt
```

The font gets the characters of the files `text` names, and those after `letters`. `postscript` names a font installed on the computer; `source my.ttf` in its place names a file. Both need fontconfig, its programs `fc-list` and `fc-scan`: a desktop Linux has them, macOS gets them by `brew install fontconfig`. The author of the program may have forbidden some fonts; then `fonts.rules` beside this file has the rules. `dgx GLCD5x7` in place of `size`, `bits` and `postscript` is a font of DGX itself, which needs nothing; they are in `dgx/src/fonts/`. All the words are in [Fonts](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/fonts-en.md).

The words `ROMFS @PARTITION@` in `images.needs` and `romfs @PARTITION@` in `fonts.needs` are for the build of the program; the kit does without them.

What the program gives a script, such as `&screen` for the display and `&res` for the pack, is seen in the sample. The commands are in [The Tcl of DGX](https://github.com/jef-sure/esp32-component-dgx/blob/main/docs/tcl-en.md).

The kit does not look for the files a script names: when a script asks for a picture that is not in the pack, the display tells it when that line runs.

## To the display

**From an SD card**, if the program takes packs from one: copy the pack to the root of the card, under the name the program looks for, and start the display again. The program checks the pack before it writes it.

**By cable**, with esptool 5 (`pip install esptool`):

```sh
esptool --chip @CHIP@ write-flash @ENCRYPT@@OFFSET@ @PARTITION@.rom
```

`dgx_pack.py` prints this command. The address @OFFSET@ is that of the partition `@PARTITION@` of this program. Nothing checks it: on a board with another program the pack is written over whatever lies there. The partition holds @SIZE@ bytes, and `dgx_pack.py` refuses a larger pack.

## Another computer

`bin/` has the compiler of scripts, `dgx_tclc`, and `font2c`, which makes fonts of font files. They are built for the system of whoever made the kit. When `dgx_tclc` does not run, `dgx_pack.py` builds it from the sources in `dgx/`, once; that takes a C compiler: `cc` on Linux and macOS, `gcc` of MinGW-w64 on Windows. `font2c` is built the same way at every run, and takes the FreeType library for developers and `pkg-config` too. A font of C, `file my_font.c` in `fonts.needs`, takes a C compiler as well. Without them the fonts of DGX still work, and so do files `.dgxf` made elsewhere, put into `files/fonts/`.

## Licenses

DGX is under the MIT License, `dgx/LICENSE`. Each of its fonts has its own, listed in `dgx/src/fonts/README.md`. `fonts-used.txt`, written beside a pack, names the fonts in it and what their files say of their licenses: whether a font may be handed out in a pack is for the author of the pack to check.

The programs of `bin/` may hold parts of the libraries they are linked with: the GNU C Library, under the GNU LGPL, and in `font2c` FreeType, libpng, zlib, bzip2 and Brotli. The licenses of these are in `licenses/`; `licenses/libraries.txt` also tells how to link the programs anew with other versions. Portions of this software are copyright © The FreeType Project (www.freetype.org). All rights reserved.

# DGX romfs demo

The pictures, fonts, texts and scripts of a program in a partition of their own, on a CYD (ESP32-2432S028R, a 320x240 ILI9341 on SPI). The build packs them into a romfs image, `idf.py res-flash` writes it without the program, and the program reads it in place in the flash.

What goes into the pack, from `main/CMakeLists.txt`:

- an icon made from `main/icon.png` by `dgx_image_need()` with `ROMFS res`, as `pictures/icon.dgxi`;
- DejaVu Sans of 14 px made by `dgx_font_need()` with `ROMFS res`, as `fonts/body.dgxf`, with all of printable ASCII and the other letters of the script and of the text it shows;
- the script `main/demo.tcl`, compiled by `dgx_tcl_need()` with `ROMFS res` into a module of bytecode, `tcl/demo.dgxt`;
- every file of the directory `res/`, here `texts/help.txt`.

`dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT VERSION "${RES_VERSION}")` packs them into `build/dgx_romfs/res.romfs`, and `partitions.csv` has the partition it is written to, `res`, of 1 MB.

The program in C, `main/main.c`, opens the pack with `dgx_romfs_open_partition()`, checks its CRC32 with `dgx_romfs_verify()` and its version with `dgx_romfs_version()`, and loads the module of the script where it lies, with `dgx_tcl_load()`. It lends the script the pack as `&res` and the display as `&screen`: `dgx_tcl_ref_add(&tcl, "&res", &dgx_tcl_romfs_pack_type, &res)`. The script takes the font and the icon with `romfs font` and `romfs picture`, the text with `romfs read`, and the names and sizes of the files with `romfs list` and `romfs size`.

What the screen shows:

1. A dark blue screen in a blue frame. At the top, the icon in yellow and the title "All of this comes from a romfs pack".
2. The first line of `texts/help.txt`.
3. The files of the pack and their sizes in bytes. A name too long for its column is cut. Five rows fit; of more files the last row tells how many are left out.

CYD pins of the display: SPI2, MOSI 13, MISO 12, SCLK 14, CS 15, DC 2, backlight 21, no reset line.

Build and flash from this directory; `flash` writes the program and the pack:

```sh
idf.py set-target esp32
idf.py flash monitor
```

The build makes the font of the pack, for `flash` and `res-flash` alike, and needs what any program with font needs needs: a C compiler with FreeType and fontconfig, and the DejaVu fonts installed; see [docs/fonts-en.md](../../docs/fonts-en.md).

The port shows how long the check of the CRC32 took, the whole of `help.txt`, and the files of the pack:

```
I (…) romfs_demo: the CRC32 of the … bytes of the pack checked in … ms
Edit this text, then: idf.py res-flash
…
the pack holds: fonts/ pictures/ tcl/ texts/
  fonts/body.dgxf, … bytes
  pictures/icon.dgxi, … bytes
  tcl/demo.dgxt, … bytes
  texts/help.txt, … bytes
```

## Changing the pack

Edit `res/texts/help.txt`, then write the pack alone:

```sh
idf.py res-flash monitor
```

The display shows the new first line, about 40 letters of it. The same build makes the font again, so that it has the letters of the new text, those of other alphabets too as far as DejaVu Sans has them, Cyrillic and Greek for example. The script reads the whole of `help.txt` into the 16 KB of memory of the interpreter: about 5 KB of text fits, less when its lines are only a few letters long, and a longer one stops the script with `out of memory` in the log.

The same command takes a changed script or icon, and new files put into `res/`. The program in the flash keeps only the commands the script called when the program was built. A changed script that calls another one, `dgx circle` for example, is refused, and the log names the command: `idf.py flash` writes a program that has it.

## When the pack does not fit the program

The program does not run the script and says why on the display, in a font of DGX built into the program, and in the log:

- no pack in the partition, as after flashing the program alone: `idf.py res-flash`;
- a damaged pack, one whose CRC32 is wrong, one written only in part, which has no CRC32, or one without the script: `idf.py res-flash`;
- a pack of another version, or a script that calls a command the program does not have: `idf.py flash`, which writes both;
- a partition that could not be mapped into the memory of the chip: the pack is not at fault, and the warning in the log gives the reason.

The version is `RES_VERSION` in `main/CMakeLists.txt`, which the pack is made with and the program is compiled with. Give it a new number when a change of the pack needs a new program.

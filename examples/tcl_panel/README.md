# DGX Tcl panel

A firmware of two parts on a CYD (ESP32-2432S028R, a 320x240 ILI9341 on SPI and a slot for an SD card). The program, in `main/`, is flashed once: it has the Tcl interpreter of DGX with every command, and nothing of what the display shows. All of that, in `pack/`, is a romfs pack in a partition of its own, `res`: the script, its icon, font and text. A new pack replaces the old one from an SD card or by cable, and the program stays as it is.

What the display shows: an icon of a card, the first line of `pack/files/texts/hello.txt`, and the seconds since the script was started.

CYD pins: the display on SPI2, MOSI 13, MISO 12, SCLK 14, CS 15, DC 2, backlight 21, no reset line; the card on SPI3, MOSI 23, MISO 19, SCLK 18, CS 5.

Build and flash from this directory; `flash` writes the program and the pack:

```sh
idf.py set-target esp32
idf.py flash monitor
```

The build makes the font of the pack, and needs what any program with font needs needs: a C compiler with FreeType and fontconfig, and the DejaVu fonts installed; see [docs/fonts-en.md](../../docs/fonts-en.md).

## Replacing the pack

Edit `pack/main.tcl` or `pack/files/texts/hello.txt`, or put other files into `pack/files/`, and run `idf.py build`. The program does not change: the build only makes the pack again, `build/dgx_romfs/res.romfs`.

From a card:

1. Copy `build/dgx_romfs/res.romfs` to a card formatted as FAT32, into its root, under the name `res.rom`. Cards of 64 GB and more are sold with exFAT, which FATFS of ESP-IDF does not read.
2. Put the card into the slot of the board and press RST.

The display shows a bar while the pack is written; then the new script runs. The card may stay in or be taken out.

By cable: `idf.py res-flash`. Take the card out first: a card with another pack wins, and the program writes that one at its next start.

The script may call any command of Tcl and of DGX, whether the old one called it or not: `KEEP ALL` in `main/CMakeLists.txt` keeps them all in the program.

## Packs without ESP-IDF

`idf.py res-kit` makes `build/dgx_romfs/cyd_panel-1-kit.zip`, for a person who has the board, Python and a text editor, and no ESP-IDF. The zip has `pack/` as a sample and a command that makes a pack of such a folder:

```sh
python3 dgx_pack.py pack --version 1.1
```

It writes `res.rom`, ready for the card. `README.md` of the kit tells the rest. The font of the sample is DejaVu Sans, which has to be installed on that computer too; a line `dgx GLCD5x7` in `fonts.needs` in place of `size`, `bits` and `postscript` takes a font of DGX, which the kit has with it. See [A kit for making packs](../../docs/romfs-en.md#a-kit-for-making-packs).

## Which pack runs

At its start the program compares the pack of the card with the installed one, that of the partition.

Table 1. What the program does with the two packs

| On the card | Installed | What happens |
| --- | --- | --- |
| no card, or no `res.rom` on it | a pack for this program | the installed pack runs |
| the pack that is installed | a pack for this program | the installed pack runs, nothing is written: a card left in its slot does not wear out the flash |
| another pack for this program | a pack, a damaged one or none | the pack of the card is written and runs, whichever of the two is newer |
| the same pack | a damaged one | the pack of the card is written again and runs |
| a file copied only in part, a damaged pack or another file | a pack for this program | the display tells it for 3 seconds, nothing is written, and the installed pack runs |
| a pack larger than the partition | a pack for this program | the display tells `ESP_ERR_INVALID_SIZE` for 3 seconds, nothing is written, and the installed pack runs |
| a card that does not start | a pack for this program | the display tells the error for 3 seconds, and the installed pack runs |
| a card with another file system than FAT | a pack for this program | the display tells it for 3 seconds, and the installed pack runs |
| a pack for another program or for a later number of this one, or a pack that names no program | a pack for this program | the display tells it for 3 seconds, nothing is written, and the installed pack runs |
| no pack that can be written | a damaged pack, one for another program, or none | the display tells what is wrong with the installed one, and no script runs |

The pack is read whole from the card and checked before the old one is erased. When the power goes or the card is pulled out while it is written, the partition holds no pack that opens, or one whose CRC32 is wrong, and never half of one that runs: at the next start with the card in, it is written again. RST pressed while the card is read leaves it in the middle of a block, since a reset does not take its power away: `card_mount()` in `main/card.c` frees the bus with `dgx_sdspi_recover()` and starts the card once more.

An error of the script that nothing catches is shown on the display too, with its file and line, and the log has the chain of calls that led to it. So is a command the program does not have.

## The number of the program

`main/CMakeLists.txt` gives the program a name and a number, `PANEL_NAME` and `PANEL_NUMBER`. The program compares them with those of a pack, and the build writes them into the pack: `dgx_romfs_create_partition_image(... PROGRAM cyd_panel 1 ...)`. A pack runs when its name is that of the program and its number is not above it. So:

- when the program gets something new that scripts may use, a command of its own for example, give it the next number. The packs made before still run; a pack made with it is refused by the older programs, on the display, instead of failing in the middle of a script;
- when the old packs can no longer run, give the program another name. That is so too when the program is built with a version of DGX whose modules have another format: the script of an old pack is then refused, with `module refused: unknown version` on the display. Build the packs with the version of DGX the program was built with.

The partition table is part of the program, so `partitions.csv` gives `res` 2 MB, room for later packs. The card is read by the functions of `main/card.c`, the pack is written by `dgx_romfs_install()`; see [docs/romfs-en.md](../../docs/romfs-en.md).

The bus of the card, SPI3, stays set up after the card is taken off: on the ESP32 both SPI buses share one DMA, and freeing SPI3 would stop the DMA of the display. So a program that adds the touch controller of the board, which has pins of its own, cannot simply take SPI3 for it.

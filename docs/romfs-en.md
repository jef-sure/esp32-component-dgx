# A pack of files in a partition

[Русская версия](romfs-ru.md)

The pictures, fonts, texts and Tcl scripts of a program can lie in a
partition of the flash, apart from the program. The build packs a directory
into one file, an image of the romfs file system, and `idf.py res-flash`
writes that file alone. The program opens the partition, finds a file by its
path and gets a pointer to its bytes in the flash: nothing is copied into
RAM. The calls are in `dgx_romfs.h`.

- [When to use a pack](#when-to-use-a-pack)
- [The first pack](#the-first-pack)
- [Pictures, fonts and scripts made by the build](#pictures-fonts-and-scripts-made-by-the-build)
- [The call in CMake](#the-call-in-cmake)
- [Opening a pack](#opening-a-pack)
- [Files and directories](#files-and-directories)
- [The version and the check](#the-version-and-the-check)
- [The program a pack is made for](#the-program-a-pack-is-made-for)
- [Updating the pack from the program](#updating-the-pack-from-the-program)
- [What must stay in place](#what-must-stay-in-place)
- [Several tasks](#several-tasks)
- [Alignment](#alignment)
- [How much can be mapped](#how-much-can-be-mapped)
- [Flash encryption](#flash-encryption)
- [On the computer](#on-the-computer)
- [An SD card](#an-sd-card)
- [The tool by hand](#the-tool-by-hand)
- [The format](#the-format)
- [Limits](#limits)

## When to use a pack

DGX embeds pictures, fonts and scripts in the firmware by default, and for
most programs that is simpler: there is one thing to flash, the program and
its pictures always match, and the linker leaves out what the program does
not name. Nothing in DGX needs a pack.

A pack is worth its partition when:

- pictures, texts or scripts change more often than the program, or are
  changed by someone who does not build it;
- one program is shipped with several sets of files: languages, customers,
  sizes of a display;
- the program is updated over the air: each of the two application
  partitions holds a copy of everything embedded, and the pack is there
  once;
- the program does not know its files in advance and lists a directory to
  find them.

The price is a partition whose size is chosen in advance, and a program that
has to deal with a pack that is missing or does not match it; see
[The version and the check](#the-version-and-the-check).

## The first pack

The project below prints a text and opens a picture, both from the pack. It
builds for the ESP32. DGX is added to it as a dependency, as to any project:
see [Getting started](../README.md#getting-started) in the README.

**1. A partition.** `partitions.csv` in the directory of the project, with the
last line for the pack:

```
# Name,   Type, SubType,   Offset, Size
nvs,      data, nvs,       ,       24K
phy_init, data, phy,       ,       4K
factory,  app,  factory,   ,       1536K
res,      data, undefined, ,       1M
```

`sdkconfig.defaults` selects that table:

```
CONFIG_PARTITION_TABLE_CUSTOM=y
CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions.csv"
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
```

**2. The files.** A directory `res/` beside `main/`, with a text in it,
`res/hello.txt`, and a picture beside the sources, `main/wifi.png`.

**3. The build.** `main/CMakeLists.txt`:

```cmake
idf_component_register(SRCS "main.c")
dgx_image_need(wifi PNG wifi.png BITS 1 ROMFS res)              # goes into the pack as pictures/wifi.dgxi
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)   # res/ and that picture, into the partition res
```

**4. The program.** `main/main.c`:

```c
#include <stdio.h>

#include "dgx_assets.h"
#include "dgx_image_file.h"
#include "dgx_romfs.h"

static dgx_romfs_t      res;
static dgx_image_file_t wifi;

void app_main(void)
{
    ESP_ERROR_CHECK(dgx_romfs_open_partition("res", &res));

    dgx_romfs_file_t file;
    ESP_ERROR_CHECK(dgx_romfs_find(&res, "hello.txt", &file));
    const char *text = dgx_romfs_data(&res, &file);
    if (text) printf("%.*s", (int)file.size, text);   /* a file has no 0 at its end */

    ESP_ERROR_CHECK(dgx_romfs_find(&res, DGX_ROMFS_wifi, &file));
    ESP_ERROR_CHECK(dgx_image_file_open(dgx_romfs_data(&res, &file), file.size, &wifi));
    printf("wifi: %u picture(s), %u bit(s) a pixel\n", wifi.count, wifi.bits);
}
```

`DGX_ROMFS_wifi` is the path of the picture in the pack, from `dgx_assets.h`,
which the build makes. From here on the picture is drawn as one embedded in
the firmware; see [Drawing the pictures](pictures-en.md#drawing-the-pictures).

**5. Flash.**

```sh
idf.py set-target esp32
idf.py flash monitor        # the program, the partition table and the pack
```

Now change `res/hello.txt` and write the pack alone:

```sh
idf.py res-flash monitor
```

[romfs_demo](../examples/romfs_demo) is a whole program for the CYD
(ESP32-2432S028R): a Tcl script, its font, its icon and its text, all from a
pack. [tcl_panel](../examples/tcl_panel), for the same board, is flashed once
and takes its later packs from an SD card.

## Pictures, fonts and scripts made by the build

The word `ROMFS <partition>` sends the file a need makes into the pack of that
partition instead of the firmware:

```cmake
dgx_image_need(wifi PNG art/wifi.png BITS 1 ROMFS res)
dgx_font_need(title SIZE 18pt TEXTS texts/titles.txt ROMFS res)
dgx_tcl_need(menu.tcl ROMFS res)
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT)
```

Table 1. Where the file of a need goes, and its path in `dgx_assets.h`

| Need | File in the pack | Path |
| --- | --- | --- |
| `dgx_image_need(wifi ...)`, [pictures](pictures-en.md) | `pictures/wifi.dgxi` | `DGX_ROMFS_wifi` |
| `dgx_font_need(title ...)`, [fonts](fonts-en.md) | `fonts/title.dgxf` | `DGX_ROMFS_title` |
| `dgx_tcl_need(menu.tcl)`, [Tcl modules](tcl-c-api-en.md#modules) | `tcl/menu.dgxt` | `DGX_ROMFS_menu` |

- Such a need has no `dgx_asset_<name>`, and a font no `dgx_font_<name>`, so
  a program that still names one does not compile. A misspelt
  `DGX_ROMFS_<name>` does not compile either.
- The partition must have a `dgx_romfs_create_partition_image()` in the same
  build, before or after the need, in any component.
- Two needs of one name, a picture and a font for example, cannot both go
  into packs, as their macros would have one name.
- A font has the letters of the texts its need names after `TEXTS`. Name the
  texts of `res/` there, and a changed text brings its new letters into the
  font at the next build.

A font from a pack is loaded from its bytes, and takes a little RAM, 40 bytes
on the ESP32 and 72 for a handwritten one:

```c
#include "dgx_font_file.h"

const dgx_font_t *title = NULL;
size_t            need;
if (dgx_romfs_find(&res, DGX_ROMFS_title, &file) == ESP_OK &&
    dgx_font_file_memory(dgx_romfs_data(&res, &file), file.size, &need) == ESP_OK) {
    void *memory = malloc(need);
    if (memory) dgx_font_file_load(dgx_romfs_data(&res, &file), file.size, memory, need, &title);
}
```

A Tcl module is loaded by `dgx_tcl_load()` from the pack, and a script takes
pictures, fonts and texts of the pack by the commands `romfs`: see
[A module from a pack](tcl-c-api-en.md#a-module-from-a-pack) and
[The romfs commands](tcl-reference-en.md#the-romfs-commands).

## The call in CMake

```cmake
dgx_romfs_create_partition_image(<partition> [<directory>] [FLASH_IN_PROJECT]
                                 [VOLUME <name>] [VERSION <version>] [PROGRAM <name> <number>]
                                 [ALIGN <n>] [KIT <directory>])
```

It is used as `spiffs_create_partition_image()` of ESP-IDF, in the
`CMakeLists.txt` of the program or of a component, there after
`idf_component_register()`, once for a partition. It needs CMake 3.19 or
later.

Table 2. The arguments of `dgx_romfs_create_partition_image()`

| Argument | What it does |
| --- | --- |
| `<partition>` | the label of the partition: letters, digits and `_ . + -`. The partition is of type `data`, of any subtype |
| `<directory>` | everything in it goes into the pack, with its subdirectories; the path is resolved from the `CMakeLists.txt` of the call. Without it the pack holds only the files of the needs |
| `FLASH_IN_PROJECT` | `idf.py flash` writes the pack too |
| `VOLUME <name>` | the name of the volume, `dgx_romfs_volume()`; the label if not given |
| `VERSION <version>` | the version of the pack, `dgx_romfs_version()`, any text; none if not given |
| `PROGRAM <name> <number>` | the program the pack is made for, `dgx_romfs_program()`: a name of letters, digits and `_ . + -`, and a number from 0 to 4294967295; none if not given. See [The program a pack is made for](#the-program-a-pack-is-made-for) |
| `ALIGN <n>` | the data of every file starts at a multiple of n, a power of two from 16 to 4096; 16 if not given. See [Alignment](#alignment) |
| `KIT <directory>` | the sources of the pack, for `idf.py <partition>-kit`, which makes a kit for making packs without ESP-IDF; only with `PROGRAM`. See [A kit for making packs](#a-kit-for-making-packs) |

Every build packs the directory anew into `build/dgx_romfs/<partition>.romfs`,
so a file added to the directory is in the pack without another configure
step. The same files give the same bytes, and the image is written again only
when it differs.

`idf.py <partition>-flash` writes that partition and nothing else, with or
without `FLASH_IN_PROJECT`. The pack is written as plain bytes unless the
partition table marks the partition `encrypted`. A chip with flash encryption
on needs that mark to map the pack; see
[Flash encryption](#flash-encryption).

**What stops the configure step:** a label with other characters, a directory
that does not exist, a word that is not in Table 2, a word given twice or
without its value, an empty `VERSION` or `VOLUME`, a `PROGRAM` with other
characters in its name or with a number that is not one, an `ALIGN` that is not
such a number, a partition declared twice, a partition whose target
`<partition>-flash` exists already, as `app-flash` of ESP-IDF does, and `ROMFS`
with a partition that no `dgx_romfs_create_partition_image()` declares. What
`KIT` asks for is in [A kit for making packs](#a-kit-for-making-packs). The
message names the call and, for a need, the file it is in.

**What stops the build:**

- The partition table has no such partition, or has it with a type other than
  `data`. The message has the line to add. The configure step goes through, so
  that `idf.py menuconfig` opens and the table can be chosen there, under
  Partition Table.
- The pack is larger than the partition. The message names the file of the
  pack, which has the label of the partition for its name:
  `.../build/dgx_romfs/res.romfs: the image and its block are 1172504 bytes, the partition 1048576: 123928 bytes missing`.
- A file of the directory has the path of a file of a need.
- The directory holds a symbolic link or a device, a name that is not UTF-8,
  or a name or a path that is too long; see [Limits](#limits).
- `VOLUME` or the name of `PROGRAM` is longer than 31 bytes, or `VERSION`
  longer than 63.

`idf.py flash` and `idf.py <partition>-flash` build first, so they stop in the
same cases and write nothing.

## Opening a pack

A pack is opened from one of four sources. `dgx_romfs_data()`, which gives a
pointer to the bytes of a file, works where the source lies in the address
space; `dgx_romfs_read()`, which copies a part of a file into a buffer, works
with every source.

Table 3. The sources of a pack

| Call | The pack is | `dgx_romfs_data()` gives |
| --- | --- | --- |
| `dgx_romfs_open_partition(label, &fs)` | in a partition of the flash, mapped into the address space | a pointer into the flash; `NULL` if the pack is not mapped, see [How much can be mapped](#how-much-can-be-mapped) and [Flash encryption](#flash-encryption) |
| `dgx_romfs_open_memory(data, size, &fs)` | in memory: in RAM, in PSRAM, in the firmware | a pointer into that memory |
| `dgx_romfs_open_file(path, &fs)` | a file, read by stdio | `NULL` |
| `dgx_romfs_open_source(&source, &fs)` | wherever the program reads it from | a pointer if `source.mapped` is set, else `NULL` |

Each returns `ESP_OK`, or an error and a line in the log. After an error `fs`
holds no pack and need not be closed.

Table 4. The errors of opening

| Error | What it means |
| --- | --- |
| `ESP_ERR_NOT_FOUND` | there is no such data partition or no such file |
| `ESP_ERR_INVALID_ARG` | what is there is not a romfs image, an erased partition for example, or the address of `data` is not [aligned](#alignment) |
| `ESP_ERR_INVALID_CRC` | the sum of the first 512 bytes is wrong |
| `ESP_ERR_INVALID_SIZE` | the image is cut short or damaged |
| another | reading the source failed |

The pack may be followed by other bytes: the rest of a partition, or what is
left there of a longer pack written before. `dgx_romfs_close()` releases the
mapping or the file.

A source of the program is a function that reads bytes at an offset, here from
a second flash chip without a partition table:

```c
static esp_err_t read_chip(void *ctx, uint32_t offset, void *buf, size_t n)
{
    return esp_flash_read(ctx, buf, 0x100000 + offset, n);   /* the pack starts at 1 MB */
}

const dgx_romfs_source_t source = {.size = 0x200000, .read = read_chip, .ctx = chip};
esp_err_t                err    = dgx_romfs_open_source(&source, &res);
```

`size` is all the source holds, the pack and whatever follows it.

## Files and directories

```c
dgx_romfs_file_t file;
esp_err_t        err = dgx_romfs_find(&res, "texts/help.txt", &file);
```

`dgx_romfs_find()` gives `file.size`, the bytes of the file, and
`file.is_dir`. It returns `ESP_ERR_NOT_FOUND` if the pack has no such file.

A path is names in UTF-8 divided by `/`, and it is case-sensitive. One `/` at
the start is allowed, `""` and `"/"` are the root of the pack, and a `/` at the
end is allowed for a directory only. `.`, `..` and an empty name between two
`/` are `ESP_ERR_INVALID_ARG`.

A source that is not mapped is read in pieces:

```c
char buf[64];
for (uint32_t at = 0; at < file.size; at += sizeof buf) {
    size_t n = file.size - at < sizeof buf ? file.size - at : sizeof buf;
    if (dgx_romfs_read(&res, &file, at, buf, n) != ESP_OK) break;
    fwrite(buf, 1, n, stdout);
}
```

A read past the end of the file is `ESP_ERR_INVALID_SIZE` and reads nothing.

A directory is listed entry by entry:

```c
static dgx_romfs_dir_t dir;   /* 264 bytes on the ESP32, the name of an entry among them */
dgx_romfs_entry_t      entry;
if (dgx_romfs_dir(&res, "texts", &dir) == ESP_OK)
    while (dgx_romfs_next(&dir, &entry) == ESP_OK)
        printf("%s%s, %u bytes\n", entry.name, entry.is_dir ? "/" : "", (unsigned)entry.size);
```

The entries of a pack made by the build come sorted by the bytes of their
names, those of an image of `genromfs` in the order it has them; `.` and `..`
are left out.
`entry.name` is valid until the next `dgx_romfs_next()`, and `entry.file` goes
to `dgx_romfs_data()` and `dgx_romfs_read()` as one found by its path.
`dgx_romfs_next()` returns `ESP_ERR_NOT_FOUND` after the last entry.

DGX allocates nothing for any of this: the structures lie where the program
puts them.

## The version and the check

The program and the pack are written separately, so a program may find a pack
it was not made for: an older one, or a newer one. The version tells them
apart. Keep it in one place, the `CMakeLists.txt`, for both:

```cmake
set(RES_VERSION "3")
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT VERSION "${RES_VERSION}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE RES_VERSION="${RES_VERSION}")
```

```c
const char *version = dgx_romfs_version(&res);   /* NULL if the pack has none, or lacks the block after the image */
if (!version || strcmp(version, RES_VERSION) != 0) ESP_LOGE(TAG, "the pack is of another version");
```

Give the pack a new version when a change in it needs a change in the
program: a file renamed, a picture of another size. DGX does not compare
versions, only stores the text.

`dgx_romfs_verify()` reads the whole pack and compares its CRC32. A pack made
by the build is whole only if the answer is `ESP_OK`. Two other answers mean
that it is not:

- `ESP_ERR_INVALID_CRC`: the bytes are not those that were packed. The pack was
  damaged, or written with an error.
- `ESP_ERR_NOT_SUPPORTED`: there is no CRC32 to compare with. It lies in the
  [block after the image](#the-format), together with the version, so this is a
  pack whose writing stopped before that block. Such a pack can still open, and
  `dgx_romfs_version()` then gives `NULL`. An image of `genromfs` never has a
  CRC32, so it gives this answer even when it is whole.

The check takes the time of reading `dgx_romfs_size()` bytes: on a CYD
(ESP32-2432S028R, an ESP32 at 240 MHz with its flash on two lines at 40 MHz),
195 ms a megabyte of a mapped pack, and 460 ms of one read in pieces. So a
program calls it when it needs to: at every start, after an update, or never.

Without that check a damaged pack is still safe to read. The header of every
file has a sum of its own, and every offset is held to the bounds of the
image, so a damaged header gives an error, `ESP_ERR_INVALID_CRC` or
`ESP_ERR_INVALID_SIZE`, never a read outside the pack. Damage inside the data
of a file is found by `dgx_romfs_verify()` alone.

## The program a pack is made for

A version says which pack this is. When packs are replaced on their own, by the
owner of a device or from an SD card, the program has another question: can it
run this one? For that a pack names the program it is made for, by a name and a
number. Both are kept in one place, for the program and for its pack:

```cmake
set(PANEL_NAME lamp_panel)
set(PANEL_NUMBER 2)
dgx_romfs_create_partition_image(res ../res FLASH_IN_PROJECT PROGRAM ${PANEL_NAME} ${PANEL_NUMBER})
target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_NAME="${PANEL_NAME}" PANEL_NUMBER=${PANEL_NUMBER})
```

```c
uint32_t    number;
const char *name = dgx_romfs_program(&res, &number);   /* NULL if the pack names no program */
if (!name || strcmp(name, PANEL_NAME) != 0 || number > PANEL_NUMBER) ESP_LOGE(TAG, "the pack is not for this program");
```

- **The number grows** when the program gets something new that packs may use: a
  command in C for the scripts, a name it lends them. The packs made before
  have a lower number and still run. A pack made for the new program is refused
  by the older ones, which lack what it may need.
- **The name changes** when the old packs can no longer run: what they use is
  gone or works in another way. Different names also keep apart the packs of
  two devices.

DGX does not compare them, only stores the name and the number. A pack may have
a version as well, for the log and for people.

## Updating the pack from the program

`dgx_romfs_install()` writes a pack into its partition. The new pack comes from
any source that opens, here from a file of an SD card:

```c
static void show(void *ctx, uint32_t done, uint32_t total)
{
    printf("%u of %u bytes\n", (unsigned)done, (unsigned)total);
}

dgx_romfs_t fresh;
if (dgx_romfs_open_file("/sdcard/res.rom", &fresh) == ESP_OK) {
    dgx_romfs_close(&res);                                    /* the old pack: nothing uses it any more */
    esp_err_t err = dgx_romfs_install(&fresh, "res", show, NULL);
    if (err != ESP_OK) ESP_LOGE(TAG, "the pack is not updated: %s", esp_err_to_name(err));
    dgx_romfs_close(&fresh);
    err = dgx_romfs_open_partition("res", &res);              /* the new pack, or the old one if it stayed */
}
```

- The new pack is read whole and checked before anything is erased, so a file
  copied only in part or a pack too large for the partition leaves the old one
  as it was.
- What is written is read back and checked. `ESP_OK` means that the partition
  holds the new pack.
- The old pack is closed first, and with it goes everything taken from it:
  pictures, fonts, the interpreter with its modules. They are read where they
  lie, and that place is erased; see
  [What must stay in place](#what-must-stay-in-place). A program that updates
  its pack at its start, before it uses the old one, has nothing to stop.
- The function `show` is called with 0 before the old pack is erased, then
  after every 4 KB or less, and with `total` once the pack is written and
  checked. It may draw. `NULL` in its place tells nothing.
- 4 KB of the heap are taken while the pack is written.
- A pack of 1 MB takes 3.6 s on an ESP32-2432S028R: 3.1 s to erase and write,
  0.45 s to read it back. The time to read the new pack from its source comes on
  top of that, twice: once to check it and once to write it. From an SD card on
  SPI, at the 20 MHz of ESP-IDF, the same pack takes 6.2 s in all.
- A partition marked `encrypted` is written encrypted, with the same call.

Table 5. What `dgx_romfs_install()` returns

| Answer | What happened | The partition holds |
| --- | --- | --- |
| `ESP_OK` | the pack is written and checked | the new pack |
| `ESP_ERR_INVALID_CRC`, `ESP_ERR_NOT_SUPPORTED` or another error of `dgx_romfs_verify()` | the new pack is damaged, cut short or without a CRC32 | what it held |
| `ESP_ERR_NOT_FOUND` | there is no such data partition | |
| `ESP_ERR_INVALID_SIZE` | the pack is larger than the partition | what it held |
| `ESP_ERR_NOT_ALLOWED` | the partition is marked `readonly` in the partition table | what it held |
| `ESP_ERR_NO_MEM` | there are no 4 KB of heap | what it held |
| `ESP_ERR_INVALID_ARG` | the new pack is not open, or the label is `NULL` | what it held |
| `ESP_FAIL` | the source was lost on the way, or the flash was not erased or written; the log says which | no whole pack, or what it held if the source was lost while the new pack was checked |

**When the power goes while the pack is written,** the partition is left without
a whole pack. The first 512 bytes, by which a pack is known, are written last,
so what is left mostly does not open at all; if it does, `dgx_romfs_verify()`
refuses it. So a program that updates its pack calls `dgx_romfs_verify()` at
every start, and when it refuses, installs the pack again or tells the user to.

**A card that stays in its slot** brings the same pack at every start, and
writing it each time would wear out the flash. Two whole packs of one size and
one CRC32 are the same pack, and `dgx_romfs_crc32()` gives the CRC32 a pack
carries without reading the rest of it:

```c
uint32_t have, come;
bool same = dgx_romfs_verify(&res) == ESP_OK && dgx_romfs_size(&res) == dgx_romfs_size(&fresh) &&
            dgx_romfs_crc32(&res, &have) == ESP_OK && dgx_romfs_crc32(&fresh, &come) == ESP_OK && have == come;
```

The installed pack is checked whole here, so that a damaged one is written
again.

**Over the network** a program first receives the pack whole, into PSRAM, onto a
card or into a file system, then opens it there and installs it.

[tcl_panel](../examples/tcl_panel) does all of this on a CYD
(ESP32-2432S028R): it compares the pack of the card with the installed one,
refuses a pack of another program, and shows a bar while it writes.

## A kit for making packs

A person who changes what a display shows does not have to build its program.
`idf.py <partition>-kit` makes a zip for them: with it, Python 3.8 or later and
a text editor they make packs for this one program, and need neither ESP-IDF
nor the sources of the program.

The sources of the pack lie in a directory of their own, and the build of the
program makes its pack of the same files:

```
pack/
  main.tcl        the script
  images.needs    the pictures, a line each
  icon.png
  fonts.needs     the fonts
  files/          goes into the pack as it is
```

```cmake
dgx_tcl_need(../pack/main.tcl KEEP ALL ROMFS res)
dgx_image_needs_file(../pack/images.needs)
dgx_font_needs_file(../pack/fonts.needs)
dgx_romfs_create_partition_image(res ../pack/files FLASH_IN_PROJECT PROGRAM panel43 2 KIT ../pack)
```

```sh
idf.py res-kit          # build/dgx_romfs/panel43-2-kit.zip
```

In the unpacked zip a pack is made of such a directory by one command, and an
error in a script is told with its file and line:

```sh
python3 dgx_pack.py pack --version 1.1     # res.rom
```

`README.md` and `README-ru.md` of the kit tell the rest to that person: what
the files of the directory are, how the pack gets to the display from a card
and by cable.

**What `KIT` asks for.** The configure step stops with the reason when one of
these is missing:

- `PROGRAM`: every pack of the kit names this program and its number.
- One need of the project with `KEEP ALL`. The script of a new pack may call
  any command, and the program must have it.
- One Tcl module in the pack, `main`, made of all the scripts of the directory:
  the others in the order of their names, then `main.tcl`, which may call their
  procedures. With several scripts the need gives them in that order and the
  module its name:
  `dgx_tcl_need(../pack/clock.tcl ../pack/main.tcl NAME main KEEP ALL ROMFS res)`.

The commands in C of the program, its files of `CONSTANTS`, the modules that
`LIBRARIES` names and the display given to `dgx_fonts_board()` and
`dgx_fonts_scale()` go into the kit too, so a script is checked against what
this program has. So do the rules of `dgx_fonts_rules()`, without their
`source dir` and `source list`, which name fonts of the author's computer: a
font of the pack that comes from there is named in `fonts.needs` by `source`,
and its file lies in the directory. Make the kit anew when any of that changes,
and hand it out with the program.

Before the zip is written, the kit makes a pack of its own sample. No zip is
made if it cannot, or if a picture, a font or another file of that pack is not
the same in the pack of the program: a picture needed in `CMakeLists.txt`
instead of `images.needs`, or with other words, is found this way. A file named
by an absolute path stops it too, as another computer does not have it.

**Other systems.** The compiler of scripts, `dgx_tclc`, and `font2c` lie in the
kit ready to run on the system that made it. On Linux they are linked
statically where the computer has the static libraries, and then run on other
distributions and older ones. Elsewhere the kit builds them from the sources it
has with it; that takes a C compiler, and FreeType for `font2c`. A font made of
a font file, installed or named by `source`, needs fontconfig on every system,
and a font of C, named by `file`, a C compiler.

**Before the kit is handed out:**

- The whole directory of `KIT` goes into it, except files outside `files/`
  whose names begin with a dot. A file of a font in it is handed out as well, which its license
  has to allow.
- The descriptions of the commands in C of the program, its files of constants
  and the compiled modules of `LIBRARIES` are in the kit; the C sources of the
  program are not.
- Besides DGX, under the MIT License, the ready programs may hold parts of the
  libraries they are linked with, the GNU C Library and FreeType among them.
  Their licenses are in `licenses/` of the kit. A kit without `bin/` works too,
  where there is a C compiler to build the programs with.

The kit of [tcl_panel](../examples/tcl_panel) is a zip of 2.9 MB, 8.4 MB
unpacked: half of it is the two ready programs, the rest the fonts and the
sources of DGX. Its pack, a script, a picture and a font of 18 px, is made in
0.2 s on a desktop computer.

## What must stay in place

The pointers of `dgx_romfs_data()` point into the pack, and pictures, fonts and
modules are used where they lie. So, as long as any of them is in use:

- the pack stays open: `dgx_romfs_close()` takes the mapping away;
- the `dgx_romfs_t` stays where it is and is not copied: make it `static`, as
  the `dgx_image_file_t` of a picture and the memory of a font;
- the memory given to `dgx_romfs_open_memory()` is not freed, and what the
  `ctx` of a source of the program points to lives;
- the partition is not written.

A Tcl module is never unloaded, so its pack stays open until
`dgx_tcl_deinit()`.

Open a partition once and use that `dgx_romfs_t` everywhere. ESP-IDF maps a
page of the flash, 64 KB, only once: a second opening of the same partition
gets the addresses of the first, and closing the first takes them away from
both. Two partitions smaller than 64 KB may lie in one page and share a
mapping in the same way: keep both open, or close both.

## Several tasks

Several tasks may read one pack at once if it lies in memory or in a
partition. Each lists directories with a `dgx_romfs_dir_t` of its own. A pack
opened by `dgx_romfs_open_file()` has one position in the file, so one task at
a time uses it. A source of the program allows what its `read` function
allows. A pack is closed when no task uses it.

## Alignment

The data of every file starts at a multiple of 16 bytes from the start of the
image, or of `ALIGN`. A partition starts at a multiple of 4096, so in a
partition the addresses are aligned as well. That is enough for everything DGX
reads in place: pictures, fonts and Tcl modules need 4. A larger `ALIGN` is for
the program: 64 for a DMA that wants whole cache lines, for example.

`dgx_romfs_open_memory()` requires the same alignment of the address it is
given, and `malloc()` gives less. For a pack received over the network into
PSRAM:

```c
uint8_t *data = heap_caps_aligned_alloc(16, size, MALLOC_CAP_SPIRAM);   /* 16, or the ALIGN of the pack */
```

## How much can be mapped

The flash is read through a window of the address space, and everything mapped
as data shares it. On the ESP32 the window is 4 MB, in pages of 64 KB. The
constants of the program, with the pictures and fonts embedded in it, take
their part, and the pack needs one unbroken piece of the rest. The window of the
ESP32-C3 is 8 MB, that of the ESP32-S3 32 MB and that of the ESP32-P4 64 MB;
there the code of the program is mapped into the same window, and on the
ESP32-S3 PSRAM too.

`dgx_romfs_open_partition()` maps the pack, not the whole partition, so the
size of the partition does not matter here. If the pack does not fit into what
is left of the window, the call still returns `ESP_OK`, with a warning in the
log:

```
partition "res": 3801088 bytes are not mapped (ESP_ERR_NOT_FOUND), the files are read in pieces and dgx_romfs_data() gives NULL
```

ESP-IDF writes an error of its own just before it, `mmap:
esp_mmu_map_virt(...): no such vaddr range`. The pack then works as one of a
file: `dgx_romfs_read()` reads, and `dgx_romfs_data()` gives `NULL`. A program
whose pack may grow that large checks the pointer, and copies a picture or a
font into memory of its own; the Tcl commands `romfs` do so themselves. Two
packs in two partitions, opened one at a time, are another way.

Of a quad flash larger than 16 MB only the first 16 MB are mapped, unless
`CONFIG_BOOTLOADER_CACHE_32BIT_ADDR_QUAD_FLASH` of ESP-IDF is set. A pack that
reaches past them is read in pieces too, with a warning.

## Flash encryption

With flash encryption on, mark the partition of the pack `encrypted` in the
partition table:

```
res,      data, undefined, ,       1M,     encrypted
```

The chip decrypts everything it maps, whatever the table says, so plain bytes
come out of the mapping as garbage. `dgx_romfs_open_partition()` compares the
start and the end of the mapping with what it reads from the partition. If they
differ, it takes the mapping away and returns `ESP_OK`, with a warning in the
log that says what to do. The pack of a partition without the mark is then read in
pieces, as one that does not fit into the window.

After the mark is added, write both the partition table and the pack again: a
marked partition is decrypted when it is read as well, so a pack left there as
plain bytes does not open.

## On the computer

`dgx_romfs.h` works in a program built for the computer too, and the same code
opens the same pack. Partitions do not exist there, so
`dgx_romfs_open_partition("res", &res)` reads the file `res.romfs` from the
directory named by the environment variable `DGX_ROMFS_DIR`, or from the
current one if it is not set. The pack is read whole into memory, so
`dgx_romfs_data()` works as on the board. `dgx_romfs_install()` writes that
file: first beside it, as `res.romfs.new`, which takes the name `res.romfs` when
it is whole.

**The linux target of ESP-IDF.** The build makes the pack in the same place,
and needs no partition table for it:

```sh
idf.py --preview set-target linux
idf.py build
DGX_ROMFS_DIR=build/dgx_romfs ./build/<project>.elf
```

What else a project for this target needs is in
[The linux target of ESP-IDF](host-window-en.md#the-linux-target-of-esp-idf-host-esp-idf).

**A build without ESP-IDF**, by `host/dgx_host.mk`; see
[Host tests](development-en.md#host-tests). The sources are in
`DGX_HOST_SRCS`, and the pack is made by the tool:

```make
include components/dgx/host/dgx_host.mk

build/res.romfs: $(shell find res)
	@mkdir -p $(@D)
	python3 $(DGX_ROOT)/tools/dgx_romfs.py pack res $@ --volume res
```

Pictures of a file of needs go into that pack with
`--list pictures:res:build/dgx_images/dgx_images-files.txt`, where the list is
the one `dgx_images.py build` writes; see
[Needs in a file](pictures-en.md#needs-in-a-file). Only the needs with
`ROMFS res`, the partition named in `--list`, are taken; the others are left out
without a message.

## An SD card

The image from `build/dgx_romfs/` works as an ordinary file as well:

```c
esp_err_t err = dgx_romfs_open_file("/sdcard/res.rom", &res);
```

One file is copied to the card in place of many, and it is checked whole by
`dgx_romfs_verify()`. The file stays open until `dgx_romfs_close()`, and its
contents are read by `dgx_romfs_read()`. A pack that is needed in memory is
read there whole and opened by `dgx_romfs_open_memory()`. To take the pack of
the card into a partition, where it is read in place and works without the card,
see [Updating the pack from the program](#updating-the-pack-from-the-program).

The name is `res.rom` because FAT without long file names, the default of
ESP-IDF 5, takes at most three letters after the point; with
`CONFIG_FATFS_LFN_HEAP=y` the file may keep the name `res.romfs`. The card has
to be formatted as FAT32: exFAT, with which cards of 64 GB and more are sold, is
not read by ESP-IDF.

A reset of the chip leaves the card its power. When it comes while the program
reads the card, the card on SPI goes on with the block of 512 bytes it was
sending, and at the next start `esp_vfs_fat_sdspi_mount()` takes these bytes for
answers: it returns `ESP_ERR_NOT_SUPPORTED`, `ESP_ERR_INVALID_CRC` or another
error, not always the same. That is not an empty slot, which gives
`ESP_ERR_TIMEOUT`. `dgx_sdspi_recover()` of `bus/dgx_sdspi_esp32.h` frees the
bus: it lets the card finish the block, and does not touch its files. Call it
after a failed mount, then mount again:

```c
esp_err_t err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &device, &mount, &card);
if (err != ESP_OK) {
    dgx_sdspi_recover(SPI3_HOST, PIN_CS);
    err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &device, &mount, &card);
}
```

## The tool by hand

The build calls `tools/dgx_romfs.py`, which needs only Python 3.8 or later. By
hand:

```sh
python3 tools/dgx_romfs.py pack res res.romfs --volume res --version 1.4 --align 64 --program "panel43 2"
python3 tools/dgx_romfs.py list res.romfs         # the offset, size and path of every file
python3 tools/dgx_romfs.py extract res.romfs out  # the files, into the directory out
python3 tools/dgx_romfs.py check res.romfs        # says nothing and exits with 0 if the pack is whole
```

`pack - res.romfs --add texts/help.txt=help.txt` makes a pack without a
directory, of the files named one by one. `--program` takes the name and the
number of the program as one word, in quotes. `--max <bytes>` refuses a pack
larger than that.

`check` also takes a dump of a partition, where other bytes follow the pack. It
answers whether what is in the flash is whole:

```sh
python3 $IDF_PATH/components/partition_table/parttool.py --port /dev/ttyUSB0 \
        read_partition --partition-name res --output res.bin
python3 tools/dgx_romfs.py check res.bin
python3 tools/dgx_romfs.py list res.bin
```

Linux mounts the image, so its files can be looked at as any others:
`sudo mount -o loop -t romfs res.romfs /mnt`.

## The format

The image is romfs as Linux reads it and `genromfs` writes it: the format is
described in [romfs.txt](https://github.com/chexum/genromfs/blob/master/romfs.txt)
of genromfs. DGX reads the images of `genromfs` too. They have no version, no
CRC32 and an alignment of 16; links and devices in them are passed over.

The image starts with `-rom1fs-`, and its size is in the 4 bytes at offset 8.
All numbers are big-endian. The size of a pack made by DGX is a multiple of
1024. `genromfs` writes the size up to the end of the last file, and the zeros
that pad its image to 1024 bytes follow it.

Right after the image, at the offset its size gives, `tools/dgx_romfs.py` puts
a block of its own, which romfs readers do not look at.

Table 6. The block after the image

| Bytes | What they hold |
| --- | --- |
| 8 | `dgxromfs` |
| 4 | the length of the block, all of it, from `dgxromfs` to the CRC32 |
| fields | each: a tag, 2 bytes; the length of its value, 2 bytes; the value, padded with zeros to a multiple of 4 |
| 4 | the CRC32 of everything before it, the image and the block, as `zlib.crc32()` of Python and `esp_rom_crc32_le(0, ...)` of the chip compute it |

Table 7. The fields of the block

| Tag | Value |
| --- | --- |
| 1 | the version, UTF-8; no field if the pack has none |
| 2 | the alignment of the data of files, 4 bytes |
| 3 | the program the pack is made for: its number, 4 bytes, then its name, 1 to 31 bytes; no field if the pack names none |

A reader skips a tag it does not know. The block of an example pack, of version
1.4 with an alignment of 64, made for the program panel43 of number 2; the CRC32
depends on the files:

```
64 67 78 72 6f 6d 66 73  dgxromfs
00 00 00 30              48 bytes
00 01 00 03 31 2e 34 00  tag 1, 3 bytes, "1.4" and a zero
00 02 00 04 00 00 00 40  tag 2, 4 bytes, 64
00 03 00 0b 00 00 00 02  tag 3, 11 bytes: 2,
70 61 6e 65 6c 34 33 00  "panel43" and a zero
ed 97 a0 dc              CRC32
```

## Limits

Table 8. The most a pack takes

| What | Limit |
| --- | --- |
| the name of a file or a directory | 127 bytes of UTF-8 |
| a path | 255 bytes |
| the name of the volume | 31 bytes |
| the version | 63 bytes |
| the name of the program | 31 bytes |
| the pack in a partition | the size of the partition |
| the pack in a file, on a chip | less than 2 GB |

The files of a pack are not changed one by one: a new pack replaces the whole of
the old one. They are not compressed, so that they can be read in place.

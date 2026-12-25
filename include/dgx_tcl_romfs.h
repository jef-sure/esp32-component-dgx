#pragma once
/*
 * dgx_tcl_romfs.h: the commands romfs of the Tcl interpreter, which give scripts the files of a pack, dgx_romfs.h.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *     romfs picture pack path          a picture of a .dgxi file, for dgx image draw and the rest of dgx image
 *     romfs font pack path             a font of a .dgxf file, for -font of dgx text draw, dgx text size and dgx chart axis
 *     romfs jpeg pack path             a JPEG picture, for dgx jpeg
 *     romfs read pack path ?-bytes?    the file as a text, which must be UTF-8, or as a value of bytes
 *     romfs list pack ?path?           the names of a directory, the root without a path, directories ending in /
 *     romfs exists pack path           1 for a file or a directory of the pack, else 0
 *     romfs size pack path             the bytes of a file
 *
 * The program opens the pack and lends it to the scripts:
 *
 *     static dgx_romfs_t res;
 *     if (dgx_romfs_open_partition("res", &res) == ESP_OK)
 *         dgx_tcl_ref_add(&tcl, "&res", &dgx_tcl_romfs_pack_type, &res);
 *
 * A path goes to dgx_romfs_find() as it is, so its rules for "/", "." and ".." are those of dgx_romfs.h; one that is
 * refused there, one longer than 255 bytes and one with a NUL are errors, as are a file that is not there, a directory
 * where a file is wanted, a file that is no picture or no font, and a source that does not give its bytes. The names of
 * romfs list come in the order of the pack.
 *
 * A picture and a font are references: they are let go with their last value, and with the interpreter. A font a chart
 * draws an axis with stays until the chart takes another font or is let go. Their memory is the drawing memory,
 * dgx_tcl_draw_memory(): a record of a picture, a record and dgx_font_file_memory() bytes of a font, and from a source
 * that is not mapped a copy of the file too. Without drawing memory a script takes neither. A text and bytes of romfs
 * read are values of the interpreter, read into its memory.
 *
 * The pack, its source and the bytes of its image must stay in place as long as the interpreter and whatever a script
 * took from it: pictures and fonts read them where they lie. So must the bytes of a module loaded from a mapped pack,
 * which dgx_tcl_load() reads where it lies: they stay at an address divisible by 4 as long as the interpreter lives,
 * since a module is never unloaded.
 *
 * In a build that compiles scripts, dgx_tcl_need() of ESP-IDF, dgx_tcl_init() adds the set when the scripts call one
 * of its commands. A program without needs adds it itself, dgx_tcl_add_commands() of dgx_tcl_romfs_commands, declared
 * in the header the build makes, dgx_romfs_tcl.h.
 */
#include "dgx_romfs.h"
#include "dgx_tcl.h"

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/**
 * @brief The references to packs, &res: for dgx_tcl_ref_add(), with a pack dgx_romfs_open_*() has opened, which lives
 * as long as the interpreter and whatever a script took from it.
 */
extern const dgx_tcl_type_t dgx_tcl_romfs_pack_type;

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

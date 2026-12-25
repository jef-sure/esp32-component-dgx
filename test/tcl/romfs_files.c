/*
 * romfs_files.c
 *
 *  The files of the pack of test_tcl_romfs, written into the directory given: a file of pictures laid out by
 *  test/images/dgxi_make.h, the font TerminusTTFMedium12 as a .dgxf file by font2c, and texts.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <sys/stat.h>

#include "dgxf_font.h"
#include "fonts/TerminusTTFMedium12.h"
#include "../host/test_jpeg_files.h"
#include "../images/dgxi_make.h"

static int write_file(const char *dir, const char *name, const void *data, size_t size)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    const int bad = size && fwrite(data, 1, size, f) != size;
    return fclose(f) || bad;
}

static int write_text(const char *dir, const char *name, const char *text)
{
    return write_file(dir, name, text, strlen(text));
}

int main(int argc, char *argv[])
{
    static const dgxi_spec_t icon = {.bits = 4, .kind = DGX_IMAGE_FILE_INDEXED, .count = 2, .w = {12, 5}, .h = {9, 4}, .colors = 2};
    static uint8_t           bytes[4096];
    char                     path[512], why[160];
    if (argc != 2) return 2;
    for (int i = 0; i < 3; ++i) {
        snprintf(path, sizeof path, "%s/%s", argv[1], i == 0 ? "pictures" : i == 1 ? "fonts" : "texts");
        mkdir(path, 0777);
    }
    static const char big[60000];
    if (write_file(argv[1], "texts/big.bin", big, sizeof big)) return 1;
    if (write_file(argv[1], "pictures/card.jpg", jpeg_420, sizeof jpeg_420)) return 1;
    const uint32_t size = dgxi_make(&icon, bytes);
    /* the colors of its two entries, after the head and the table of two pictures, bright on a black screen */
    bytes[96] = 255, bytes[101] = 255;
    if (write_file(argv[1], "pictures/icon.dgxi", bytes, size)) return 1;
    snprintf(path, sizeof path, "%s/fonts/f.dgxf", argv[1]);
    FILE *f = fopen(path, "wb");
    if (!f || dgxf_of_font(&TerminusTTFMedium12, "name: TerminusTTFMedium12\n", f, why, sizeof why) || fclose(f)) return 1;
    /* a text with characters of two bytes, one with a NUL inside, an empty one, and bytes that are no UTF-8 */
    return write_text(argv[1], "texts/help.txt", "Привет, DGX!\n") || write_file(argv[1], "texts/nul.txt", "a\0b", 3) ||
           write_file(argv[1], "texts/empty.txt", "", 0) || write_text(argv[1], "texts/пример.txt", "имя") || write_file(argv[1], "texts/bad.txt", "ok \xc3(", 5) ||
           write_file(argv[1], "texts/surrogate.txt", "\xed\xa0\x80", 3);
}

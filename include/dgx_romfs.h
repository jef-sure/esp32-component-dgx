#pragma once
/*
 * dgx_romfs.h: a pack of files, a romfs image, read in place.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * tools/dgx_romfs.py packs a directory into a romfs image with a block of service fields after it: the version of the
 * pack, the program it is made for, the alignment of the data of its files and the CRC32 of all of it. A program opens
 * the image where it lies and takes its files by path:
 *
 *     dgx_romfs_t      res;
 *     dgx_romfs_file_t file;
 *     if (dgx_romfs_open_memory(data, size, &res) == ESP_OK && dgx_romfs_find(&res, "icons/wifi.dgxi", &file) == ESP_OK)
 *         draw(dgx_romfs_data(&res, &file), file.size);
 *
 * Nothing is allocated to read a pack: the structures live where the caller keeps them. The bytes come from a source:
 * memory, a file, a partition of the flash or a read function of the program. A mapped one, memory or a mapped
 * partition, gives pointers into itself, dgx_romfs_data(); any source gives pieces, dgx_romfs_read().
 *
 * Several tasks may read a mapped pack, or one of a partition, at once, each with a dgx_romfs_dir_t of its own. A pack
 * of a file shares one position in it, so one task at a time uses it; a source of the program allows what its read
 * function allows. No task uses a pack while another closes it.
 *
 * A path is names divided by "/", as "d/b.bin", UTF-8, at most 255 bytes. One "/" at the start is allowed, "" and "/"
 * are the directory of the pack itself, and a "/" at the end is allowed for a directory only. "." and "..", an empty
 * name and a longer path are refused with ESP_ERR_INVALID_ARG.
 *
 * The image is not trusted: every offset and length of it is held to its bounds and every header to its sum before it
 * is used. A damaged image gives ESP_ERR_INVALID_CRC for a wrong sum, ESP_ERR_INVALID_SIZE for what reaches out of
 * the image, turns a list back or is cut short, with the reason in the log. The CRC32 of the whole image is checked by
 * dgx_romfs_verify() alone, when the program wants it.
 *
 * An image made by genromfs, without the block and with its names in no order, is read too. It holds files and
 * directories; an entry of another kind, a link or a device, is passed over.
 *
 * A program that updates its pack, from an SD card or from the network, writes the new one into the partition by
 * dgx_romfs_install().
 *
 * The code of this file is in sources of its own: a program that does not call it does not carry it.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/** Bytes of a source of the program. An ESP_ERR_NOT_FOUND or ESP_ERR_INVALID_ARG of its read is given on as ESP_FAIL. */
typedef struct {
    uint32_t    size;   /**< bytes the source holds, the image and whatever follows it */
    const void *mapped; /**< all of it in the address space, or NULL */
    esp_err_t (*read)(void *ctx, uint32_t offset, void *buf, size_t n); /**< used when mapped is NULL; reads n bytes within size */
    void       *ctx;    /**< for read */
} dgx_romfs_source_t;

/**
 * An open pack. The fields are the reader's own. While it is open it is neither copied nor moved: a dgx_romfs_dir_t points
 * to it, and closing two copies would release the same mapping or file twice.
 */
typedef struct dgx_romfs_t {
    dgx_romfs_source_t source;
    uint32_t           size, root, align; /* image size, first header of the root, alignment (16 without a block) */
    uint32_t           block;             /* offset of the block, 0 for none */
    char               volume[32], version[64]; /* version "" without one */
    char               program[32];       /* what the pack is made for, "" for nothing named */
    uint32_t           program_number;
    uint32_t           end;               /* bytes of the image and its block */
    void (*release)(struct dgx_romfs_t *fs); /* what close() calls, set by what took something at open; NULL for nothing */
    uintptr_t own;                         /* what it releases: a FILE *, a mapping or a copy of a partition */
} dgx_romfs_t;

/** A file or a directory of a pack, as dgx_romfs_find() gives it. */
typedef struct {
    uint32_t offset, size; /**< where the data lies in the image and its bytes; size is 0 for a directory */
    bool     is_dir;
} dgx_romfs_file_t;

/** A directory being listed. The fields are the reader's own. */
typedef struct {
    const dgx_romfs_t *fs;
    uint32_t           next;
    char               name[256];
} dgx_romfs_dir_t;

/** An entry of a directory. */
typedef struct {
    const char      *name; /**< in the dgx_romfs_dir_t, until the next dgx_romfs_next() */
    uint32_t         size;
    bool             is_dir;
    dgx_romfs_file_t file; /**< for dgx_romfs_data() and dgx_romfs_read() */
} dgx_romfs_entry_t;

/**
 * @brief Open a pack that lies in memory.
 * @param data The image; it lives as long as the pack is used. Its address is a multiple of the alignment the pack was
 *             made with, 16 for an image without a block.
 * @param size Bytes of the buffer, the image, its block and anything after them.
 * @param fs   Out: the pack; all zeros after an error.
 * @return ESP_OK; ESP_ERR_INVALID_ARG for a NULL argument, an address not aligned or bytes that are not a romfs image;
 *         ESP_ERR_INVALID_CRC for a wrong sum of the first 512 bytes; ESP_ERR_INVALID_SIZE for an image or a block
 *         that is cut short or says what cannot be.
 */
esp_err_t dgx_romfs_open_memory(const void *data, size_t size, dgx_romfs_t *fs);

/**
 * @brief Open a pack of a source of the program.
 * @param source The source; it is copied, and the bytes it gives live as long as the pack is used.
 * @param fs     Out: the pack; all zeros after an error.
 * @return As dgx_romfs_open_memory(), or the error of source->read.
 */
esp_err_t dgx_romfs_open_source(const dgx_romfs_source_t *source, dgx_romfs_t *fs);

/**
 * @brief Open a pack that is a file, by stdio: of an SD card, or of the computer.
 *
 * The file is never mapped: dgx_romfs_data() gives NULL, and its bytes are read by dgx_romfs_read(). It stays open
 * until dgx_romfs_close(). The stdio of a chip cannot tell the size of a file of 2 GB and more, so such a file is not
 * opened there.
 *
 * @return As dgx_romfs_open_memory(); ESP_ERR_NOT_FOUND if there is no such file, ESP_ERR_INVALID_ARG for a directory,
 *         ESP_ERR_INVALID_SIZE for a file of more than 4 GB or one that is shorter than it was, ESP_FAIL if the file
 *         cannot be opened or read.
 */
esp_err_t dgx_romfs_open_file(const char *path, dgx_romfs_t *fs);

/**
 * @brief Open the pack of a data partition of the flash, by its label.
 *
 * The image and its block are mapped, not the rest of the partition, so dgx_romfs_data() gives the data of a file in
 * the flash. If the mapping fails, as when the pack is larger than the window of the chip for data, a warning goes to
 * the log and the pack is read in pieces: dgx_romfs_data() gives NULL, dgx_romfs_read() works.
 *
 * With flash encryption on, mark the partition "encrypted" in the partition table to have it mapped. Everything mapped is
 * decrypted, so the plain bytes of a partition without the mark cannot be used mapped: such a pack is read in pieces too,
 * with a warning.
 *
 * Open a partition once, and use that dgx_romfs_t everywhere: ESP-IDF maps a page of the flash, 64 KB, once, so a second
 * open gets the addresses of the first, and closing the first takes them from both. The same holds for two partitions
 * that lie within one page.
 *
 * On the computer and on the linux target of ESP-IDF the partition is the file <label>.romfs of the directory named by
 * the environment variable DGX_ROMFS_DIR, or of the current one without it. The image and its block are read whole
 * into allocated memory, which dgx_romfs_close() frees, and dgx_romfs_data() works as on a mapped partition.
 *
 * @return As dgx_romfs_open_memory(), also for a partition that is erased or holds something else; ESP_ERR_NOT_FOUND if
 *         there is no such partition, or the error of reading it. On the computer: the errors of dgx_romfs_open_file(),
 *         ESP_ERR_NO_MEM, and ESP_ERR_INVALID_ARG for a name too long for a path.
 */
esp_err_t dgx_romfs_open_partition(const char *label, dgx_romfs_t *fs);

/** @brief Release what opening the pack took and clear *fs; the pack is not used after it. A second call does nothing. */
void dgx_romfs_close(dgx_romfs_t *fs);

/** @brief The name of the volume, of at most 31 bytes: a longer one of another packer is cut. */
const char *dgx_romfs_volume(const dgx_romfs_t *fs);

/** @brief The version of the pack from its block, or NULL if it has none. */
const char *dgx_romfs_version(const dgx_romfs_t *fs);

/**
 * @brief The program the pack is made for, from its block: the name and the number the pack was made with.
 *
 * The name tells one kind of device from another, and the number what a pack needs of the program: a program takes a
 * pack of its own name whose number is not above its own. DGX compares neither, the program does:
 *
 *     uint32_t    number;
 *     const char *name = dgx_romfs_program(&res, &number);
 *     if (name && !strcmp(name, "panel43") && number <= 2) run(&res);
 *
 * @param number Out: the number, 0 if the pack names no program; may be NULL.
 * @return The name, of 1 to 31 bytes, or NULL if the pack names none.
 */
const char *dgx_romfs_program(const dgx_romfs_t *fs, uint32_t *number);

/** @brief The bytes of the pack, its image and its block, which dgx_romfs_verify() reads; 0 for a pack not open. */
uint32_t dgx_romfs_size(const dgx_romfs_t *fs);

/**
 * @brief Check the CRC32 of the image and its block: all of it is read.
 * @return ESP_OK; ESP_ERR_INVALID_CRC if the bytes are not those packed; ESP_ERR_NOT_SUPPORTED for an image without a
 *         block, which has no CRC32: one of genromfs, or a pack written in part, whose block was not reached;
 *         ESP_ERR_INVALID_ARG for a pack that is not open, or the error of the source.
 */
esp_err_t dgx_romfs_verify(const dgx_romfs_t *fs);

/**
 * @brief The CRC32 the pack carries at its end, as it was written there: nothing is computed.
 *
 * It tells one pack from another without reading either whole: two packs dgx_romfs_verify() takes, of one
 * dgx_romfs_size() and one CRC32, are the same pack.
 *
 * @param crc Out: the CRC32.
 * @return ESP_OK; ESP_ERR_NOT_SUPPORTED for an image without a block, which has none; ESP_ERR_INVALID_ARG for a pack
 *         that is not open or a NULL argument, or the error of the source.
 */
esp_err_t dgx_romfs_crc32(const dgx_romfs_t *fs, uint32_t *crc);

/**
 * @brief Told by dgx_romfs_install() as it goes: @p done bytes of @p total are written. Called first with 0, when the
 * old pack is about to be erased, and last with done equal to total. It runs in the task that installs.
 */
typedef void (*dgx_romfs_progress_t)(void *ctx, uint32_t done, uint32_t total);

/**
 * @brief Write an open pack into the data partition of a label, in place of what is there.
 *
 * The pack is of any source, a file of an SD card for example, and has a block. All of it is checked first, by
 * dgx_romfs_verify(), and until that is done and the partition is known to hold it, the partition is not touched. Then
 * the old pack is erased and the new one written, its first 512 bytes last, and what is written is read back and
 * checked. So a write cut short, by a loss of power or a card pulled out, leaves a partition that does not open, or
 * one dgx_romfs_verify() refuses: a program that checks its pack at every start never runs half of one, and installs
 * it again.
 *
 * Before the call the program closes the pack of that partition and lets go of whatever it took from it: pictures,
 * fonts and the interpreter with modules read them where they lie. The pack to be written is not one of that partition
 * itself. While it runs, 4 KB are taken from the heap.
 *
 * On the computer and on the linux target of ESP-IDF the pack is written beside the file that stands for the partition,
 * as <label>.romfs.new, and takes its name when it is whole.
 *
 * @param pack     The new pack, open; it stays open.
 * @param label    The label of the partition.
 * @param progress Told of the bytes written, or NULL.
 * @param ctx      Passed to progress.
 * @return ESP_OK, the partition holding the pack, for dgx_romfs_open_partition(). With the partition as it was: the error
 *         of dgx_romfs_verify(), ESP_ERR_NOT_FOUND if there is no such partition, ESP_ERR_INVALID_SIZE if the pack is
 *         larger, ESP_ERR_NOT_ALLOWED if the partition is marked "readonly" in the partition table, ESP_ERR_NO_MEM,
 *         ESP_ERR_INVALID_ARG for a NULL label. ESP_FAIL for every failure of the source or of the flash once the old
 *         pack is being erased, the partition holding no pack then; the log has the error behind it. A source that
 *         gives ESP_FAIL itself may give it while the pack is checked, before that.
 */
esp_err_t dgx_romfs_install(const dgx_romfs_t *pack, const char *label, dgx_romfs_progress_t progress, void *ctx);

/**
 * @brief Find a file or a directory.
 * @return ESP_OK; ESP_ERR_NOT_FOUND if there is none; ESP_ERR_INVALID_ARG for a path that is not one, or a "/" at the
 *         end of the path of a file; ESP_ERR_INVALID_CRC or ESP_ERR_INVALID_SIZE for a damaged image, or the error of
 *         the source.
 */
esp_err_t dgx_romfs_find(const dgx_romfs_t *fs, const char *path, dgx_romfs_file_t *file);

/**
 * @brief The data of a file where it lies, file->size bytes, at a multiple of the alignment of the pack.
 * @return The data; NULL if the source is not mapped, file is a directory, or its range does not lie inside the image.
 */
const void *dgx_romfs_data(const dgx_romfs_t *fs, const dgx_romfs_file_t *file);

/**
 * @brief Read n bytes of a file from offset.
 * @return ESP_OK; ESP_ERR_INVALID_SIZE, nothing read, if offset + n is past the end of the file; ESP_ERR_INVALID_ARG
 *         for a directory or a file whose range does not lie inside the image; or the error of the source.
 */
esp_err_t dgx_romfs_read(const dgx_romfs_t *fs, const dgx_romfs_file_t *file, uint32_t offset, void *buf, size_t n);

/**
 * @brief Begin to list a directory, for dgx_romfs_next().
 * @return As dgx_romfs_find(), and ESP_ERR_INVALID_ARG for the path of a file.
 */
esp_err_t dgx_romfs_dir(const dgx_romfs_t *fs, const char *path, dgx_romfs_dir_t *dir);

/**
 * @brief The next entry of a directory, in the order of the image; "." and ".." are not given.
 * @return ESP_OK; ESP_ERR_NOT_FOUND at the end; ESP_ERR_INVALID_ARG for a directory not opened by dgx_romfs_dir();
 *         ESP_ERR_INVALID_CRC or ESP_ERR_INVALID_SIZE for a damaged image, or the error of the source.
 */
esp_err_t dgx_romfs_next(dgx_romfs_dir_t *dir, dgx_romfs_entry_t *entry);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

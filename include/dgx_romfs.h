#pragma once
/*
 * dgx_romfs.h: a pack of files, a romfs image, read in place.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * tools/dgx_romfs.py packs a directory into a romfs image with a block of service fields after it: the version of the
 * pack, the alignment of the data of its files and the CRC32 of all of it. A program opens the image where it lies and
 * takes its files by path:
 *
 *     dgx_romfs_t      res;
 *     dgx_romfs_file_t file;
 *     if (dgx_romfs_open_memory(data, size, &res) == ESP_OK && dgx_romfs_find(&res, "icons/wifi.dgxi", &file) == ESP_OK)
 *         draw(dgx_romfs_data(&res, &file), file.size);
 *
 * Nothing is allocated: the structures live where the caller keeps them. The bytes come from a source. A mapped one,
 * memory, gives pointers into itself, dgx_romfs_data(); any source gives pieces, dgx_romfs_read().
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
 * The code of this file is in a source of its own: a program that does not call it does not carry it.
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

/** Bytes of a source of the program. */
typedef struct {
    uint32_t    size;   /**< bytes the source holds, the image and whatever follows it */
    const void *mapped; /**< all of it in the address space, or NULL */
    esp_err_t (*read)(void *ctx, uint32_t offset, void *buf, size_t n); /**< used when mapped is NULL; reads n bytes within size */
    void       *ctx;    /**< for read */
} dgx_romfs_source_t;

/** An open pack. The fields are the reader's own. */
typedef struct dgx_romfs {
    dgx_romfs_source_t source;
    uint32_t           size, root, align; /* image size, first header of the root, alignment (16 without a block) */
    uint32_t           block;             /* offset of the block, 0 for none */
    char               volume[32], version[64]; /* version "" without one */
    uint8_t            kind;
    uintptr_t          own[2]; /* what close() releases: partition map, FILE * */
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

/** @brief Release what opening the pack took; the pack is not used after it. */
void dgx_romfs_close(dgx_romfs_t *fs);

/** @brief The name of the volume, of at most 31 bytes: a longer one of another packer is cut. */
const char *dgx_romfs_volume(const dgx_romfs_t *fs);

/** @brief The version of the pack from its block, or NULL if it has none. */
const char *dgx_romfs_version(const dgx_romfs_t *fs);

/**
 * @brief Check the CRC32 of the image and its block: all of it is read.
 * @return ESP_OK; ESP_ERR_INVALID_CRC if the bytes are not those packed; ESP_ERR_NOT_SUPPORTED for an image without a
 *         block, which has no CRC32; ESP_ERR_INVALID_ARG for a pack that is not open, or the error of the source.
 */
esp_err_t dgx_romfs_verify(const dgx_romfs_t *fs);

/**
 * @brief Find a file or a directory.
 * @return ESP_OK; ESP_ERR_NOT_FOUND if there is none; ESP_ERR_INVALID_ARG for a path that is not one, or a "/" at the
 *         end of the path of a file; ESP_ERR_INVALID_CRC or ESP_ERR_INVALID_SIZE for a damaged image, or the error of
 *         the source.
 */
esp_err_t dgx_romfs_find(const dgx_romfs_t *fs, const char *path, dgx_romfs_file_t *file);

/**
 * @brief The data of a file where it lies, file->size bytes, at a multiple of the alignment of the pack.
 * @return The data; NULL if the source is not mapped, or file is a directory or not one of this pack.
 */
const void *dgx_romfs_data(const dgx_romfs_t *fs, const dgx_romfs_file_t *file);

/**
 * @brief Read n bytes of a file from offset.
 * @return ESP_OK; ESP_ERR_INVALID_SIZE, nothing read, if offset + n is past the end of the file; ESP_ERR_INVALID_ARG
 *         for a directory or a file that is not one of this pack; or the error of the source.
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

/*
 * romfs_partition.c: the pack of a partition of the flash, see dgx_romfs.h; on the computer and on the linux target of
 * ESP-IDF, a file that stands for the partition.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#include "dgx_romfs.h"

#include <string.h>

#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "DGX ROMFS";

#if defined(ESP_PLATFORM) && !CONFIG_IDF_TARGET_LINUX

#include "esp_partition.h"

static esp_err_t read_partition(void *ctx, uint32_t offset, void *buf, size_t n)
{
    return esp_partition_read(ctx, offset, buf, n);
}

/*
 * Whether the bytes mapped are those esp_partition_read() gives. With flash encryption on, the flash cache decrypts
 * everything it maps, and esp_partition_read() only a partition marked "encrypted" in the partition table, so a pack
 * written as plain bytes into one without the mark is read as it is and mapped as garbage. The first 16 bytes answer for
 * the whole mapping: the cache decrypts all of it or nothing, and each 16 bytes by themselves, by the key and their
 * address, so a mapping that is right at its start and garbage further on does not occur.
 */
static bool mapped_as_read(const esp_partition_t *part, const void *data)
{
    uint8_t start[16];
    return esp_partition_read(part, 0, start, sizeof start) == ESP_OK && !memcmp(data, start, sizeof start);
}

static void release_map(dgx_romfs_t *fs) { esp_partition_munmap((esp_partition_mmap_handle_t)fs->own); }

esp_err_t dgx_romfs_open_partition(const char *label, dgx_romfs_t *fs)
{
    if (!fs) return ESP_ERR_INVALID_ARG;
    *fs = (dgx_romfs_t){0};
    if (!label) return ESP_ERR_INVALID_ARG;
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, label);
    if (!part) {
        ESP_LOGE(TAG, "no data partition \"%s\"", label);
        return ESP_ERR_NOT_FOUND;
    }
    /* first read in pieces: that checks the image and finds where its block ends */
    const dgx_romfs_source_t pieces = {.size = part->size, .read = read_partition, .ctx = (void *)part};
    esp_err_t                err    = dgx_romfs_open_source(&pieces, fs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "partition \"%s\" holds no pack that opens: %s", label, esp_err_to_name(err));
        return err;
    }

    const uint32_t              size = fs->end;
    const void                 *data;
    esp_partition_mmap_handle_t handle;
    err = esp_partition_mmap(part, 0, size, ESP_PARTITION_MMAP_DATA, &data, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "partition \"%s\": %u bytes are not mapped (%s), the files are read in pieces and dgx_romfs_data() gives NULL",
                 label, (unsigned)size, esp_err_to_name(err));
        return ESP_OK;
    }
    if (!mapped_as_read(part, data)) {
        esp_partition_munmap(handle);
        ESP_LOGW(TAG, "partition \"%s\": the mapped bytes are not those read, the files are read in pieces and dgx_romfs_data() gives NULL. "
                      "Probably flash encryption is on and the partition is not marked \"encrypted\" in the partition table: mark it, "
                      "then write the table and the pack again",
                 label);
        return ESP_OK;
    }
    /* the image was checked as it was read, and the same bytes are mapped; a partition starts at a multiple of 4096, the
       most a pack is aligned to */
    fs->source  = (dgx_romfs_source_t){.size = size, .mapped = data};
    fs->release = release_map;
    fs->own     = (uintptr_t)handle;
    return ESP_OK;
}

#else

#include <stdio.h>
#include <stdlib.h>

enum { PARTITION_ALIGN = 4096 }; /* a partition of a chip starts at a multiple of it, the most a pack is aligned to */

static void release_copy(dgx_romfs_t *fs) { free((void *)fs->own); }

esp_err_t dgx_romfs_open_partition(const char *label, dgx_romfs_t *fs)
{
    if (!fs) return ESP_ERR_INVALID_ARG;
    *fs = (dgx_romfs_t){0};
    if (!label) return ESP_ERR_INVALID_ARG;
    const char *dir = getenv("DGX_ROMFS_DIR");
    char        path[1024];
    const int   length = snprintf(path, sizeof path, "%s/%s.romfs", dir && *dir ? dir : ".", label);
    if (length < 0 || (size_t)length >= sizeof path) {
        ESP_LOGE(TAG, "the path of partition \"%.32s\" is too long", label);
        return ESP_ERR_INVALID_ARG;
    }
    dgx_romfs_t file;
    esp_err_t   err = dgx_romfs_open_file(path, &file);
    if (err != ESP_OK) return err;

    /* the image and its block, what a chip maps, at an address as that of a partition */
    const uint32_t size = file.end;
    uint8_t       *raw  = malloc((size_t)size + PARTITION_ALIGN - 1);
    if (!raw) {
        ESP_LOGE(TAG, "no memory for the %u bytes of \"%s\"", (unsigned)size, path);
        dgx_romfs_close(&file);
        return ESP_ERR_NO_MEM;
    }
    uint8_t *data = raw + (PARTITION_ALIGN - (uintptr_t)raw % PARTITION_ALIGN) % PARTITION_ALIGN;
    err           = file.source.read(file.source.ctx, 0, data, size);
    dgx_romfs_close(&file);
    if (err == ESP_OK) err = dgx_romfs_open_memory(data, size, fs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "\"%s\" is not read: %s", path, esp_err_to_name(err));
        free(raw);
        return err;
    }
    fs->release = release_copy;
    fs->own = (uintptr_t)raw;
    return ESP_OK;
}

#endif

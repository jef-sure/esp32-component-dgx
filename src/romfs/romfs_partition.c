/*
 * romfs_partition.c: the pack of a partition of the flash, opened and written, see dgx_romfs.h; on the computer and on
 * the linux target of ESP-IDF, a file that stands for the partition.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#include "dgx_romfs.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "DGX ROMFS";

enum { PIECE = 4096 }; /* of a pack being installed: read, then written */

/* n bytes of the pack being installed, from offset */
static esp_err_t take(const dgx_romfs_t *pack, uint32_t offset, uint8_t *buf, uint32_t n)
{
    if (pack->source.mapped) {
        memcpy(buf, (const uint8_t *)pack->source.mapped + offset, n);
        return ESP_OK;
    }
    return pack->source.read(pack->source.ctx, offset, buf, n);
}

#if defined(ESP_PLATFORM) && !CONFIG_IDF_TARGET_LINUX

#include "esp_partition.h"

static esp_err_t read_partition(void *ctx, uint32_t offset, void *buf, size_t n)
{
    return esp_partition_read(ctx, offset, buf, n);
}

/*
 * Whether the size bytes mapped are those esp_partition_read() gives. Two things make them differ, and comparing the first
 * 16 bytes and the last 16 finds both:
 * - With flash encryption on, the flash cache decrypts everything it maps, and esp_partition_read() only a partition
 *   marked "encrypted" in the partition table, so a pack written as plain bytes into one without the mark is read as it is
 *   and mapped as garbage. It is garbage from its first bytes on: the cache decrypts all of it or nothing, and each 16
 *   bytes by themselves, by the key and their address.
 * - The cache reaches only the first 16 MB of a quad flash, unless an option of ESP-IDF extends it, and ESP-IDF before
 *   5.5.5 maps other bytes for those past them, without an error. A pack that crosses that limit is right up to it and
 *   wrong from there to its end.
 */
static bool mapped_as_read(const esp_partition_t *part, const void *data, uint32_t size)
{
    uint8_t        bytes[16];
    const uint32_t ends[] = {0, size - sizeof bytes}; /* an image has 32 bytes at least */
    for (int i = 0; i < 2; ++i)
        if (esp_partition_read(part, ends[i], bytes, sizeof bytes) != ESP_OK ||
            memcmp((const uint8_t *)data + ends[i], bytes, sizeof bytes))
            return false;
    return true;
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
    if (!mapped_as_read(part, data, size)) {
        esp_partition_munmap(handle);
        ESP_LOGW(TAG, "partition \"%s\": the mapped bytes are not those read, the files are read in pieces and dgx_romfs_data() gives NULL. "
                      "Probably flash encryption is on and the partition is not marked \"encrypted\" in the partition table: mark it, "
                      "then write the table and the pack again. Or the pack reaches past the first 16 MB of the flash, and only those are mapped",
                 label);
        return ESP_OK;
    }
    /* the image was checked as it was read, and the same bytes are mapped; a partition of the table starts at a multiple
       of 4096, the most a pack is aligned to, though one of esp_partition_register_external() may not */
    fs->source  = (dgx_romfs_source_t){.size = size, .mapped = data};
    fs->release = release_map;
    fs->own     = (uintptr_t)handle;
    return ESP_OK;
}

enum {
    HEAD   = 512,   /* written last: the mark of a romfs image and the bytes under the sum of its volume header */
    SECTOR = 4096,  /* the least that is erased */
    BLOCK  = 65536, /* what the flash erases at once, in a fraction of the time its sectors take, at a multiple of it */
    AES    = 16,    /* what flash encryption writes at once */
};

/* n bytes of the pack from offset, a multiple of AES, written there; the end of the pack is filled up to one */
static esp_err_t write_piece(const esp_partition_t *part, const dgx_romfs_t *pack, uint32_t offset, uint32_t n, uint8_t *buf)
{
    const uint32_t  whole = (n + AES - 1) / AES * AES;
    const esp_err_t err   = take(pack, offset, buf, n);
    if (err != ESP_OK) return err;
    memset(buf + n, 0xff, whole - n);
    return esp_partition_write(part, offset, buf, whole);
}

/* the sectors of the pack erased, a block of the flash at a time, up to the byte before to; *erased are already */
static esp_err_t erase_to(const esp_partition_t *part, uint32_t to, uint32_t size, uint32_t *erased)
{
    const uint32_t room = (size + SECTOR - 1) / SECTOR * SECTOR;
    while (*erased < to) {
        const uint32_t left = BLOCK - (part->address + *erased) % BLOCK;
        const uint32_t n    = left < room - *erased ? left : room - *erased;
        const esp_err_t err = esp_partition_erase_range(part, *erased, n);
        if (err != ESP_OK) return err;
        *erased += n;
    }
    return ESP_OK;
}

/* the pack over what the partition holds; until the last write there is nothing in it that opens. The error, for the
   log, is that of the source or of the flash, whatever it is */
static esp_err_t write_pack(const esp_partition_t *part, const dgx_romfs_t *pack, uint8_t *buf, dgx_romfs_progress_t progress, void *ctx)
{
    const uint32_t size = dgx_romfs_size(pack), head = size < HEAD ? size : HEAD;
    uint32_t       erased = 0;
    if (progress) progress(ctx, 0, size);
    esp_err_t err = erase_to(part, head, size, &erased);
    for (uint32_t at = head; err == ESP_OK && at < size;) {
        const uint32_t left = PIECE - at % PIECE, n = left < size - at ? left : size - at;
        err = erase_to(part, at + n, size, &erased);
        if (err == ESP_OK) err = write_piece(part, pack, at, n, buf);
        at += n;
        if (err == ESP_OK && progress) progress(ctx, at - head, size);
    }
    if (err == ESP_OK) err = write_piece(part, pack, 0, head, buf);
    if (err != ESP_OK) return err;

    const dgx_romfs_source_t pieces = {.size = part->size, .read = read_partition, .ctx = (void *)part};
    dgx_romfs_t              written;
    err = dgx_romfs_open_source(&pieces, &written);
    if (err == ESP_OK) err = dgx_romfs_verify(&written);
    if (err != ESP_OK) {
        esp_partition_erase_range(part, 0, SECTOR); /* so that it does not open */
        ESP_LOGE(TAG, "partition \"%s\" does not hold what was written to it", part->label);
        return err;
    }
    if (progress) progress(ctx, size, size);
    return ESP_OK;
}

esp_err_t dgx_romfs_install(const dgx_romfs_t *pack, const char *label, dgx_romfs_progress_t progress, void *ctx)
{
    if (!label) return ESP_ERR_INVALID_ARG;
    esp_err_t err = dgx_romfs_verify(pack);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the pack for partition \"%s\" is not whole, the partition is left as it is: %s", label, esp_err_to_name(err));
        return err;
    }
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, label);
    if (!part) {
        ESP_LOGE(TAG, "no data partition \"%s\"", label);
        return ESP_ERR_NOT_FOUND;
    }
    if (dgx_romfs_size(pack) > part->size) {
        ESP_LOGE(TAG, "the pack is %u bytes, partition \"%s\" %u", (unsigned)dgx_romfs_size(pack), label, (unsigned)part->size);
        return ESP_ERR_INVALID_SIZE;
    }
    if (part->readonly) {
        ESP_LOGE(TAG, "partition \"%s\" is marked \"readonly\" in the partition table", label);
        return ESP_ERR_NOT_ALLOWED;
    }
    uint8_t *buf = malloc(PIECE);
    if (!buf) {
        ESP_LOGE(TAG, "no memory for the %d bytes installing a pack takes", PIECE);
        return ESP_ERR_NO_MEM;
    }
    err = write_pack(part, pack, buf, progress, ctx);
    free(buf);
    if (err == ESP_OK) return ESP_OK;
    ESP_LOGE(TAG, "partition \"%s\" is left without a pack: %s", label, esp_err_to_name(err));
    return ESP_FAIL; /* any other error says that the partition is as it was */
}

#else

#include <stdio.h>

enum { PARTITION_ALIGN = 4096 }; /* a partition of a chip starts at a multiple of it, the most a pack is aligned to */

static void release_copy(dgx_romfs_t *fs) { free((void *)fs->own); }

/* the file that stands for a partition, after the directory of DGX_ROMFS_DIR */
static esp_err_t partition_path(const char *label, char *path, size_t room)
{
    const char *dir    = getenv("DGX_ROMFS_DIR");
    const int   length = snprintf(path, room, "%s/%s.romfs", dir && *dir ? dir : ".", label);
    if (length >= 0 && (size_t)length < room) return ESP_OK;
    ESP_LOGE(TAG, "the path of partition \"%.32s\" is too long", label);
    return ESP_ERR_INVALID_ARG;
}

esp_err_t dgx_romfs_open_partition(const char *label, dgx_romfs_t *fs)
{
    if (!fs) return ESP_ERR_INVALID_ARG;
    *fs = (dgx_romfs_t){0};
    if (!label) return ESP_ERR_INVALID_ARG;
    char      path[1024];
    esp_err_t err = partition_path(label, path, sizeof path);
    if (err != ESP_OK) return err;
    dgx_romfs_t file;
    err = dgx_romfs_open_file(path, &file);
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

/* the pack as the file f, from its start */
static esp_err_t write_file(FILE *f, const dgx_romfs_t *pack, uint8_t *buf, dgx_romfs_progress_t progress, void *ctx)
{
    const uint32_t size = dgx_romfs_size(pack);
    if (progress) progress(ctx, 0, size);
    for (uint32_t at = 0; at < size;) {
        const uint32_t  n   = PIECE < size - at ? PIECE : size - at;
        const esp_err_t err = take(pack, at, buf, n);
        if (err != ESP_OK) return err;
        if (fwrite(buf, 1, n, f) != n) return ESP_FAIL;
        at += n;
        if (progress) progress(ctx, at, size);
    }
    return ESP_OK;
}

esp_err_t dgx_romfs_install(const dgx_romfs_t *pack, const char *label, dgx_romfs_progress_t progress, void *ctx)
{
    if (!label) return ESP_ERR_INVALID_ARG;
    char      path[1024], fresh[sizeof path + 4];
    esp_err_t err = dgx_romfs_verify(pack);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the pack for partition \"%.32s\" is not whole, the old one stays: %s", label, esp_err_to_name(err));
        return err;
    }
    if ((err = partition_path(label, path, sizeof path)) != ESP_OK) return err;
    snprintf(fresh, sizeof fresh, "%s.new", path);
    uint8_t *buf = malloc(PIECE);
    if (!buf) return ESP_ERR_NO_MEM;
    FILE *f = fopen(fresh, "wb");
    err     = f ? write_file(f, pack, buf, progress, ctx) : ESP_FAIL;
    if (f && fclose(f) && err == ESP_OK) err = ESP_FAIL;
    free(buf);
    if (err == ESP_OK && rename(fresh, path)) err = ESP_FAIL;
    if (err != ESP_OK) {
        if (f) remove(fresh);
        ESP_LOGE(TAG, "\"%s\" is not written: %s", fresh, esp_err_to_name(err));
        return ESP_FAIL;
    }
    return ESP_OK;
}

#endif

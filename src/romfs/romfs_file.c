/*
 * romfs_file.c: a pack that is a file, read by stdio, see dgx_romfs.h.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */
#include "dgx_romfs.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_log.h"

static const char *TAG = "DGX ROMFS";

static esp_err_t read_file(void *ctx, uint32_t offset, void *buf, size_t n)
{
    FILE *f = ctx;
    /* offset is within the size ftell() gave, so it is one of a long */
    if (fseek(f, (long)offset, SEEK_SET)) return ESP_FAIL;
    if (fread(buf, 1, n, f) == n) return ESP_OK;
    const esp_err_t err = ferror(f) ? ESP_FAIL : ESP_ERR_INVALID_SIZE; /* the end: the file is shorter than it was */
    clearerr(f);
    return err;
}

static void release_file(dgx_romfs_t *fs) { fclose((FILE *)fs->own); }

esp_err_t dgx_romfs_open_file(const char *path, dgx_romfs_t *fs)
{
    if (!fs) return ESP_ERR_INVALID_ARG;
    *fs = (dgx_romfs_t){0};
    if (!path) return ESP_ERR_INVALID_ARG;
    /* a directory opens as a file on some systems */
    struct stat st;
    if (!stat(path, &st) && S_ISDIR(st.st_mode)) {
        ESP_LOGE(TAG, "\"%s\" is a directory", path);
        return ESP_ERR_INVALID_ARG;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {
        const int why = errno;
        ESP_LOGE(TAG, "\"%s\" does not open: %s", path, strerror(why));
        return why == ENOENT || why == ENOTDIR ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    }
    esp_err_t  err  = ESP_OK;
    const long size = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    if (size < 0) {
        ESP_LOGE(TAG, "the size of \"%s\" is not told: %s", path, strerror(errno));
        err = ESP_FAIL;
    } else if ((unsigned long long)size > UINT32_MAX) {
        ESP_LOGE(TAG, "\"%s\" is larger than 4 GB", path);
        err = ESP_ERR_INVALID_SIZE;
    } else {
        const dgx_romfs_source_t source = {.size = (uint32_t)size, .read = read_file, .ctx = f};
        err                             = dgx_romfs_open_source(&source, fs);
    }
    if (err != ESP_OK) {
        fclose(f);
        return err;
    }
    fs->release = release_file;
    fs->own  = (uintptr_t)f;
    return ESP_OK;
}

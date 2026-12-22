#pragma once
/* What src/romfs/romfs_partition.c takes from esp_partition of ESP-IDF, for test_romfs_partition.c, which has the code. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum { ESP_PARTITION_TYPE_DATA = 1 } esp_partition_type_t;
typedef enum { ESP_PARTITION_SUBTYPE_ANY = 0xff } esp_partition_subtype_t;
typedef enum { ESP_PARTITION_MMAP_DATA } esp_partition_mmap_memory_t;
typedef uint32_t esp_partition_mmap_handle_t;

typedef struct {
    uint32_t address; /* of its start in the flash */
    uint32_t size;
    char     label[17];
    bool     encrypted; /* marked so in the partition table */
    bool     readonly;  /* marked so there */
} esp_partition_t;

const esp_partition_t *esp_partition_find_first(esp_partition_type_t type, esp_partition_subtype_t subtype,
                                                const char *label);
esp_err_t esp_partition_read(const esp_partition_t *partition, size_t offset, void *buf, size_t n);
esp_err_t esp_partition_write(const esp_partition_t *partition, size_t offset, const void *data, size_t n);
esp_err_t esp_partition_erase_range(const esp_partition_t *partition, size_t offset, size_t n);
esp_err_t esp_partition_mmap(const esp_partition_t *partition, size_t offset, size_t n, esp_partition_mmap_memory_t memory,
                             const void **data, esp_partition_mmap_handle_t *handle);
void esp_partition_munmap(esp_partition_mmap_handle_t handle);

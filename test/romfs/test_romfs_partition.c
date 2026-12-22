/*
 * dgx_romfs_open_partition() as a chip has it, against a model of its flash of one partition: a pack that is mapped, one
 * that cannot be, one that reaches past what the cache maps right, and flash encryption, under which the cache decrypts
 * all it maps and esp_partition_read() only a partition marked "encrypted".
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "check.h"

/* the branch of the chip, for this source alone */
#define ESP_PLATFORM 1
#include "romfs/romfs_partition.c"

enum { PARTITION = 65536, CIPHER = 0xA5 };

static struct {
    esp_partition_t part;
    uint8_t         bytes[PARTITION]; /* as they lie in the flash */
    bool            encryption;       /* on in the chip */
    size_t          reach;            /* of the bytes, how many the cache can reach: past them it maps something else */
    esp_err_t       mmap_err;
    void           *map; /* what is mapped, NULL for nothing */
    size_t          mapped;
    int             outside; /* reads and mappings that leave the partition, a mapping over another */
} flash;

static void copy_out(uint8_t *to, size_t offset, size_t n, bool decrypted)
{
    if (offset > PARTITION || n > PARTITION - offset) {
        ++flash.outside;
        return;
    }
    for (size_t i = 0; i < n; ++i) to[i] = flash.bytes[offset + i] ^ (decrypted ? CIPHER : 0);
}

const esp_partition_t *esp_partition_find_first(esp_partition_type_t type, esp_partition_subtype_t subtype,
                                                const char *label)
{
    CHECK(type == ESP_PARTITION_TYPE_DATA && subtype == ESP_PARTITION_SUBTYPE_ANY);
    return strcmp(label, flash.part.label) ? NULL : &flash.part;
}

esp_err_t esp_partition_read(const esp_partition_t *partition, size_t offset, void *buf, size_t n)
{
    copy_out(buf, offset, n, flash.encryption && partition->encrypted);
    return ESP_OK;
}

/* a copy that is freed when it is unmapped, so that a use after that is caught */
esp_err_t esp_partition_mmap(const esp_partition_t *partition, size_t offset, size_t n, esp_partition_mmap_memory_t memory,
                             const void **data, esp_partition_mmap_handle_t *handle)
{
    if (flash.mmap_err != ESP_OK) return flash.mmap_err;
    if (flash.map) ++flash.outside;
    if (posix_memalign(&flash.map, 4096, n)) exit(EXIT_FAILURE);
    copy_out(flash.map, offset, n, flash.encryption);
    for (size_t i = flash.reach; i < offset + n; ++i) ((uint8_t *)flash.map)[i - offset] = 0xff;
    flash.mapped = n;
    *data        = flash.map;
    *handle      = 7;
    return ESP_OK;
}

void esp_partition_munmap(esp_partition_mmap_handle_t handle)
{
    CHECK(handle == 7 && flash.map);
    free(flash.map);
    flash.map = NULL;
}

/* dgx_romfs_open_partition(), and what it wrote to the log */
static char logged[2048];

static esp_err_t open_logged(const char *label, dgx_romfs_t *fs)
{
    FILE     *log  = fopen("build/partition.log", "w+");
    const int real = dup(STDERR_FILENO);
    if (!log || real < 0) exit(EXIT_FAILURE);
    fflush(stderr);
    dup2(fileno(log), STDERR_FILENO);
    const esp_err_t err = dgx_romfs_open_partition(label, fs);
    fflush(stderr);
    dup2(real, STDERR_FILENO);
    close(real);
    rewind(log);
    logged[fread(logged, 1, sizeof logged - 1, log)] = 0;
    fclose(log);
    return err;
}

/* the pack opens, is read and is closed, twice: mapped with nothing in the log, or in pieces with one line, a warning
   that has the words why */
static void opens(bool mapped, const char *why)
{
    for (int turn = 0; turn < 2; ++turn) {
        dgx_romfs_t      fs;
        dgx_romfs_file_t file = {0};
        uint8_t          buf[600], again[600];
        CHECK(open_logged("res", &fs) == ESP_OK);
        if (mapped) {
            CHECK(!logged[0] && flash.map && flash.mapped == dgx_romfs_size(&fs));
        } else {
            CHECK(!strncmp(logged, "W ", 2) && strchr(logged, '\n') == logged + strlen(logged) - 1 && strstr(logged, why));
            CHECK(!flash.map);
        }
        CHECK(dgx_romfs_version(&fs) && !strcmp(dgx_romfs_version(&fs), "1.4"));
        CHECK(dgx_romfs_find(&fs, "d/b.bin", &file) == ESP_OK && file.size == sizeof buf);
        for (size_t i = 0; i < sizeof buf; ++i) buf[i] = (uint8_t)(i * 7 + sizeof buf); /* as the Makefile makes it */
        const uint8_t *data = dgx_romfs_data(&fs, &file);
        if (mapped) {
            CHECK(data == (uint8_t *)flash.map + file.offset && !memcmp(data, buf, sizeof buf));
        } else {
            CHECK(!data);
        }
        CHECK(dgx_romfs_read(&fs, &file, 0, again, sizeof again) == ESP_OK && !memcmp(again, buf, sizeof buf));
        CHECK(dgx_romfs_verify(&fs) == ESP_OK);
        dgx_romfs_close(&fs);
        CHECK(!flash.map);
        dgx_romfs_close(&fs);
    }
}

/* the pack does not open, nothing stays mapped and fs holds no pack */
static void refused(const char *label, esp_err_t expected)
{
    dgx_romfs_t fs;
    memset(&fs, 0xff, sizeof fs);
    CHECK(open_logged(label, &fs) == expected);
    CHECK(logged[0] == 'E' && !flash.map && !dgx_romfs_size(&fs) && !fs.release);
}

/* the partition with the n bytes of a pack at its start, erased after them, as they are written with or without the mark */
static void write_flash(const uint8_t *pack, size_t n, bool encryption, bool marked)
{
    flash.encryption     = encryption;
    flash.part.encrypted = marked;
    memset(flash.bytes, 0xff, sizeof flash.bytes);
    for (size_t i = 0; i < n; ++i) flash.bytes[i] = pack[i] ^ (encryption && marked ? CIPHER : 0);
}

int main(void)
{
    static uint8_t pack[PARTITION];
    FILE          *f = fopen("build/pack.romfs", "rb");
    if (!f) {
        perror("build/pack.romfs");
        return EXIT_FAILURE;
    }
    const size_t n = fread(pack, 1, sizeof pack, f);
    fclose(f);
    flash.part  = (esp_partition_t){.size = PARTITION, .label = "res"};
    flash.reach = PARTITION;

    write_flash(pack, n, false, false);
    opens(true, NULL);
    flash.mmap_err = ESP_ERR_NOT_FOUND; /* no room in the window */
    opens(false, "bytes are not mapped");
    flash.mmap_err = ESP_OK;
    flash.reach    = 1024; /* the start of the pack is mapped right, its end is not */
    opens(false, "16 MB");
    flash.reach = PARTITION;
    refused("nope", ESP_ERR_NOT_FOUND);

    write_flash(pack, n, true, true);
    opens(true, NULL);
    write_flash(pack, n, true, false);
    opens(false, "encrypted");

    write_flash(pack, 0, false, false); /* erased */
    refused("res", ESP_ERR_INVALID_ARG);

    CHECK(!flash.outside);
    CHECK_DONE();
}

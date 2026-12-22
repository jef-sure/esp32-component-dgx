/*
 * dgx_romfs_open_partition() and dgx_romfs_install() as a chip has them, against a model of its flash of one partition: a
 * pack that is mapped, one that cannot be, one that reaches past what the cache maps right, and flash encryption, under
 * which the cache decrypts all it maps and esp_partition_read() only a partition marked "encrypted"; a pack written over
 * another, one that is not to be written, and a write the power leaves in the middle.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "check.h"

/* the heap, which may have nothing left */
static bool heap_empty;
#define malloc(n) (heap_empty ? NULL : malloc(n))

/* the branch of the chip, for this source alone */
#define ESP_PLATFORM 1
#include "romfs/romfs_partition.c"

#undef malloc

enum {
    PARTITION = 192 * 1024,
    ADDRESS   = 0x19000, /* not at a multiple of 64 KB */
    CIPHER    = 0xA5,
    NOWHERE   = PARTITION,
};

static struct {
    esp_partition_t part;
    uint8_t         bytes[PARTITION]; /* as they lie in the flash */
    bool            encryption;       /* on in the chip */
    size_t          reach;            /* of the bytes, how many the cache can reach: past them it maps something else */
    esp_err_t       mmap_err;
    void           *map; /* what is mapped, NULL for nothing */
    size_t          mapped;
    int             outside; /* reads and mappings that leave the partition, a mapping over another */
    size_t          power;   /* bytes that are still erased and written before the power goes */
    size_t          stuck;   /* a byte that is 0 whatever is done to it, or NOWHERE */
    size_t          touched; /* bytes erased and written */
    int             erases, blocks; /* calls that erase; whole blocks of 64 KB, at a multiple of it in the flash */
    int             wrong;   /* erasing or writing what is mapped, off its bounds, not erased before or not whole */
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

/* of the n bytes to be changed, those the power is still there for */
static size_t powered(size_t offset, size_t n, size_t unit)
{
    CHECK(!flash.part.readonly);
    if (flash.map || offset > flash.part.size || n > flash.part.size - offset || offset % unit || n % unit || !n) ++flash.wrong;
    if (n > flash.power) n = flash.power;
    flash.power -= n;
    flash.touched += n;
    return n;
}

esp_err_t esp_partition_erase_range(const esp_partition_t *partition, size_t offset, size_t n)
{
    const size_t done = powered(offset, n, 4096);
    memset(flash.bytes + offset, 0xff, done);
    if (flash.stuck < PARTITION) flash.bytes[flash.stuck] = 0;
    ++flash.erases;
    for (size_t at = partition->address + offset; at + 65536 <= partition->address + offset + n; at += 4096)
        flash.blocks += at % 65536 == 0;
    return done == n ? ESP_OK : ESP_FAIL;
}

/* a write only clears bits, as in the flash of a chip */
esp_err_t esp_partition_write(const esp_partition_t *partition, size_t offset, const void *data, size_t n)
{
    const bool   cipher = flash.encryption && partition->encrypted;
    const size_t done   = powered(offset, n, cipher ? 16 : 1);
    for (size_t i = 0; i < done; ++i) {
        if (flash.bytes[offset + i] != 0xff && offset + i != flash.stuck) ++flash.wrong;
        flash.bytes[offset + i] &= ((const uint8_t *)data)[i] ^ (cipher ? CIPHER : 0);
    }
    return done == n ? ESP_OK : ESP_FAIL;
}

/* what dgx_romfs_open_partition() and dgx_romfs_install() write to the log, kept from the output of the test */
static char  logged[2048];
static FILE *log_file;
static int   real_stderr;

static void log_begin(void)
{
    log_file    = fopen("build/partition.log", "w+");
    real_stderr = dup(STDERR_FILENO);
    if (!log_file || real_stderr < 0) exit(EXIT_FAILURE);
    fflush(stderr);
    dup2(fileno(log_file), STDERR_FILENO);
}

static void log_end(void)
{
    fflush(stderr);
    dup2(real_stderr, STDERR_FILENO);
    close(real_stderr);
    rewind(log_file);
    logged[fread(logged, 1, sizeof logged - 1, log_file)] = 0;
    fclose(log_file);
}

static esp_err_t open_logged(const char *label, dgx_romfs_t *fs)
{
    log_begin();
    const esp_err_t err = dgx_romfs_open_partition(label, fs);
    log_end();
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

typedef struct {
    uint8_t *data;
    size_t   size;
    size_t    left; /* bytes a source of it still gives before it fails */
    esp_err_t fault; /* how it fails then */
} pack_t;

static pack_t load(const char *path)
{
    FILE  *f = fopen(path, "rb");
    void  *data;
    if (!f || posix_memalign(&data, 4096, PARTITION)) {
        perror(path);
        exit(EXIT_FAILURE);
    }
    const size_t n = fread(data, 1, PARTITION, f);
    fclose(f);
    return (pack_t){data, n, SIZE_MAX, ESP_ERR_NOT_FOUND};
}

static esp_err_t read_pack(void *ctx, uint32_t offset, void *buf, size_t n)
{
    pack_t *pack = ctx;
    if (offset > pack->size || n > pack->size - offset) ++flash.outside;
    if (n > pack->left) return pack->fault;
    pack->left -= n;
    memcpy(buf, pack->data + offset, n);
    return ESP_OK;
}

/* what dgx_romfs_install() told as it went */
static struct {
    int      calls, wrong; /* wrong: of another total, falling, or of another ctx */
    uint32_t done, total;
} told;

static void tell(void *ctx, uint32_t done, uint32_t total)
{
    if (ctx != &told || (told.calls ? done < told.done || total != told.total : done != 0)) ++told.wrong;
    ++told.calls;
    told.done  = done;
    told.total = total;
}

/* the pack installed, from memory or by a read function */
static esp_err_t install(pack_t *pack, bool mapped)
{
    const dgx_romfs_source_t source = {.size = (uint32_t)pack->size, .mapped = mapped ? pack->data : NULL, .read = read_pack, .ctx = pack};
    dgx_romfs_t              fs;
    memset(&told, 0, sizeof told);
    flash.touched = 0;
    flash.erases  = 0;
    flash.blocks  = 0;
    CHECK(dgx_romfs_open_source(&source, &fs) == ESP_OK);
    log_begin();
    const esp_err_t err = dgx_romfs_install(&fs, "res", tell, &told);
    log_end();
    dgx_romfs_close(&fs);
    CHECK((err == ESP_OK) == !logged[0]); /* the reason of a refusal is told */
    CHECK(!told.wrong && !flash.wrong && !flash.outside);
    return err;
}

/* whether the partition holds the whole pack, byte for byte, and 0xff after it up to a multiple of 16, what flash
   encryption writes at once; what it holds instead must not open as a whole one */
static bool holds(const pack_t *pack)
{
    dgx_romfs_t    fs;
    uint32_t       crc = 0;
    static uint8_t bytes[PARTITION];
    if (open_logged("res", &fs) != ESP_OK) return false;
    bool whole = dgx_romfs_verify(&fs) == ESP_OK;
    if (whole) {
        const size_t end = (pack->size + 15) / 16 * 16;
        copy_out(bytes, 0, end, flash.encryption && flash.part.encrypted);
        whole = dgx_romfs_size(&fs) == pack->size && !memcmp(bytes, pack->data, pack->size);
        for (size_t i = pack->size; whole && i < end; ++i) CHECK(bytes[i] == 0xff);
        CHECK(dgx_romfs_crc32(&fs, &crc) == ESP_OK);
        CHECK(!whole || crc == ((uint32_t)pack->data[pack->size - 4] << 24 | (uint32_t)pack->data[pack->size - 3] << 16 |
                                (uint32_t)pack->data[pack->size - 2] << 8 | pack->data[pack->size - 1]));
    }
    dgx_romfs_close(&fs);
    return whole;
}

static void installs(pack_t *small, pack_t *large)
{
    for (int turn = 0; turn < 4; ++turn) {
        const bool encryption = turn > 1, mapped = turn & 1;
        write_flash(NULL, 0, encryption, true);
        CHECK(install(small, mapped) == ESP_OK && holds(small)); /* into an erased partition */
        CHECK(told.calls >= 2 && told.done == small->size && told.total == small->size);
        CHECK(flash.erases == 1 && flash.touched <= 4096 + small->size + 15);
        CHECK(install(large, mapped) == ESP_OK && holds(large)); /* over a shorter one */
        CHECK(told.done == large->size && told.total == large->size);
        /* from 0x19000 to 0x20000, to 0x30000 and to the end of the pack */
        CHECK(flash.erases == 3 && flash.blocks == 1);
        CHECK(install(small, mapped) == ESP_OK && holds(small)); /* over a longer one, whose end stays */
        CHECK(flash.erases == 1);
    }
    /* nothing is told to nobody */
    dgx_romfs_t fs;
    write_flash(NULL, 0, false, false);
    CHECK(dgx_romfs_open_memory(small->data, small->size, &fs) == ESP_OK);
    CHECK(dgx_romfs_install(&fs, "res", NULL, NULL) == ESP_OK && holds(small));

    /* a pack that just fits, and one that does not by a sector */
    flash.part.size = (uint32_t)(large->size + 4095) / 4096 * 4096;
    CHECK(install(large, true) == ESP_OK && holds(large));
    flash.part.size = PARTITION;
}

/* a pack that is not to be written leaves the partition as it was */
static void untouched(pack_t *small, pack_t *large, pack_t *noblock)
{
    static uint8_t before[PARTITION];
    write_flash(small->data, small->size, false, false);
    memcpy(before, flash.bytes, PARTITION);
    for (int mapped = 0; mapped < 2; ++mapped) {
        large->data[90000] ^= 1;
        CHECK(install(large, mapped) == ESP_ERR_INVALID_CRC && !told.calls && !flash.touched);
        large->data[90000] ^= 1;
        CHECK(install(noblock, mapped) == ESP_ERR_NOT_SUPPORTED && !told.calls && !flash.touched);
        flash.part.size = (uint32_t)(large->size + 4095) / 4096 * 4096 - 4096;
        CHECK(install(large, mapped) == ESP_ERR_INVALID_SIZE && !told.calls && !flash.touched);
        flash.part.size = PARTITION;
        heap_empty      = true;
        CHECK(install(large, mapped) == ESP_ERR_NO_MEM && !told.calls && !flash.touched);
        heap_empty = false;
        flash.part.readonly = true;
        CHECK(install(large, mapped) == ESP_ERR_NOT_ALLOWED && !told.calls && !flash.touched);
        flash.part.readonly = false;
    }
    dgx_romfs_t fs;
    CHECK(dgx_romfs_open_memory(large->data, large->size, &fs) == ESP_OK);
    CHECK(dgx_romfs_install(&fs, "nope", tell, &told) == ESP_ERR_NOT_FOUND);
    CHECK(dgx_romfs_install(&fs, NULL, tell, &told) == ESP_ERR_INVALID_ARG);
    dgx_romfs_close(&fs);
    CHECK(dgx_romfs_install(&fs, "res", tell, &told) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_romfs_install(NULL, "res", tell, &told) == ESP_ERR_INVALID_ARG);
    CHECK(!flash.touched && !memcmp(before, flash.bytes, PARTITION) && holds(small));
}

/* the power goes after any number of bytes: what is left is the old pack, the new one, or none that is whole, and the
   install after it succeeds */
static void power_cut(const pack_t *old, pack_t *fresh, size_t step)
{
    write_flash(old->data, old->size, false, false);
    CHECK(install(fresh, true) == ESP_OK);
    const size_t all = flash.touched;
    long         bad = -1;
    int          olds = 0, news = 0;
    for (size_t power = 0; power < all; power += all - power > 700 ? step : 16) {
        write_flash(old->data, old->size, false, false);
        flash.power = power;
        CHECK(install(fresh, power & 1) == ESP_FAIL);
        flash.power = SIZE_MAX;
        dgx_romfs_t     fs;
        const esp_err_t opened = open_logged("res", &fs);
        const bool      whole  = opened == ESP_OK && dgx_romfs_verify(&fs) == ESP_OK;
        dgx_romfs_close(&fs);
        const bool is_old = holds(old), is_new = holds(fresh);
        olds += is_old;
        news += is_new;
        if (whole != (is_old || is_new)) bad = (long)power;
        /* once the first erase is over and before the start is written, there is nothing to open */
        if (power >= 32768 && power < all - 512 && opened == ESP_OK) bad = (long)power;
        if (install(fresh, true) != ESP_OK || !holds(fresh)) bad = (long)power;
    }
    if (bad >= 0) fprintf(stderr, "the power gone after %ld bytes of %zu\n", bad, all);
    CHECK(bad < 0 && olds >= 1 && !news);
}

/* a byte of the flash that does not take what is written */
static void bad_flash(pack_t *large)
{
    static const size_t places[] = {0, 100, 511, 512, 5000, 70000, 150000};
    for (size_t i = 0; i < sizeof places / sizeof places[0]; ++i) {
        dgx_romfs_t fs;
        write_flash(NULL, 0, false, false);
        flash.stuck = places[i];
        while (!large->data[flash.stuck]) ++flash.stuck; /* a 0 there is what is written */
        CHECK(install(large, true) == ESP_FAIL);
        CHECK(open_logged("res", &fs) != ESP_OK);
        flash.stuck = NOWHERE;
    }
}

/* the card is pulled out: the check read all of the source, the copy does not. Whatever error the source gives, the one
   returned is not one of those that leave the partition as it was */
static void source_lost(const pack_t *old, pack_t *large)
{
    static const size_t    after[]  = {0, 100, 5000, 140000, 5000, 5000, 5000};
    static const esp_err_t faults[] = {ESP_ERR_NOT_FOUND, ESP_ERR_INVALID_ARG, ESP_FAIL, 0x107 /* a timeout */,
                                       ESP_ERR_NO_MEM, ESP_ERR_INVALID_SIZE, ESP_ERR_NOT_SUPPORTED};
    for (size_t i = 0; i < sizeof after / sizeof after[0]; ++i) {
        write_flash(old->data, old->size, false, false);
        /* what opening and checking read */
        const dgx_romfs_source_t source = {.size = (uint32_t)large->size, .read = read_pack, .ctx = large};
        dgx_romfs_t              fs;
        large->left = SIZE_MAX;
        CHECK(dgx_romfs_open_source(&source, &fs) == ESP_OK && dgx_romfs_verify(&fs) == ESP_OK);
        large->left  = SIZE_MAX - large->left + after[i];
        large->fault = faults[i];
        CHECK(install(large, false) == ESP_FAIL);
        large->left = SIZE_MAX;
        CHECK(open_logged("res", &fs) != ESP_OK);
        CHECK(install(large, false) == ESP_OK && holds(large));
    }
}

int main(void)
{
    pack_t        small = load("build/pack.romfs"), large = load("build/large.romfs"), noblock = load("build/noblock.romfs");
    CHECK(large.size % 16); /* the end of a pack is written with what fills it up */
    const uint8_t *pack = small.data;
    const size_t   n    = small.size;
    flash.part          = (esp_partition_t){.address = ADDRESS, .size = PARTITION, .label = "res"};
    flash.reach         = PARTITION;
    flash.power         = SIZE_MAX;
    flash.stuck         = NOWHERE;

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

    installs(&small, &large);
    untouched(&small, &large, &noblock);
    power_cut(&small, &large, 1013);
    power_cut(&large, &small, 100);
    bad_flash(&large);
    source_lost(&small, &large);

    CHECK(!flash.outside && !flash.wrong);
    free(small.data);
    free(large.data);
    free(noblock.data);
    CHECK_DONE();
}

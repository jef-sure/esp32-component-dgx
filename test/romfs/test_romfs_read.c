/*
 * The reader of dgx_romfs.h against images tools/dgx_romfs.py makes (test/romfs/Makefile): a mapped source and one that
 * is only read, paths, directories, the CRC32, and images damaged on purpose.
 */
#include <dirent.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include <sanitizer/common_interface_defs.h>

#include "check.h"
#include "dgx_romfs.h"

#define RU "\xd0\xbf\xd1\x80\xd0\xb8\xd0\xbc\xd0\xb5\xd1\x80.txt" /* пример.txt */

typedef struct {
    uint8_t *data;
    size_t   size;
} bytes_t;

/* a copy at an address divisible by 64, of exactly n bytes, so that a read past them is caught */
static bytes_t copy_of(const void *data, size_t n)
{
    void *p = NULL;
    if (posix_memalign(&p, 64, n ? n : 1)) exit(EXIT_FAILURE);
    memcpy(p, data, n);
    return (bytes_t){p, n};
}

static bytes_t load(const char *path)
{
    static uint8_t buffer[1 << 16];
    FILE          *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(EXIT_FAILURE);
    }
    size_t n = fread(buffer, 1, sizeof buffer, f);
    fclose(f);
    return copy_of(buffer, n);
}

/* a source that is only read; a read outside it is a failure of the reader */
static int outside;

static esp_err_t read_bytes(void *ctx, uint32_t offset, void *buf, size_t n)
{
    const bytes_t *b = ctx;
    if (offset > b->size || n > b->size - offset) {
        ++outside;
        return ESP_FAIL;
    }
    memcpy(buf, b->data + offset, n);
    return ESP_OK;
}

static esp_err_t open_read(const bytes_t *b, dgx_romfs_t *fs)
{
    const dgx_romfs_source_t source = {.size = (uint32_t)b->size, .read = read_bytes, .ctx = (void *)b};
    return dgx_romfs_open_source(&source, fs);
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

static uint32_t crc_of(const uint8_t *p, size_t n)
{
    uint32_t crc = ~0u;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; ++i) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    return ~crc;
}

/* the offset of the header of a name, found by its bytes */
static uint32_t header_of(const bytes_t *b, const char *name)
{
    const size_t n = strlen(name) + 1;
    for (size_t at = 16; at + 16 + n <= b->size; at += 16)
        if (!memcmp(b->data + at + 16, name, n)) return (uint32_t)at;
    CHECK(!"a header of the name");
    return 0;
}

static void sum_header(const bytes_t *b, uint32_t at)
{
    const uint32_t length = 16 + (uint32_t)(strlen((char *)b->data + at + 16) + 1 + 15) / 16 * 16;
    uint32_t       sum    = 0;
    put32(b->data + at + 12, 0);
    for (uint32_t i = 0; i < length; i += 4) sum += be32(b->data + at + i);
    put32(b->data + at + 12, 0u - sum);
}

static bool content_ok(const uint8_t *p, uint32_t length)
{
    for (uint32_t i = 0; i < length; ++i)
        if (p[i] != (uint8_t)(i * 7 + length)) return false;
    return true;
}

static const struct {
    const char *path;
    uint32_t    length;
} FILES[] = {{"a.txt", 3}, {"empty", 0}, {"d/b.bin", 600}, {RU, 12}};

static void files_and_dirs(const dgx_romfs_t *fs, bool mapped)
{
    dgx_romfs_file_t file;
    uint8_t          buf[1024];
    for (size_t i = 0; i < sizeof FILES / sizeof FILES[0]; ++i) {
        CHECK(dgx_romfs_find(fs, FILES[i].path, &file) == ESP_OK);
        CHECK(!file.is_dir && file.size == FILES[i].length);
        const uint8_t *data = dgx_romfs_data(fs, &file);
        if (mapped) {
            CHECK(data && (uintptr_t)data % fs->align == 0 && content_ok(data, file.size));
        } else {
            CHECK(!data);
        }
        CHECK(file.offset % fs->align == 0);
        CHECK(dgx_romfs_read(fs, &file, 0, buf, file.size) == ESP_OK && content_ok(buf, file.size));
        if (file.size > 2) {
            uint8_t part[2];
            CHECK(dgx_romfs_read(fs, &file, file.size - 2, part, 2) == ESP_OK && !memcmp(part, buf + file.size - 2, 2));
        }
        CHECK(dgx_romfs_read(fs, &file, file.size, buf, 0) == ESP_OK);
    }

    dgx_romfs_dir_t   dir;
    dgx_romfs_entry_t entry;
    CHECK(dgx_romfs_dir(fs, "", &dir) == ESP_OK);
    static const char *const names[] = {"a.txt", "d", "empty", RU};
    for (size_t i = 0; i < 4; ++i) {
        CHECK(dgx_romfs_next(&dir, &entry) == ESP_OK);
        CHECK(!strcmp(entry.name, names[i]));
        CHECK(entry.is_dir == (i == 1) && entry.file.is_dir == entry.is_dir);
        CHECK(entry.size == entry.file.size && entry.size == (i == 0 ? 3u : i == 3 ? 12u : 0u));
    }
    CHECK(dgx_romfs_next(&dir, &entry) == ESP_ERR_NOT_FOUND);
    CHECK(dgx_romfs_next(&dir, &entry) == ESP_ERR_NOT_FOUND);
    CHECK(dgx_romfs_dir(fs, "d/e", &dir) == ESP_OK && dgx_romfs_next(&dir, &entry) == ESP_ERR_NOT_FOUND);
    CHECK(dgx_romfs_dir(fs, "/", &dir) == ESP_OK && dgx_romfs_next(&dir, &entry) == ESP_OK);
    CHECK(dgx_romfs_dir(fs, "d/", &dir) == ESP_OK && dgx_romfs_next(&dir, &entry) == ESP_OK && !strcmp(entry.name, "b.bin"));
    CHECK(dgx_romfs_dir(fs, "a.txt", &dir) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_romfs_dir(fs, "nope", &dir) == ESP_ERR_NOT_FOUND);
    CHECK(dgx_romfs_next(&dir, &entry) == ESP_ERR_INVALID_ARG);
}

static void paths(const dgx_romfs_t *fs)
{
    dgx_romfs_file_t file;
    CHECK(dgx_romfs_find(fs, "/a.txt", &file) == ESP_OK && file.size == 3);
    CHECK(dgx_romfs_find(fs, "d/", &file) == ESP_OK && file.is_dir);
    CHECK(dgx_romfs_find(fs, "/d/e/", &file) == ESP_OK && file.is_dir);
    CHECK(dgx_romfs_find(fs, "", &file) == ESP_OK && file.is_dir);
    CHECK(dgx_romfs_find(fs, "/", &file) == ESP_OK && file.is_dir);
    static const char *const bad[] = {"a.txt/", "d//b.bin", "../a.txt", "./a.txt", ".", "..", "d/.", "d/..", "//", "//a.txt", "d//", "nope/.."};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) CHECK(dgx_romfs_find(fs, bad[i], &file) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_romfs_find(fs, NULL, &file) == ESP_ERR_INVALID_ARG);
    static const char *const missing[] = {"nope", "A.TXT", "a.tx", "a.txtt", "a.txt/b", "d/nope", "b.bin"};
    for (size_t i = 0; i < sizeof missing / sizeof missing[0]; ++i) CHECK(dgx_romfs_find(fs, missing[i], &file) == ESP_ERR_NOT_FOUND);

    char longest[258];
    memset(longest, 'x', sizeof longest);
    longest[255] = 0;
    CHECK(dgx_romfs_find(fs, longest, &file) == ESP_ERR_NOT_FOUND);
    longest[255] = 'x';
    longest[256] = 0;
    CHECK(dgx_romfs_find(fs, longest, &file) == ESP_ERR_INVALID_ARG);

    uint8_t buf[700];
    memset(buf, 0x5A, sizeof buf);
    CHECK(dgx_romfs_find(fs, "d/b.bin", &file) == ESP_OK);
    CHECK(dgx_romfs_read(fs, &file, 0, buf, 601) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_romfs_read(fs, &file, 600, buf, 1) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_romfs_read(fs, &file, 601, buf, 0) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_romfs_read(fs, &file, UINT32_MAX, buf, 2) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_romfs_read(fs, &file, 2, buf, SIZE_MAX) == ESP_ERR_INVALID_SIZE);
    for (size_t i = 0; i < sizeof buf; ++i) CHECK(buf[i] == 0x5A);
    CHECK(dgx_romfs_find(fs, "d", &file) == ESP_OK);
    CHECK(dgx_romfs_read(fs, &file, 0, buf, 1) == ESP_ERR_INVALID_ARG);
    CHECK(!dgx_romfs_data(fs, &file));
    /* a file of another image, past the end of this one */
    const dgx_romfs_file_t stray = {.offset = fs->size, .size = 4};
    CHECK(!dgx_romfs_data(fs, &stray));
    CHECK(dgx_romfs_read(fs, &stray, 0, buf, 4) == ESP_ERR_INVALID_ARG);
}

/* the program a pack is made for, or none: a NULL name */
static void program_is(const dgx_romfs_t *fs, const char *name, uint32_t number)
{
    uint32_t    told  = 12345;
    const char *found = dgx_romfs_program(fs, &told);
    CHECK(name ? found && !strcmp(found, name) : !found);
    CHECK(told == number);
    CHECK(dgx_romfs_program(fs, NULL) == found);
}

static void whole(const bytes_t *image)
{
    dgx_romfs_t fs;
    CHECK(dgx_romfs_open_memory(image->data, image->size, &fs) == ESP_OK);
    CHECK(!strcmp(dgx_romfs_volume(&fs), "res"));
    CHECK(dgx_romfs_version(&fs) && !strcmp(dgx_romfs_version(&fs), "1.4"));
    program_is(&fs, "panel43", 2);
    CHECK(fs.align == 64);
    CHECK(dgx_romfs_size(&fs) == image->size);
    CHECK(dgx_romfs_verify(&fs) == ESP_OK);
    files_and_dirs(&fs, true);
    paths(&fs);
    dgx_romfs_close(&fs);
    dgx_romfs_file_t file;
    CHECK(dgx_romfs_find(&fs, "a.txt", &file) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_romfs_verify(&fs) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_romfs_size(&fs) == 0 && dgx_romfs_size(NULL) == 0);
    program_is(&fs, NULL, 0);
    program_is(NULL, NULL, 0);

    CHECK(open_read(image, &fs) == ESP_OK);
    CHECK(!strcmp(dgx_romfs_volume(&fs), "res") && !strcmp(dgx_romfs_version(&fs), "1.4"));
    program_is(&fs, "panel43", 2);
    CHECK(dgx_romfs_verify(&fs) == ESP_OK);
    files_and_dirs(&fs, false);
    paths(&fs);
    dgx_romfs_close(&fs);

    static uint8_t shifted[1 << 16] __attribute__((aligned(64)));
    memcpy(shifted + 16, image->data, image->size);
    CHECK(dgx_romfs_open_memory(shifted + 16, image->size, &fs) == ESP_ERR_INVALID_ARG);

    CHECK(dgx_romfs_open_memory(NULL, image->size, &fs) == ESP_ERR_INVALID_ARG);
    CHECK(dgx_romfs_open_source(NULL, &fs) == ESP_ERR_INVALID_ARG);
    const dgx_romfs_source_t neither = {.size = (uint32_t)image->size};
    CHECK(dgx_romfs_open_source(&neither, &fs) == ESP_ERR_INVALID_ARG);
}

static void damaged(const bytes_t *image)
{
    dgx_romfs_t      fs;
    dgx_romfs_file_t file;
    const uint32_t   size = be32(image->data + 8);

    bytes_t b = copy_of(image->data, image->size);
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK && dgx_romfs_find(&fs, "d/b.bin", &file) == ESP_OK);
    CHECK(file.offset + 500 >= 512); /* past the bytes the volume header sums */
    b.data[file.offset + 500] ^= 1;
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(dgx_romfs_verify(&fs) == ESP_ERR_INVALID_CRC);
    CHECK(open_read(&b, &fs) == ESP_OK);
    CHECK(dgx_romfs_verify(&fs) == ESP_ERR_INVALID_CRC);
    free(b.data);

    b = copy_of(image->data, image->size);
    CHECK(header_of(&b, "empty") >= 512);
    b.data[header_of(&b, "empty") + 16] = 'b';
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(dgx_romfs_find(&fs, "empty", &file) == ESP_ERR_INVALID_CRC);
    CHECK(open_read(&b, &fs) == ESP_OK && dgx_romfs_find(&fs, "empty", &file) == ESP_ERR_INVALID_CRC);
    free(b.data);

    b = copy_of(image->data, image->size);
    b.data[header_of(&b, "a.txt") + 16] = 'b'; /* under both sums */
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_ERR_INVALID_CRC);
    free(b.data);

    b = copy_of(image->data, image->size);
    b.data[17] ^= 1; /* the volume name, under the sum of the first 512 bytes */
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_ERR_INVALID_CRC);
    free(b.data);

    b = copy_of(image->data, image->size);
    b.data[0] = '+';
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_ERR_INVALID_ARG);
    free(b.data);

    /* the header of a list that names itself, its sum made right again */
    b = copy_of(image->data, image->size);
    uint32_t at = header_of(&b, "a.txt");
    put32(b.data + at, at | (be32(b.data + at) & 15));
    sum_header(&b, at);
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(dgx_romfs_find(&fs, "nope", &file) == ESP_ERR_INVALID_SIZE);
    dgx_romfs_dir_t   dir;
    dgx_romfs_entry_t entry;
    CHECK(dgx_romfs_dir(&fs, "", &dir) == ESP_OK);
    CHECK(dgx_romfs_next(&dir, &entry) == ESP_ERR_INVALID_SIZE);
    free(b.data);

    /* a directory whose list is that of the directory above it */
    b  = copy_of(image->data, image->size);
    at = header_of(&b, "e");
    put32(b.data + at + 4, be32(b.data + header_of(&b, "d") + 4));
    sum_header(&b, at);
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(dgx_romfs_find(&fs, "d/e", &file) == ESP_ERR_INVALID_SIZE);
    free(b.data);

    /* headers out of the image and a file longer than it */
    static const uint32_t far[] = {0x7FFFFFF0u, 0xFFFFFFF0u};
    for (int i = 0; i < 2; ++i) {
        b  = copy_of(image->data, image->size);
        at = header_of(&b, "d");
        put32(b.data + at + 4, far[i]);
        sum_header(&b, at);
        CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
        CHECK(dgx_romfs_find(&fs, "d/b.bin", &file) == ESP_ERR_INVALID_SIZE);
        free(b.data);

        b  = copy_of(image->data, image->size);
        at = header_of(&b, "a.txt");
        put32(b.data + at + 8, far[i]);
        sum_header(&b, at);
        CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
        CHECK(dgx_romfs_find(&fs, "a.txt", &file) == ESP_ERR_INVALID_SIZE);
        free(b.data);
    }

    /* the source ends inside the image; inside the block; right after the image */
    CHECK(dgx_romfs_open_memory(image->data, size / 2, &fs) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_romfs_open_memory(image->data, 20, &fs) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_romfs_open_memory(image->data, 0, &fs) == ESP_ERR_INVALID_SIZE);
    for (size_t n = size + 8; n < image->size; ++n) {
        b = copy_of(image->data, n);
        CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_ERR_INVALID_SIZE);
        CHECK(open_read(&b, &fs) == ESP_ERR_INVALID_SIZE);
        free(b.data);
    }
    b = copy_of(image->data, size);
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(!dgx_romfs_version(&fs) && dgx_romfs_verify(&fs) == ESP_ERR_NOT_SUPPORTED);
    free(b.data);
}

/* a partition written anew keeps old bytes after the image and its block: they are not read */
static void stale(const bytes_t *image)
{
    static uint8_t buffer[1 << 16];
    memset(buffer, 0xA5, sizeof buffer);
    memcpy(buffer, image->data, image->size);
    const size_t old = image->size + 100;
    memcpy(buffer + old, "dgxromfs\xff\xff\xff\xf0", 12);
    bytes_t     b = copy_of(buffer, old + 256);
    dgx_romfs_t fs;
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(!strcmp(dgx_romfs_version(&fs), "1.4") && dgx_romfs_verify(&fs) == ESP_OK);
    CHECK(dgx_romfs_size(&fs) == image->size);
    CHECK(open_read(&b, &fs) == ESP_OK && dgx_romfs_verify(&fs) == ESP_OK);
    free(b.data);
}

/* a pack whose writing stopped inside the data of its last file: from there on the flash is erased, the block too */
static void written_in_part(const bytes_t *image)
{
    const uint32_t   size = be32(image->data + 8);
    dgx_romfs_t      fs;
    dgx_romfs_file_t file, last = {0};
    CHECK(dgx_romfs_open_memory(image->data, image->size, &fs) == ESP_OK);
    for (size_t i = 0; i < sizeof FILES / sizeof FILES[0]; ++i)
        if (dgx_romfs_find(&fs, FILES[i].path, &file) == ESP_OK && file.size && file.offset > last.offset) last = file;
    CHECK(last.size > 1 && last.offset + last.size <= size && size < image->size);
    bytes_t        b    = copy_of(image->data, image->size);
    const uint32_t stop = last.offset + last.size / 2;
    memset(b.data + stop, 0xff, b.size - stop);
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(!dgx_romfs_version(&fs) && dgx_romfs_verify(&fs) == ESP_ERR_NOT_SUPPORTED);
    CHECK(open_read(&b, &fs) == ESP_OK);
    CHECK(!dgx_romfs_version(&fs) && dgx_romfs_verify(&fs) == ESP_ERR_NOT_SUPPORTED);
    free(b.data);
}

/* a field of a tag not known is passed over */
static void new_field(const bytes_t *image)
{
    static uint8_t buffer[1 << 16];
    const uint32_t size = be32(image->data + 8), length = be32(image->data + size + 8);
    memcpy(buffer, image->data, size + 12);
    static const uint8_t field[12] = {0, 99, 0, 5, 'l', 'a', 't', 'e', 'r', 0, 0, 0};
    memcpy(buffer + size + 12, field, sizeof field);
    memcpy(buffer + size + 24, image->data + size + 12, length - 16);
    const uint32_t longer = length + sizeof field;
    put32(buffer + size + 8, longer);
    put32(buffer + size + longer - 4, crc_of(buffer, size + longer - 4));
    bytes_t     b = copy_of(buffer, size + longer);
    dgx_romfs_t fs;
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(fs.align == 64 && !strcmp(dgx_romfs_version(&fs), "1.4") && dgx_romfs_verify(&fs) == ESP_OK);
    free(b.data);
}

/* an image of another packer: names in no order, and a link that is not . or .. */
static void foreign(const bytes_t *image)
{
    dgx_romfs_t      fs;
    dgx_romfs_file_t file;
    bytes_t          b  = copy_of(image->data, image->size);
    uint32_t         at = header_of(&b, "a.txt");
    b.data[at + 16] = 'z';
    sum_header(&b, at);
    CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == ESP_OK);
    CHECK(dgx_romfs_find(&fs, "z.txt", &file) == ESP_OK && file.size == 3);
    CHECK(dgx_romfs_find(&fs, "d/b.bin", &file) == ESP_OK);
    CHECK(dgx_romfs_find(&fs, RU, &file) == ESP_OK);

    put32(b.data + at, be32(b.data + at) & ~7u); /* type 0, a hard link */
    sum_header(&b, at);
    CHECK(dgx_romfs_find(&fs, "z.txt", &file) == ESP_ERR_NOT_FOUND);
    dgx_romfs_dir_t   dir;
    dgx_romfs_entry_t entry;
    CHECK(dgx_romfs_dir(&fs, "", &dir) == ESP_OK && dgx_romfs_next(&dir, &entry) == ESP_OK && !strcmp(entry.name, "d"));
    free(b.data);
}

static void without_block(const bytes_t *image)
{
    dgx_romfs_t fs;
    CHECK(be32(image->data + 8) == image->size);
    CHECK(dgx_romfs_open_memory(image->data, image->size, &fs) == ESP_OK);
    CHECK(!dgx_romfs_version(&fs) && fs.align == 16 && !strcmp(dgx_romfs_volume(&fs), "res"));
    program_is(&fs, NULL, 0);
    CHECK(dgx_romfs_verify(&fs) == ESP_ERR_NOT_SUPPORTED);
    files_and_dirs(&fs, true);
    CHECK(open_read(image, &fs) == ESP_OK && dgx_romfs_verify(&fs) == ESP_ERR_NOT_SUPPORTED);
    files_and_dirs(&fs, false);
}

/* an image as genromfs lays it out: its size is not a multiple of 1024, and zeros follow it */
static void as_genromfs(const bytes_t *image)
{
    const uint32_t size = be32(image->data + 8);
    CHECK(size % 1024 && image->size % 1024 == 0);
    for (int mapped = 0; mapped < 2; ++mapped) {
        dgx_romfs_t fs;
        CHECK((mapped ? dgx_romfs_open_memory(image->data, image->size, &fs) : open_read(image, &fs)) == ESP_OK);
        CHECK(!strcmp(dgx_romfs_volume(&fs), "rom 6949a1b2") && fs.align == 16 && dgx_romfs_size(&fs) == size);
        CHECK(!dgx_romfs_version(&fs) && dgx_romfs_verify(&fs) == ESP_ERR_NOT_SUPPORTED);
        files_and_dirs(&fs, mapped);
    }
}

/* a name of 127 bytes, the longest the packer takes, and a volume name of 31 */
static void long_names(const bytes_t *image)
{
    char path[2 + 127 + 1] = "n/";
    memset(path + 2, 'q', 127);
    dgx_romfs_t fs;
    for (int mapped = 0; mapped < 2; ++mapped) {
        CHECK((mapped ? dgx_romfs_open_memory(image->data, image->size, &fs) : open_read(image, &fs)) == ESP_OK);
        CHECK(!strcmp(dgx_romfs_volume(&fs), "abcdefghijklmnopqrstuvwxyz01234"));
        program_is(&fs, NULL, 0);
        dgx_romfs_file_t  file;
        dgx_romfs_dir_t   dir;
        dgx_romfs_entry_t entry;
        CHECK(dgx_romfs_find(&fs, path, &file) == ESP_OK && file.size == 600);
        CHECK(dgx_romfs_dir(&fs, "n", &dir) == ESP_OK && dgx_romfs_next(&dir, &entry) == ESP_OK);
        CHECK(!strcmp(entry.name, path + 2));
    }
}

/* every directory and file the image still shows; the depth is bounded by the offsets, which only grow */
static void walk(const dgx_romfs_t *fs, const char *path, int depth)
{
    dgx_romfs_dir_t   dir;
    dgx_romfs_entry_t entry;
    CHECK(depth < 16);
    if (depth >= 16 || dgx_romfs_dir(fs, path, &dir) != ESP_OK) return;
    for (int i = 0; i < 64 && dgx_romfs_next(&dir, &entry) == ESP_OK; ++i) {
        char sub[600];
        snprintf(sub, sizeof sub, "%s%s%s", path, *path ? "/" : "", entry.name);
        dgx_romfs_file_t file;
        (void)dgx_romfs_find(fs, sub, &file);
        if (entry.is_dir) {
            walk(fs, sub, depth + 1);
        } else {
            uint8_t        buf[256];
            const uint32_t n = entry.size < sizeof buf ? entry.size : sizeof buf;
            (void)dgx_romfs_read(fs, &entry.file, entry.size - n, buf, n);
            const uint8_t *data = dgx_romfs_data(fs, &entry.file);
            if (data && n) CHECK(!memcmp(data + entry.size - n, buf, n));
        }
    }
}

/* the logs of the many failures made on purpose are not wanted; the reports of the sanitizers still are */
static int hushed_err;

static void hush(void)
{
    fflush(stderr);
    hushed_err     = dup(2);
    const int null = open("/dev/null", O_WRONLY);
    __sanitizer_set_report_fd((void *)(intptr_t)hushed_err);
    dup2(null, 2);
    close(null);
}

static void unhush(void)
{
    fflush(stderr);
    dup2(hushed_err, 2);
    __sanitizer_set_report_fd((void *)(intptr_t)2);
    close(hushed_err);
}

/* a source whose read fails at one call, counted from 1 */
typedef struct {
    const bytes_t *b;
    long           calls, fail_at;
    esp_err_t      with;
} failing_t;

static esp_err_t read_failing(void *ctx, uint32_t offset, void *buf, size_t n)
{
    failing_t *f = ctx;
    if (++f->calls == f->fail_at) return f->with;
    return read_bytes((void *)f->b, offset, buf, n);
}

static bool all_zeros(const dgx_romfs_t *fs)
{
    static const dgx_romfs_t zeros;
    return !fs->source.read && !fs->source.mapped && !fs->source.ctx && !fs->source.size && !fs->size && !fs->root && !fs->align &&
           !fs->block && !fs->end && !fs->release && !memcmp(fs->volume, zeros.volume, sizeof fs->volume) &&
           !memcmp(fs->version, zeros.version, sizeof fs->version) && !fs->own;
}

/* every call of the pack in turn, up to the first error */
static esp_err_t use_all(failing_t *f)
{
    const dgx_romfs_source_t source = {.size = (uint32_t)f->b->size, .read = read_failing, .ctx = f};
    dgx_romfs_t              fs;
    esp_err_t                err = dgx_romfs_open_source(&source, &fs);
    if (err != ESP_OK) {
        CHECK(all_zeros(&fs));
        return err;
    }
    dgx_romfs_file_t  file;
    dgx_romfs_dir_t   dir;
    dgx_romfs_entry_t entry;
    uint8_t           buf[600];
    if ((err = dgx_romfs_find(&fs, "d/b.bin", &file)) != ESP_OK) return err;
    if ((err = dgx_romfs_dir(&fs, "d", &dir)) != ESP_OK) return err;
    while ((err = dgx_romfs_next(&dir, &entry)) == ESP_OK) {}
    if (err != ESP_ERR_NOT_FOUND || (f->fail_at && f->calls >= f->fail_at)) return err;
    if ((err = dgx_romfs_read(&fs, &file, 0, buf, file.size)) != ESP_OK) return err;
    return dgx_romfs_verify(&fs);
}

/* the read of the source fails at every call: the error comes back, and no "not found" of the source looks like an answer */
static void failing_source(const bytes_t *image)
{
    failing_t f = {.b = image};
    CHECK(use_all(&f) == ESP_OK);
    const long calls = f.calls;
    CHECK(calls > 20);
    static const struct {
        esp_err_t given, expected;
    } ERRORS[] = {{ESP_ERR_NO_MEM, ESP_ERR_NO_MEM}, {ESP_ERR_NOT_FOUND, ESP_FAIL}, {ESP_ERR_INVALID_ARG, ESP_FAIL}};
    long wrong = 0;
    hush();
    for (size_t i = 0; i < sizeof ERRORS / sizeof *ERRORS; ++i)
        for (long at = 1; at <= calls; ++at) {
            f = (failing_t){.b = image, .fail_at = at, .with = ERRORS[i].given};
            if (use_all(&f) != ERRORS[i].expected) wrong = at;
        }
    unhush();
    if (wrong) fprintf(stderr, "the error of the read number %ld did not come back\n", wrong);
    CHECK(!wrong);
}

/* the image of a pack followed by a block of the given fields; a NULL length: the true one */
static void block_case(const bytes_t *image, const uint8_t *fields, uint32_t n, const uint32_t *length, esp_err_t expected)
{
    static uint8_t buffer[1 << 16];
    const uint32_t size = be32(image->data + 8), whole_block = 12 + n + 4;
    memcpy(buffer, image->data, size);
    memcpy(buffer + size, "dgxromfs", 8);
    put32(buffer + size + 8, length ? *length : whole_block);
    memcpy(buffer + size + 12, fields, n);
    put32(buffer + size + 12 + n, crc_of(buffer, size + 12 + n));
    bytes_t     b = copy_of(buffer, size + whole_block);
    dgx_romfs_t fs;
    CHECK(open_read(&b, &fs) == expected);
    CHECK(expected == ESP_OK || all_zeros(&fs));
    if (expected != ESP_OK) CHECK(dgx_romfs_open_memory(b.data, b.size, &fs) == expected);
    free(b.data);
}

static void block_fields(const bytes_t *image)
{
    static const uint32_t lengths[] = {0, 18, 0xFFFFFFFCu};
    for (size_t i = 0; i < 3; ++i) block_case(image, (const uint8_t *)"", 0, &lengths[i], ESP_ERR_INVALID_SIZE);
    block_case(image, (const uint8_t *)"", 0, NULL, ESP_OK);

    static const uint8_t past[8] = {0, 99, 0, 5, 'l', 'a', 't', 'e'};
    block_case(image, past, sizeof past, NULL, ESP_ERR_INVALID_SIZE);

    uint8_t version[4 + 64] = {0, 1, 0, 64};
    memset(version + 4, 'v', 64);
    block_case(image, version, sizeof version, NULL, ESP_ERR_INVALID_SIZE);
    version[3]     = 63;
    version[4 + 63] = 0;
    block_case(image, version, sizeof version, NULL, ESP_OK);

    static const uint32_t bad[] = {0, 1, 8, 48, 8192, 0x80000000u}, good[] = {16, 4096};
    uint8_t               align[8] = {0, 2, 0, 4};
    for (size_t i = 0; i < 6; ++i) {
        put32(align + 4, bad[i]);
        block_case(image, align, sizeof align, NULL, ESP_ERR_INVALID_SIZE);
    }
    for (size_t i = 0; i < 2; ++i) {
        put32(align + 4, good[i]);
        block_case(image, align, sizeof align, NULL, ESP_OK);
    }

    /* a number of 4 bytes, then a name of 1 to 31 */
    static const uint8_t sizes[] = {0, 3, 4, 36, 5, 35};
    for (size_t i = 0; i < sizeof sizes; ++i) {
        uint8_t program[4 + 36] = {0, 3, 0, sizes[i]};
        memset(program + 8, 'n', sizes[i] > 4 ? sizes[i] - 4 : 0);
        block_case(image, program, 4 + (sizes[i] + 3u) / 4 * 4, NULL, i < 4 ? ESP_ERR_INVALID_SIZE : ESP_OK);
    }
}

static int open_files(void)
{
    DIR *d = opendir("/proc/self/fd");
    CHECK(d != NULL);
    int n = 0;
    while (d && readdir(d)) ++n;
    if (d) closedir(d);
    return n;
}

static void write_file(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(data, 1, n, f) == n);
    if (f) fclose(f);
}

/* a pack of a file through stdio: never mapped */
static void from_file(const bytes_t *image)
{
    const int   files = open_files();
    dgx_romfs_t fs;
    CHECK(dgx_romfs_open_file("build/pack.romfs", &fs) == ESP_OK);
    CHECK(!strcmp(dgx_romfs_volume(&fs), "res") && !strcmp(dgx_romfs_version(&fs), "1.4"));
    CHECK(dgx_romfs_verify(&fs) == ESP_OK);
    files_and_dirs(&fs, false);
    paths(&fs);
    dgx_romfs_close(&fs);
    CHECK(all_zeros(&fs));
    dgx_romfs_close(&fs);
    CHECK(all_zeros(&fs));

    CHECK(dgx_romfs_open_file("build/nope.romfs", &fs) == ESP_ERR_NOT_FOUND && all_zeros(&fs));
    CHECK(dgx_romfs_open_file("build/pack.romfs/x", &fs) == ESP_ERR_NOT_FOUND && all_zeros(&fs));
    CHECK(dgx_romfs_open_file("build", &fs) == ESP_ERR_INVALID_ARG && all_zeros(&fs));
    CHECK(dgx_romfs_open_file(NULL, &fs) == ESP_ERR_INVALID_ARG && all_zeros(&fs));
    CHECK(dgx_romfs_open_file("build/pack.romfs", NULL) == ESP_ERR_INVALID_ARG);

    write_file("build/bad.romfs", image->data, image->size / 2);
    CHECK(dgx_romfs_open_file("build/bad.romfs", &fs) == ESP_ERR_INVALID_SIZE && all_zeros(&fs));
    write_file("build/bad.romfs", "", 0);
    CHECK(dgx_romfs_open_file("build/bad.romfs", &fs) == ESP_ERR_INVALID_SIZE && all_zeros(&fs));
    /* sparse: 4 GB and a little more, of which nothing is written */
    CHECK(truncate("build/bad.romfs", (off_t)UINT32_MAX + 1) == 0);
    CHECK(dgx_romfs_open_file("build/bad.romfs", &fs) == ESP_ERR_INVALID_SIZE && all_zeros(&fs));
    CHECK(unlink("build/bad.romfs") == 0);
    CHECK(open_files() == files);

    /* a file that shrinks while it is open; larger than the buffer of stdio */
    static uint8_t buffer[1 << 18];
    FILE          *f = fopen("build/big.romfs", "rb");
    CHECK(f != NULL);
    if (!f) return;
    const size_t n = fread(buffer, 1, sizeof buffer, f);
    fclose(f);
    write_file("build/shrink.romfs", buffer, n);
    CHECK(dgx_romfs_open_file("build/shrink.romfs", &fs) == ESP_OK);
    dgx_romfs_file_t file;
    uint8_t          part[16];
    CHECK(dgx_romfs_find(&fs, "big", &file) == ESP_OK && file.size == 100000);
    CHECK(truncate("build/shrink.romfs", 512) == 0);
    CHECK(dgx_romfs_read(&fs, &file, file.size - sizeof part, part, sizeof part) == ESP_ERR_INVALID_SIZE);
    CHECK(dgx_romfs_verify(&fs) == ESP_ERR_INVALID_SIZE);
    dgx_romfs_close(&fs);
    CHECK(unlink("build/shrink.romfs") == 0);
    CHECK(open_files() == files);
}

/* on the computer a partition is the file <label>.romfs of DGX_ROMFS_DIR, read whole, so that its data has addresses */
static void from_partition(const bytes_t *image)
{
    const int   files = open_files();
    dgx_romfs_t fs;
    CHECK(setenv("DGX_ROMFS_DIR", "build", 1) == 0);
    CHECK(dgx_romfs_open_partition("pack", &fs) == ESP_OK);
    CHECK(open_files() == files);
    CHECK(!strcmp(dgx_romfs_volume(&fs), "res") && !strcmp(dgx_romfs_version(&fs), "1.4"));
    CHECK(dgx_romfs_verify(&fs) == ESP_OK);
    files_and_dirs(&fs, true);
    paths(&fs);
    dgx_romfs_close(&fs);
    CHECK(all_zeros(&fs));
    dgx_romfs_close(&fs);
    CHECK(all_zeros(&fs));

    CHECK(dgx_romfs_open_partition("nope", &fs) == ESP_ERR_NOT_FOUND && all_zeros(&fs));
    CHECK(dgx_romfs_open_partition(NULL, &fs) == ESP_ERR_INVALID_ARG && all_zeros(&fs));
    CHECK(dgx_romfs_open_partition("pack", NULL) == ESP_ERR_INVALID_ARG);
    static char label[5000];
    memset(label, 'x', sizeof label - 1);
    CHECK(dgx_romfs_open_partition(label, &fs) == ESP_ERR_INVALID_ARG && all_zeros(&fs));

    /* an erased partition; one with old bytes after the pack */
    static uint8_t buffer[1 << 16];
    memset(buffer, 0xFF, sizeof buffer);
    write_file("build/erased.romfs", buffer, sizeof buffer);
    CHECK(dgx_romfs_open_partition("erased", &fs) == ESP_ERR_INVALID_ARG && all_zeros(&fs));
    memcpy(buffer, image->data, image->size);
    write_file("build/erased.romfs", buffer, sizeof buffer);
    CHECK(dgx_romfs_open_partition("erased", &fs) == ESP_OK);
    CHECK(fs.source.size == image->size && dgx_romfs_verify(&fs) == ESP_OK);
    dgx_romfs_close(&fs);
    CHECK(unlink("build/erased.romfs") == 0);

    /* without DGX_ROMFS_DIR, the current directory */
    CHECK(unsetenv("DGX_ROMFS_DIR") == 0);
    CHECK(dgx_romfs_open_partition("pack", &fs) == ESP_ERR_NOT_FOUND);
    CHECK(chdir("build") == 0);
    CHECK(dgx_romfs_open_partition("pack", &fs) == ESP_OK);
    dgx_romfs_close(&fs);
    CHECK(chdir("..") == 0);
    CHECK(open_files() == files);
}

static bool there(const char *path) { return access(path, F_OK) == 0; }

/* on the computer a pack is installed as the file of its partition, the old one staying until the new one is whole */
static void installed(const bytes_t *image, const bytes_t *names)
{
    const int   files = open_files();
    dgx_romfs_t fs, res;
    uint32_t    crc = 0;
    CHECK(setenv("DGX_ROMFS_DIR", "build", 1) == 0);
    unlink("build/installed.romfs");
    CHECK(open_read(names, &fs) == ESP_OK && dgx_romfs_install(&fs, "installed", NULL, NULL) == ESP_OK);
    CHECK(dgx_romfs_open_partition("installed", &res) == ESP_OK && dgx_romfs_verify(&res) == ESP_OK);
    CHECK(!strcmp(dgx_romfs_volume(&res), dgx_romfs_volume(&fs)));
    dgx_romfs_close(&res);
    CHECK(dgx_romfs_open_file("build/pack.romfs", &fs) == ESP_OK);
    CHECK(dgx_romfs_install(&fs, "installed", NULL, NULL) == ESP_OK); /* over another */
    dgx_romfs_close(&fs);
    CHECK(dgx_romfs_open_partition("installed", &res) == ESP_OK && dgx_romfs_size(&res) == image->size);
    CHECK(dgx_romfs_crc32(&res, &crc) == ESP_OK && crc == be32(image->data + image->size - 4));
    files_and_dirs(&res, true);
    dgx_romfs_close(&res);
    CHECK(!there("build/installed.romfs.new"));

    /* a damaged one leaves the old one */
    bytes_t b = copy_of(names->data, names->size);
    b.data[b.size - 100] ^= 1;
    CHECK(open_read(&b, &fs) == ESP_OK && dgx_romfs_install(&fs, "installed", NULL, NULL) == ESP_ERR_INVALID_CRC);
    CHECK(dgx_romfs_open_partition("installed", &res) == ESP_OK && dgx_romfs_size(&res) == image->size);
    dgx_romfs_close(&res);
    free(b.data);

    CHECK(open_read(image, &fs) == ESP_OK);
    CHECK(dgx_romfs_install(&fs, NULL, NULL, NULL) == ESP_ERR_INVALID_ARG);
    static char label[5000];
    memset(label, 'x', sizeof label - 1);
    CHECK(dgx_romfs_install(&fs, label, NULL, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(setenv("DGX_ROMFS_DIR", "build/nowhere", 1) == 0);
    CHECK(dgx_romfs_install(&fs, "installed", NULL, NULL) == ESP_FAIL);
    CHECK(unsetenv("DGX_ROMFS_DIR") == 0);
    CHECK(unlink("build/installed.romfs") == 0);
    CHECK(open_files() == files);
}

/* the CRC32 a pack carries, from either kind of source */
static void carried_crc(const bytes_t *image, const bytes_t *plain)
{
    dgx_romfs_t fs;
    for (int mapped = 0; mapped < 2; ++mapped) {
        uint32_t crc = 0;
        CHECK((mapped ? dgx_romfs_open_memory(image->data, image->size, &fs) : open_read(image, &fs)) == ESP_OK);
        CHECK(dgx_romfs_crc32(&fs, &crc) == ESP_OK && crc == be32(image->data + image->size - 4));
        CHECK(crc == crc_of(image->data, image->size - 4));
        CHECK(dgx_romfs_crc32(&fs, NULL) == ESP_ERR_INVALID_ARG);
        dgx_romfs_close(&fs);
        CHECK(dgx_romfs_crc32(&fs, &crc) == ESP_ERR_INVALID_ARG && dgx_romfs_crc32(NULL, &crc) == ESP_ERR_INVALID_ARG);
        CHECK((mapped ? dgx_romfs_open_memory(plain->data, plain->size, &fs) : open_read(plain, &fs)) == ESP_OK);
        CHECK(dgx_romfs_crc32(&fs, &crc) == ESP_ERR_NOT_SUPPORTED);
    }
}

/* each byte of the image changed in turn: nothing is read outside the source, and verify() never takes it */
static void every_byte(const bytes_t *image)
{
    hush();
    const uint32_t size       = be32(image->data + 8);
    long           taken = -1, not_magic = -1;
    const int      before = check_failures;
    bytes_t        b      = copy_of(image->data, image->size);
    for (size_t at = 0; at < image->size; ++at) {
        for (int change = 0; change < 2; ++change) {
            b.data[at] = image->data[at] ^ (change ? 0x01 : 0xFF);
            for (int mapped = 0; mapped < 2; ++mapped) {
                dgx_romfs_t fs;
                if ((mapped ? dgx_romfs_open_memory(b.data, b.size, &fs) : open_read(&b, &fs)) != ESP_OK) continue;
                const esp_err_t verdict = dgx_romfs_verify(&fs);
                if (verdict == ESP_OK) taken = (long)at;
                const bool magic = at >= size && at < size + 8;
                if (magic != (verdict == ESP_ERR_NOT_SUPPORTED)) not_magic = (long)at;
                walk(&fs, "", 0);
                for (size_t i = 0; i < sizeof FILES / sizeof FILES[0]; ++i) {
                    dgx_romfs_file_t file;
                    uint8_t          buf[600];
                    if (dgx_romfs_find(&fs, FILES[i].path, &file) == ESP_OK && !file.is_dir)
                        (void)dgx_romfs_read(&fs, &file, 0, buf, file.size < sizeof buf ? file.size : sizeof buf);
                }
            }
        }
        b.data[at] = image->data[at];
    }
    free(b.data);
    unhush();
    if (check_failures != before) fprintf(stderr, "the checks above failed on an image with a byte changed\n");
    if (taken >= 0) fprintf(stderr, "verify() took the image with byte %ld changed\n", taken);
    if (not_magic >= 0) fprintf(stderr, "the magic of the block and verify() disagree at byte %ld\n", not_magic);
    CHECK(taken < 0);
    CHECK(not_magic < 0);
}

int main(void)
{
    bytes_t image = load("build/pack.romfs"), plain = load("build/noblock.romfs"), names = load("build/names.romfs"),
            genromfs = load("build/genromfs.romfs");
    whole(&image);
    damaged(&image);
    stale(&image);
    written_in_part(&image);
    new_field(&image);
    foreign(&image);
    without_block(&plain);
    as_genromfs(&genromfs);
    long_names(&names);
    block_fields(&image);
    failing_source(&image);
    from_file(&image);
    from_partition(&image);
    carried_crc(&image, &plain);
    installed(&image, &names);
    every_byte(&image);
    CHECK(!outside);
    free(image.data);
    free(plain.data);
    free(names.data);
    free(genromfs.data);
    CHECK_DONE();
}

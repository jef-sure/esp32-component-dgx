/*
 * romfs.c: a romfs image and the block after it, read in place, see dgx_romfs.h; tools/dgx_romfs.py writes them.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * romfs, as romfs.txt of genromfs tells it, all numbers big-endian. The image starts with "-rom1fs-", its size, a word
 * that makes the sum of the words of the first 512 bytes 0, and the name of the volume, zero-ended and padded to 16.
 * The headers of the root directory follow. A header is 16 bytes, the name, zero-ended and padded to 16, and the data
 * of a file: the offset of the next header of its directory with the type in the low 3 bits (and 8 for a program),
 * 0 for the last; spec.info, the first header of its list for a directory; the size; and a word that makes the sum of
 * the header and the name 0.
 *
 * The block, right after the image: "dgxromfs", its length from there to the CRC32 inclusive, fields of a tag of 2
 * bytes, a length of 2 and the value padded to 4 - tag 1 the version, tag 2 the alignment, 4 bytes, tag 3 the number
 * of the program the pack is made for, 4 bytes, and its name -, and the CRC32 of the image and the block before it.
 *
 * The offsets of a list and of the list of a directory only grow, as genromfs and the packer lay them out. The reader
 * holds an image to that, so no list of a damaged one comes back to where it has been, and every walk ends.
 */
#include "dgx_romfs.h"

#include <string.h>

#include "esp_log.h"
#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
#endif

static const char *TAG = "DGX ROMFS";

enum {
    CHUNK     = 16,  /* headers and names are padded to it, and read by it */
    SUMMED    = 512, /* bytes under the sum of the volume header */
    NAME_ROOM = 256, /* the longest name read, its zero counted */
    PATH_MOST = 255,
    PIECE     = 256, /* of a source that is not mapped, for the CRC32 */
    T_DIR     = 1,
    T_FILE    = 2,
    TAG_VERSION = 1,
    TAG_ALIGN   = 2,
    TAG_PROGRAM = 3,
    ALIGN_LEAST = 16,
    ALIGN_MOST  = 4096,
};

static const uint8_t BLOCK_MAGIC[8] = {'d', 'g', 'x', 'r', 'o', 'm', 'f', 's'};

/* a header: where the next one of its list is, what it names and where its data is */
typedef struct {
    uint32_t next, spec, size, data;
    uint8_t  type;
    bool     named; /* its name is the one asked for */
} node_t;

static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return be16(p) << 16 | be16(p + 2); }

static esp_err_t broken(esp_err_t err, const char *what, uint32_t at)
{
    ESP_LOGE(TAG, "a damaged romfs image: %s, at byte %u", what, (unsigned)at);
    return err;
}

/*
 * n bytes of a source that is not mapped, from offset, which are within its size. ESP_ERR_NOT_FOUND is what this reader
 * says of a missing file and of the end of a directory, and ESP_ERR_INVALID_ARG of a path or a pack that is not one, so
 * those of a source become ESP_FAIL.
 */
static esp_err_t source_read(const dgx_romfs_t *fs, uint32_t offset, void *buf, size_t n)
{
    esp_err_t err = fs->source.read(fs->source.ctx, offset, buf, n);
    if (err == ESP_OK) return ESP_OK;
    ESP_LOGE(TAG, "the source does not give %u bytes at %u: %s", (unsigned)n, (unsigned)offset, esp_err_to_name(err));
    return err == ESP_ERR_NOT_FOUND || err == ESP_ERR_INVALID_ARG ? ESP_FAIL : err;
}

/* n bytes of the source from offset, which are within its size: where they lie, or read into buf */
static esp_err_t fetch(const dgx_romfs_t *fs, uint32_t offset, uint8_t *buf, uint32_t n, const uint8_t **bytes)
{
    if (fs->source.mapped) {
        *bytes = (const uint8_t *)fs->source.mapped + offset;
        return ESP_OK;
    }
    *bytes = buf;
    return source_read(fs, offset, buf, n);
}

static uint32_t sum_words(const uint8_t *p, uint32_t n)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < n; i += 4) sum += be32(p + i);
    return sum;
}

/*
 * The header at offset at, within the image and with its sum. Its name is held against the want_length bytes of want,
 * if any, and copied to name, of NAME_ROOM bytes, if that is given.
 */
static esp_err_t header(const dgx_romfs_t *fs, uint32_t at, const char *want, size_t want_length, char *name, node_t *node)
{
    uint8_t        buf[CHUNK];
    const uint8_t *p;
    if (at % CHUNK || at < fs->root || at > fs->size - CHUNK) return broken(ESP_ERR_INVALID_SIZE, "a header out of the image", at);
    esp_err_t err = fetch(fs, at, buf, CHUNK, &p);
    if (err != ESP_OK) return err;
    const uint32_t next = be32(p);
    uint32_t       sum  = sum_words(p, CHUNK);
    node->next          = next & ~(uint32_t)15;
    node->type          = next & 7;
    node->spec          = be32(p + 4);
    node->size          = be32(p + 8);
    node->named         = want != NULL && want_length < NAME_ROOM;

    uint32_t pos = at + CHUNK;
    for (uint32_t length = 0;; length += CHUNK) {
        if (length == NAME_ROOM) return broken(ESP_ERR_INVALID_SIZE, "a name of more than 255 bytes", at);
        if (pos > fs->size - CHUNK) return broken(ESP_ERR_INVALID_SIZE, "a name that reaches out of the image", at);
        if ((err = fetch(fs, pos, buf, CHUNK, &p)) != ESP_OK) return err;
        sum += sum_words(p, CHUNK);
        pos += CHUNK;
        const uint8_t *end  = memchr(p, 0, CHUNK);
        const uint32_t part = end ? (uint32_t)(end - p) : CHUNK;
        if (node->named) node->named = length + part <= want_length && !memcmp(want + length, p, part);
        if (name) memcpy(name + length, p, part);
        if (end) {
            if (node->named) node->named = length + part == want_length;
            if (name) name[length + part] = 0;
            break;
        }
    }
    node->data = pos;
    if (sum) return broken(ESP_ERR_INVALID_CRC, "a wrong sum of a header", at);
    if (node->next && node->next <= at) return broken(ESP_ERR_INVALID_SIZE, "a list that turns back", at);
    if (node->type == T_FILE && node->size > fs->size - pos) return broken(ESP_ERR_INVALID_SIZE, "a file longer than the image", at);
    return ESP_OK;
}

/* the header at at as a file or a directory; the list of a directory lies after its header */
static esp_err_t entry_of(uint32_t at, const node_t *node, dgx_romfs_file_t *file)
{
    if (node->type == T_DIR) {
        if (node->spec <= at) return broken(ESP_ERR_INVALID_SIZE, "a directory whose list lies before it", at);
        *file = (dgx_romfs_file_t){.offset = node->spec, .is_dir = true};
    } else {
        *file = (dgx_romfs_file_t){.offset = node->data, .size = node->size};
    }
    return ESP_OK;
}

/* the entry of a name, of length bytes, in the list that starts at at */
static esp_err_t lookup(const dgx_romfs_t *fs, uint32_t at, const char *name, size_t length, dgx_romfs_file_t *file)
{
    while (at) { /* no stop at a later name: the names of another packer are in no order */
        node_t    node;
        esp_err_t err = header(fs, at, name, length, NULL, &node);
        if (err != ESP_OK) return err;
        if (node.named && (node.type == T_DIR || node.type == T_FILE)) return entry_of(at, &node, file);
        at = node.next;
    }
    return ESP_ERR_NOT_FOUND;
}

static bool opened(const dgx_romfs_t *fs) { return fs && fs->root; }

esp_err_t dgx_romfs_find(const dgx_romfs_t *fs, const char *path, dgx_romfs_file_t *file)
{
    if (!opened(fs) || !path || !file) return ESP_ERR_INVALID_ARG;
    if (*path == '/') ++path;
    size_t length   = strnlen(path, PATH_MOST + 2);
    bool   dir_only = false;
    if (length && path[length - 1] == '/') {
        dir_only = true;
        if (!--length) return ESP_ERR_INVALID_ARG; /* "//" */
    }
    if (length > PATH_MOST) return ESP_ERR_INVALID_ARG;
    /* the whole path is looked over first: a bad one is bad whatever the pack holds */
    for (size_t from = 0, to = 0; length && to <= length; ++to) {
        if (to < length && path[to] != '/') continue;
        const size_t n = to - from;
        if (!n || (path[from] == '.' && (n == 1 || (n == 2 && path[from + 1] == '.')))) return ESP_ERR_INVALID_ARG;
        from = to + 1;
    }

    dgx_romfs_file_t found = {.offset = fs->root, .is_dir = true};
    for (size_t from = 0; from < length;) {
        const char  *slash = memchr(path + from, '/', length - from);
        const size_t n     = slash ? (size_t)(slash - path) - from : length - from;
        if (!found.is_dir) return ESP_ERR_NOT_FOUND;
        const esp_err_t err = lookup(fs, found.offset, path + from, n, &found);
        if (err != ESP_OK) {
            if (err != ESP_ERR_NOT_FOUND) ESP_LOGE(TAG, "while looking for \"%s\"", path);
            return err;
        }
        from += n + 1;
    }
    if (dir_only && !found.is_dir) return ESP_ERR_INVALID_ARG;
    *file = found;
    return ESP_OK;
}

/* file lies within the image */
static bool within(const dgx_romfs_t *fs, const dgx_romfs_file_t *file)
{
    return file->offset <= fs->size && file->size <= fs->size - file->offset;
}

const void *dgx_romfs_data(const dgx_romfs_t *fs, const dgx_romfs_file_t *file)
{
    if (!opened(fs) || !file || !fs->source.mapped || file->is_dir || !within(fs, file)) return NULL;
    return (const uint8_t *)fs->source.mapped + file->offset;
}

esp_err_t dgx_romfs_read(const dgx_romfs_t *fs, const dgx_romfs_file_t *file, uint32_t offset, void *buf, size_t n)
{
    if (!opened(fs) || !file || file->is_dir || !within(fs, file) || (!buf && n)) return ESP_ERR_INVALID_ARG;
    if (offset > file->size || n > file->size - offset) return ESP_ERR_INVALID_SIZE;
    if (!n) return ESP_OK;
    if (fs->source.mapped) {
        memcpy(buf, (const uint8_t *)fs->source.mapped + file->offset + offset, n);
        return ESP_OK;
    }
    return source_read(fs, file->offset + offset, buf, n);
}

esp_err_t dgx_romfs_dir(const dgx_romfs_t *fs, const char *path, dgx_romfs_dir_t *dir)
{
    if (!dir) return ESP_ERR_INVALID_ARG;
    dir->fs   = NULL;
    dir->next = 0;
    dgx_romfs_file_t file;
    const esp_err_t  err = dgx_romfs_find(fs, path, &file);
    if (err != ESP_OK) return err;
    if (!file.is_dir) return ESP_ERR_INVALID_ARG;
    dir->fs   = fs;
    dir->next = file.offset;
    return ESP_OK;
}

esp_err_t dgx_romfs_next(dgx_romfs_dir_t *dir, dgx_romfs_entry_t *entry)
{
    if (!dir || !opened(dir->fs) || !entry) return ESP_ERR_INVALID_ARG;
    while (dir->next) {
        const uint32_t at = dir->next;
        node_t         node;
        esp_err_t      err = header(dir->fs, at, NULL, 0, dir->name, &node);
        if (err != ESP_OK) return err;
        dir->next = node.next;
        if (node.type != T_DIR && node.type != T_FILE) continue;
        if (!strcmp(dir->name, ".") || !strcmp(dir->name, "..")) continue;
        /* a name a program may put into a path of its own */
        if (!dir->name[0] || strchr(dir->name, '/')) return broken(ESP_ERR_INVALID_SIZE, "an empty name or one with a /", at);
        if ((err = entry_of(at, &node, &entry->file)) != ESP_OK) return err;
        entry->name   = dir->name;
        entry->size   = entry->file.size;
        entry->is_dir = entry->file.is_dir;
        return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}

/* the CRC32 of zlib.crc32 over pieces: 0 to begin with, then what the piece before gave */
static uint32_t crc32_of(uint32_t crc, const uint8_t *p, uint32_t n)
{
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(crc, p, n); /* in ROM, it turns the value over on the way in and out itself */
#else
    static const uint32_t table[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
                                       0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        crc = crc >> 4 ^ table[crc & 15];
        crc = crc >> 4 ^ table[crc & 15];
    }
    return ~crc;
#endif
}

/* the length of the block at fs->block, held to the bounds of the source */
static esp_err_t block_length(const dgx_romfs_t *fs, uint32_t *length)
{
    uint8_t        buf[12];
    const uint8_t *p;
    const uint32_t at = fs->block, left = fs->source.size - at;
    if (left < sizeof buf) return broken(ESP_ERR_INVALID_SIZE, "the block after the image is cut short", at);
    const esp_err_t err = fetch(fs, at, buf, sizeof buf, &p);
    if (err != ESP_OK) return err;
    *length = be32(p + 8);
    if (*length < 16 || *length % 4 || *length > left)
        return broken(ESP_ERR_INVALID_SIZE, "the length of the block after the image", at + 8);
    return ESP_OK;
}

/* the version, the alignment and the program of the block, if the image is followed by one */
static esp_err_t read_block(dgx_romfs_t *fs)
{
    uint8_t        buf[64];
    const uint8_t *p;
    if (fs->source.size - fs->size < sizeof BLOCK_MAGIC) return ESP_OK;
    esp_err_t err = fetch(fs, fs->size, buf, sizeof BLOCK_MAGIC, &p);
    if (err != ESP_OK || memcmp(p, BLOCK_MAGIC, sizeof BLOCK_MAGIC)) return err;
    fs->block = fs->size;
    uint32_t length;
    if ((err = block_length(fs, &length)) != ESP_OK) return err;
    fs->end            = fs->block + length;
    const uint32_t end = fs->block + length - 4; /* where the CRC32 is */
    for (uint32_t at = fs->block + 12; at < end;) {
        if (end - at < 4) return broken(ESP_ERR_INVALID_SIZE, "a field of the block is cut short", at);
        if ((err = fetch(fs, at, buf, 4, &p)) != ESP_OK) return err;
        const uint32_t tag = be16(p), n = be16(p + 2), padded = (n + 3) & ~3u;
        at += 4;
        if (padded > end - at) return broken(ESP_ERR_INVALID_SIZE, "a field of the block is cut short", at - 4);
        if (tag == TAG_VERSION) {
            if (n >= sizeof fs->version) return broken(ESP_ERR_INVALID_SIZE, "a version of more than 63 bytes", at - 4);
            if ((err = fetch(fs, at, buf, n, &p)) != ESP_OK) return err;
            memcpy(fs->version, p, n);
            fs->version[n] = 0;
        } else if (tag == TAG_ALIGN) {
            if (n != 4) return broken(ESP_ERR_INVALID_SIZE, "an alignment of other than 4 bytes", at - 4);
            if ((err = fetch(fs, at, buf, 4, &p)) != ESP_OK) return err;
            fs->align = be32(p);
            if (fs->align < ALIGN_LEAST || fs->align > ALIGN_MOST || (fs->align & (fs->align - 1)))
                return broken(ESP_ERR_INVALID_SIZE, "an alignment that is not a power of two from 16 to 4096", at);
        } else if (tag == TAG_PROGRAM) {
            if (n < 5 || n - 4 >= sizeof fs->program)
                return broken(ESP_ERR_INVALID_SIZE, "a program of no name or one of more than 31 bytes", at - 4);
            if ((err = fetch(fs, at, buf, n, &p)) != ESP_OK) return err;
            fs->program_number = be32(p);
            memcpy(fs->program, p + 4, n - 4);
            fs->program[n - 4] = 0;
        } /* a tag of a later DGX is passed over */
        at += padded;
    }
    return ESP_OK;
}

/* the volume header: its mark, the size, the sum, the name and where the root starts; then the block */
static esp_err_t read_volume(dgx_romfs_t *fs)
{
    uint8_t        buf[CHUNK];
    const uint8_t *p;
    if (fs->source.size < 2 * CHUNK) return broken(ESP_ERR_INVALID_SIZE, "shorter than the header of a volume", 0);
    esp_err_t err = fetch(fs, 0, buf, CHUNK, &p);
    if (err != ESP_OK) return err;
    if (memcmp(p, "-rom1fs-", 8)) {
        ESP_LOGE(TAG, "not a romfs image: no -rom1fs- at its start");
        return ESP_ERR_INVALID_ARG;
    }
    fs->size = be32(p + 8);
    if (fs->size > fs->source.size) return broken(ESP_ERR_INVALID_SIZE, "the image is longer than its source, cut short", 8);
    if (fs->size < 2 * CHUNK) return broken(ESP_ERR_INVALID_SIZE, "a size too small for a volume", 8);

    const uint32_t summed = (fs->size < SUMMED ? fs->size : SUMMED) & ~3u;
    uint32_t       sum    = 0;
    for (uint32_t at = 0; at < summed; at += CHUNK) {
        const uint32_t n = summed - at < CHUNK ? summed - at : CHUNK;
        if ((err = fetch(fs, at, buf, n, &p)) != ESP_OK) return err;
        sum += sum_words(p, n);
    }
    if (sum) return broken(ESP_ERR_INVALID_CRC, "a wrong sum of the volume header", 12);

    uint32_t pos = CHUNK;
    for (uint32_t length = 0;; length += CHUNK) {
        if (pos > fs->size - CHUNK) return broken(ESP_ERR_INVALID_SIZE, "the name of the volume reaches out of the image", CHUNK);
        if ((err = fetch(fs, pos, buf, CHUNK, &p)) != ESP_OK) return err;
        pos += CHUNK;
        const uint8_t *end  = memchr(p, 0, CHUNK);
        uint32_t       part = end ? (uint32_t)(end - p) : CHUNK;
        if (length < sizeof fs->volume - 1) {
            const uint32_t room = sizeof fs->volume - 1 - length;
            memcpy(fs->volume + length, p, part < room ? part : room);
        }
        if (end) break;
    }
    if (pos > fs->size - CHUNK) return broken(ESP_ERR_INVALID_SIZE, "no entries after the name of the volume", pos);
    fs->root = pos;
    fs->end  = fs->size;
    return read_block(fs);
}

esp_err_t dgx_romfs_open_source(const dgx_romfs_source_t *source, dgx_romfs_t *fs)
{
    if (!fs) return ESP_ERR_INVALID_ARG;
    const dgx_romfs_source_t given = source ? *source : (dgx_romfs_source_t){0};
    *fs                            = (dgx_romfs_t){.source = given, .align = ALIGN_LEAST};
    if (!given.mapped && !given.read) {
        *fs = (dgx_romfs_t){0};
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = read_volume(fs);
    if (err == ESP_OK && given.mapped && (uintptr_t)given.mapped % fs->align) {
        ESP_LOGW(TAG, "the image lies at an address that is not a multiple of %u", (unsigned)fs->align);
        err = ESP_ERR_INVALID_ARG;
    }
    if (err != ESP_OK) *fs = (dgx_romfs_t){0};
    return err;
}

esp_err_t dgx_romfs_open_memory(const void *data, size_t size, dgx_romfs_t *fs)
{
    const dgx_romfs_source_t source = {.size = size > UINT32_MAX ? UINT32_MAX : (uint32_t)size, .mapped = data};
    return dgx_romfs_open_source(&source, fs);
}

void dgx_romfs_close(dgx_romfs_t *fs)
{
    if (!fs) return;
    if (fs->release) fs->release(fs);
    *fs = (dgx_romfs_t){0};
}

const char *dgx_romfs_volume(const dgx_romfs_t *fs) { return fs ? fs->volume : ""; }

const char *dgx_romfs_version(const dgx_romfs_t *fs) { return fs && fs->version[0] ? fs->version : NULL; }

const char *dgx_romfs_program(const dgx_romfs_t *fs, uint32_t *number)
{
    const bool named = fs && fs->program[0];
    if (number) *number = named ? fs->program_number : 0;
    return named ? fs->program : NULL;
}

uint32_t dgx_romfs_size(const dgx_romfs_t *fs) { return opened(fs) ? fs->end : 0; }

esp_err_t dgx_romfs_crc32(const dgx_romfs_t *fs, uint32_t *crc)
{
    if (!opened(fs) || !crc) return ESP_ERR_INVALID_ARG;
    if (!fs->block) return ESP_ERR_NOT_SUPPORTED;
    uint8_t         buf[4];
    const uint8_t  *p;
    const esp_err_t err = fetch(fs, fs->end - 4, buf, 4, &p);
    if (err == ESP_OK) *crc = be32(p);
    return err;
}

esp_err_t dgx_romfs_verify(const dgx_romfs_t *fs)
{
    if (!opened(fs)) return ESP_ERR_INVALID_ARG;
    if (!fs->block) {
        ESP_LOGW(TAG, "no block after the image: it has no CRC32 to check");
        return ESP_ERR_NOT_SUPPORTED;
    }
    uint32_t  length;
    esp_err_t err = block_length(fs, &length);
    if (err != ESP_OK) return err;
    const uint32_t end = fs->block + length - 4;
    uint8_t        buf[PIECE];
    const uint8_t *p;
    uint32_t       crc = 0;
    if (fs->source.mapped) {
        crc = crc32_of(0, fs->source.mapped, end);
    } else {
        for (uint32_t at = 0; at < end;) {
            const uint32_t n = end - at < PIECE ? end - at : PIECE;
            if ((err = fetch(fs, at, buf, n, &p)) != ESP_OK) return err;
            crc = crc32_of(crc, p, n);
            at += n;
        }
    }
    if ((err = fetch(fs, end, buf, 4, &p)) != ESP_OK) return err;
    if (be32(p) != crc) return broken(ESP_ERR_INVALID_CRC, "a wrong CRC32 of the image and its block", end);
    return ESP_OK;
}

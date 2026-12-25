/*
 * dgx_romfs.c
 *
 *  The commands romfs of the Tcl interpreter, described in dgx_romfs.tcmd:
 *  pictures and fonts of a pack made references, a file read as a text or
 *  bytes, directories listed. What a picture or a font needs, its record and,
 *  from a source that is not mapped, a copy of its file, comes from the
 *  drawing memory. A text and bytes are read straight into the value.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdio.h>
#include <string.h>

#include "../dgx_tcl_priv.h"
#include "dgx_font_file.h"
#include "dgx_image_file.h"
#include "dgx_jpeg.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_romfs.h"
#include "draw_memory.h"

#include "dgx_romfs_tcl.h"

/* the longest message of an error with a path: the words and a path of 255 bytes */
#define MESSAGE_MAX 384

/* the longest path dgx_romfs.h takes, in bytes */
#define PATH_MOST 255

/* an error of the pack: the message, with the path in it, and -errorcode ESP_ERR with the name and number of err */
static __attribute__((format(printf, 3, 0))) dgx_tcl_status_t failed(dgx_tcl_call_t *call, esp_err_t err, const char *format,
                                                                      const char *path)
{
    char message[MESSAGE_MAX];
    snprintf(message, sizeof message, format, path);
    return dgx_tcl_error_code(call, message, "ESP_ERR", esp_err_to_name(err), err);
}

/* a source that did not give its bytes, or a damaged image */
static dgx_tcl_status_t read_failed(dgx_tcl_call_t *call, esp_err_t err, const char *path)
{
    char message[MESSAGE_MAX];
    snprintf(message, sizeof message, "can't read \"%.255s\": %s", path, esp_err_to_name(err));
    return dgx_tcl_error_code(call, message, "ESP_ERR", esp_err_to_name(err), err);
}

/*
 * What looking for a path returned. ESP_ERR_INVALID_ARG is that of a pack that is not open, which does not find even
 * its root, or of a path that is not one: the reader gives none of a source on.
 */
static dgx_tcl_status_t pack_failed(dgx_tcl_call_t *call, const dgx_romfs_t *pack, esp_err_t err, const char *path)
{
    if (err == ESP_ERR_NOT_FOUND) return failed(call, err, "\"%.255s\" is not in the pack", path);
    if (err != ESP_ERR_INVALID_ARG) return read_failed(call, err, path);
    dgx_romfs_file_t root;
    if (dgx_romfs_find(pack, "", &root) == ESP_ERR_INVALID_ARG) return failed(call, err, "can't read \"%.255s\": the pack is not open", path);
    /* the length the reader counts: without a "/" at either end */
    const char *from   = *path == '/' ? path + 1 : path;
    size_t      length = strlen(from);
    if (length && from[length - 1] == '/') --length;
    return failed(call, err, length > PATH_MOST ? "bad path \"%.255s\": longer than 255 bytes" : "bad path \"%.255s\"", path);
}

/* whether the path can be a string of C, which dgx_romfs.h takes: one with a NUL would be cut; false with the error set */
static bool path_ok(dgx_tcl_call_t *call, dgx_tcl_str_t path)
{
    if (!memchr(path.text, 0, path.len)) return true;
    failed(call, ESP_ERR_INVALID_ARG, "bad path \"%.255s\": a NUL in it", path.text);
    return false;
}

/* the file or directory at a path; false with the error set */
static bool find(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path, dgx_romfs_file_t *file)
{
    if (!path_ok(call, path)) return false;
    const esp_err_t err = dgx_romfs_find(pack, path.text, file);
    if (err == ESP_OK) return true;
    pack_failed(call, pack, err, path.text);
    return false;
}

/* the file at a path, no directory; false with the error set */
static bool find_file(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path, dgx_romfs_file_t *file)
{
    if (!find(call, pack, path, file)) return false;
    if (!file->is_dir) return true;
    failed(call, ESP_ERR_INVALID_ARG, "\"%.255s\" is a directory", path.text);
    return false;
}

/*
 * The bytes of a file for a picture or a font: where they lie in a mapped pack, or read into a copy of the drawing
 * memory, *copy, which is NULL for those that lie in the pack and for an empty file. what names the thing in the errors
 * of memory. false with the error set.
 */
static bool file_bytes(dgx_tcl_call_t *call, const dgx_romfs_t *pack, const dgx_romfs_file_t *file, const char *path, const char *what,
                       const void **bytes, void **copy, dgx_tcl_memory_t **memory)
{
    *copy  = NULL;
    *bytes = dgx_romfs_data(pack, file);
    if (*bytes) return true;
    *bytes = "";
    if (!file->size) return true;
    if (!(*copy = dgx_tcl_draw_alloc(call, file->size, what, what, memory))) return false;
    const esp_err_t err = dgx_romfs_read(pack, file, 0, *copy, file->size);
    if (err != ESP_OK) {
        dgx_tcl_draw_free(*memory, *copy, file->size);
        read_failed(call, err, path);
        return false;
    }
    *bytes = *copy;
    return true;
}

dgx_tcl_status_t dgx_tcl_romfs_picture(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path)
{
    dgx_romfs_file_t  file;
    dgx_tcl_memory_t *memory = NULL;
    const void       *bytes;
    void             *copy;
    char              what[MESSAGE_MAX];
    if (!find_file(call, pack, path, &file)) return DGX_TCL_ERROR;
    snprintf(what, sizeof what, "the picture \"%.255s\"", path.text);
    if (!file_bytes(call, pack, &file, path.text, what, &bytes, &copy, &memory)) return DGX_TCL_ERROR;
    dgx_image_file_t *picture = dgx_tcl_draw_record(call, sizeof *picture, copy, copy ? file.size : 0, memory, what);
    if (!picture) return DGX_TCL_ERROR;
    const esp_err_t err = dgx_image_file_open(bytes, file.size, picture);
    if (err != ESP_OK) {
        dgx_tcl_draw_record_release(picture);
        return failed(call, err,
                      err == ESP_ERR_INVALID_VERSION ? "\"%.255s\" is a file of pictures of a later DGX"
                                                     : "\"%.255s\" is not a file of pictures DGX reads",
                      path.text);
    }
    return dgx_tcl_return_ref(call, &dgx_tcl_image_picture_type, picture);
}

dgx_tcl_status_t dgx_tcl_romfs_jpeg(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path)
{
    dgx_romfs_file_t  file;
    dgx_tcl_memory_t *memory = NULL;
    const void       *bytes;
    void             *copy;
    char              what[MESSAGE_MAX];
    if (!find_file(call, pack, path, &file)) return DGX_TCL_ERROR;
    snprintf(what, sizeof what, "the picture \"%.255s\"", path.text);
    if (!file_bytes(call, pack, &file, path.text, what, &bytes, &copy, &memory)) return DGX_TCL_ERROR;
    /* the marker every JPEG begins with; the rest is read when it is drawn, so no decoder is brought in here */
    const uint8_t *head = bytes;
    if (file.size < 2 || head[0] != 0xff || head[1] != 0xd8) {
        if (copy) dgx_tcl_draw_free(memory, copy, file.size);
        return failed(call, ESP_ERR_INVALID_ARG, "\"%.255s\" is not a JPEG picture", path.text);
    }
    dgx_jpeg_t *jpeg = dgx_tcl_draw_record(call, sizeof *jpeg, copy, copy ? file.size : 0, memory, what);
    if (!jpeg) return DGX_TCL_ERROR;
    jpeg->data = bytes, jpeg->size = file.size;
    return dgx_tcl_return_ref(call, &dgx_tcl_jpeg_type, jpeg);
}

/* what dgx_font_file.h returned for a file that is no font of its */
static dgx_tcl_status_t font_failed(dgx_tcl_call_t *call, esp_err_t err, const char *path)
{
    return failed(call, err,
                  err == ESP_ERR_INVALID_VERSION ? "\"%.255s\" is a font file of a later DGX" : "\"%.255s\" is not a font file DGX reads",
                  path);
}

dgx_tcl_status_t dgx_tcl_romfs_font(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path)
{
    dgx_romfs_file_t  file;
    dgx_tcl_memory_t *memory = NULL;
    const void       *bytes;
    void             *copy;
    size_t            need;
    char              what[MESSAGE_MAX];
    if (!find_file(call, pack, path, &file)) return DGX_TCL_ERROR;
    snprintf(what, sizeof what, "the font \"%.255s\"", path.text);
    if (!file_bytes(call, pack, &file, path.text, what, &bytes, &copy, &memory)) return DGX_TCL_ERROR;
    esp_err_t err = dgx_font_file_memory(bytes, file.size, &need);
    if (err != ESP_OK) {
        if (copy) dgx_tcl_draw_free(memory, copy, file.size);
        return font_failed(call, err, path.text);
    }
    void *record = dgx_tcl_draw_record(call, need, copy, copy ? file.size : 0, memory, what);
    if (!record) return DGX_TCL_ERROR;
    const dgx_font_t *font;
    err = dgx_font_file_load(bytes, file.size, record, need, &font);
    if (err != ESP_OK) {
        dgx_tcl_draw_record_release(record);
        return font_failed(call, err, path.text);
    }
    /* the font lies at the start of the memory given, the object of the record, by which the release finds it */
    return dgx_tcl_return_ref(call, &dgx_tcl_draw_font_type, (void *)font);
}

/* whether the bytes are UTF-8 as the standard has it: whole sequences, none too long, no surrogates */
static bool utf8_ok(const char *text, size_t len)
{
    for (size_t i = 0; i < len;) {
        uint32_t     cp;
        const size_t n = dgxt_utf8_get(text + i, len - i, &cp);
        /* a byte from 0x80 on alone is no character */
        if ((n == 1 && (unsigned char)text[i] >= 0x80) || (cp >= 0xd800 && cp <= 0xdfff)) return false;
        i += n;
    }
    return true;
}

/* out of memory of the interpreter, as its own commands give it */
static dgx_tcl_status_t no_memory(dgx_tcl_call_t *call)
{
    dgxt_value_t v;
    dgxt_fail_nomem(&v);
    dgx_tcl_return_value(call, v);
    return DGX_TCL_ERROR;
}

static dgx_tcl_status_t not_text(dgx_tcl_call_t *call, const char *path)
{
    return failed(call, ESP_ERR_INVALID_ARG, "\"%.255s\" is not UTF-8 text: -bytes gives its bytes", path);
}

dgx_tcl_status_t dgx_tcl_romfs_read(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path, bool bytes)
{
    dgx_romfs_file_t file;
    if (!find_file(call, pack, path, &file)) return DGX_TCL_ERROR;
    if (!file.size) return DGX_TCL_OK; /* the empty string, both ways */
    if (file.size > INT32_MAX) return no_memory(call);
    const void *data = dgx_romfs_data(pack, &file);
    if (data) {
        if (bytes) return dgx_tcl_return_bytes(call, data, file.size);
        if (!utf8_ok(data, file.size)) return not_text(call, path.text);
        return dgx_tcl_return_str(call, data, file.size);
    }
    /* read into the value itself, with no buffer between */
    dgxt_mem_t   *m = call->tcl->config.memory;
    dgxt_str_t   *s = NULL;
    dgxt_bytes_t *b = NULL;
    if (bytes) b = dgxt_bytes_alloc(m, file.size);
    else s = dgxt_str_alloc(m, file.size);
    if (!b && !s) return no_memory(call);
    const esp_err_t err   = dgx_romfs_read(pack, &file, 0, b ? (void *)b->data : (void *)s->bytes, file.size);
    dgxt_value_t    value = b ? dgxt_bytes_done(b) : (dgxt_value_t){.kind = DGXT_STR, .str = s};
    dgx_tcl_status_t status;
    if (err != ESP_OK) status = read_failed(call, err, path.text);
    else if (s && !utf8_ok(s->bytes, file.size)) status = not_text(call, path.text);
    else status = dgx_tcl_return_value(call, value);
    dgxt_drop(m, value);
    return status;
}

dgx_tcl_status_t dgx_tcl_romfs_list(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path)
{
    dgx_romfs_file_t  file;
    dgx_romfs_dir_t   dir;
    dgx_romfs_entry_t entry;
    if (!find(call, pack, path, &file)) return DGX_TCL_ERROR;
    if (!file.is_dir) return failed(call, ESP_ERR_INVALID_ARG, "\"%.255s\" is not a directory", path.text);
    esp_err_t err = dgx_romfs_dir(pack, path.text, &dir);
    while (err == ESP_OK && (err = dgx_romfs_next(&dir, &entry)) == ESP_OK) {
        size_t len = strlen(entry.name);
        if (entry.is_dir) { /* the name lies in dir, which has room for it: a name is at most 255 bytes and its NUL */
            char name[sizeof dir.name + 1];
            memcpy(name, entry.name, len);
            name[len] = '/';
            if (dgx_tcl_append_str(call, name, len + 1) != DGX_TCL_OK) return DGX_TCL_ERROR;
        } else if (dgx_tcl_append_str(call, entry.name, len) != DGX_TCL_OK) {
            return DGX_TCL_ERROR;
        }
    }
    return err == ESP_ERR_NOT_FOUND ? DGX_TCL_OK : read_failed(call, err, path.text);
}

dgx_tcl_status_t dgx_tcl_romfs_exists(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path)
{
    dgx_romfs_file_t file;
    if (!path_ok(call, path)) return DGX_TCL_ERROR;
    const esp_err_t err = dgx_romfs_find(pack, path.text, &file);
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) return pack_failed(call, pack, err, path.text);
    return dgx_tcl_return_bool(call, err == ESP_OK);
}

dgx_tcl_status_t dgx_tcl_romfs_size(dgx_tcl_call_t *call, const dgx_romfs_t *pack, dgx_tcl_str_t path)
{
    dgx_romfs_file_t file;
    if (!find_file(call, pack, path, &file)) return DGX_TCL_ERROR;
    return dgx_tcl_return_int(call, (int32_t)file.size);
}

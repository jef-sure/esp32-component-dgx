/*
 * vector.c
 *
 *  The commands vector of the Tcl interpreter, described in dgx_vector.tcmd: arrays of numbers or colors of one type
 *  and a fixed length, made by a script in the memory it names, parts of them, and arrays the program lends. The
 *  bounds are checked once a command; the numbers go from type to type as C converts them.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_heap_caps.h"

#include "dgx_vector_tcl.h"
#include "vector_priv.h"
#include "vector_steps.h"

#if defined(ESP_PLATFORM) && !defined(CONFIG_IDF_TARGET_LINUX)
#include "esp_random.h"
#define SEED() esp_random()
#else
#define SEED() (uint32_t)time(NULL)
#endif

/* what the elements begin at and have room up to, for the vector instructions of the chips */
#define ROOM 16u

static const char *const names[] = {"int8", "uint8", "int16", "uint16", "int32", "float", "uint1", "uint4", "rgb565", "rgb888"};
#define NKINDS (sizeof names / sizeof *names)

size_t dgx_tcl_vector_element(dgx_tcl_vector_kind_t kind)
{
    static const uint8_t sizes[NKINDS] = {1, 1, 2, 2, 4, 4, 0, 0, 2, 3};
    return sizes[kind];
}

size_t dgx_tcl_vector_bytes(dgx_tcl_vector_kind_t kind, size_t count)
{
    if (!dgxt_vector_small(kind)) return count * dgx_tcl_vector_element(kind);
    const uint32_t shift = dgxt_vector_small_shift(kind);
    return (count >> shift) + ((count & ((1u << shift) - 1)) != 0);
}

/* ---- Lives -------------------------------------------------------------- */

/* one lock for the counts of holders: a transfer may end in another task, on another core. Atomic instructions of the
 * ESP32 do not work in PSRAM, where the record of a vector may lie */
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
static portMUX_TYPE vector_mux = portMUX_INITIALIZER_UNLOCKED;
#define LOCK()   portENTER_CRITICAL(&vector_mux)
#define UNLOCK() portEXIT_CRITICAL(&vector_mux)
#else
static char vector_flag;
#define LOCK()                                                      \
    while (__atomic_test_and_set(&vector_flag, __ATOMIC_ACQUIRE)) { \
    }
#define UNLOCK() __atomic_clear(&vector_flag, __ATOMIC_RELEASE)
#endif

void dgx_tcl_vector_hold(dgx_tcl_vector_t *v)
{
    LOCK();
    v->holds++;
    UNLOCK();
}

void dgx_tcl_vector_release(dgx_tcl_vector_t *v)
{
    LOCK();
    const bool last = !v->holds && v->let_go;
    if (v->holds) v->holds--;
    UNLOCK();
    if (last) v->let_go(v);
}

/* the elements in the block of the record */
static void own_let_go(dgx_tcl_vector_t *v)
{
    free(v);
}

/* the elements in a block of their own */
static void caps_let_go(dgx_tcl_vector_t *v)
{
    heap_caps_free(v->from);
    free(v);
}

/* a part, which holds the vector its elements are of */
static void part_let_go(dgx_tcl_vector_t *v)
{
    dgx_tcl_vector_release(v->from);
    free(v);
}

dgx_tcl_vector_t *dgx_tcl_vector_new_in(dgx_tcl_vector_kind_t kind, uint32_t width, uint32_t height, uint32_t caps)
{
    const size_t   element = dgx_tcl_vector_element(kind);
    const uint32_t count   = height ? width * height : width;
    const size_t   most    = SIZE_MAX - sizeof(dgx_tcl_vector_t) - 2 * ROOM;
    if (height && width > UINT32_MAX / height) return NULL;
    if (!count || (element && count > most / element)) return NULL;
    const size_t      size = (dgx_tcl_vector_bytes(kind, count) + ROOM - 1) / ROOM * ROOM;
    dgx_tcl_vector_t *v    = malloc(sizeof *v + (caps ? 0 : size + ROOM - 1));
    if (!v) return NULL;
    *v = (dgx_tcl_vector_t){.count = count, .kind = (uint8_t)kind, .let_go = own_let_go};
    if (height) v->width = v->stride = width, v->height = height;
    if (caps) {
        v->let_go = caps_let_go;
        v->data = v->from = heap_caps_aligned_alloc(ROOM, size, caps);
        if (!v->data) {
            free(v);
            return NULL;
        }
    } else {
        v->data = (void *)(((uintptr_t)(v + 1) + ROOM - 1) / ROOM * ROOM);
    }
    memset(v->data, 0, size);
    return v;
}

/* ---- Rows --------------------------------------------------------------- */

/* n elements from element i on, which lie together, as a vector without rows */
static dgx_tcl_vector_t run_of(const dgx_tcl_vector_t *v, size_t i, uint32_t n)
{
    size_t   at    = dgxt_vector_place(v, i);
    uint32_t first = 0;
    if (dgxt_vector_small(v->kind)) {
        const uint32_t shift = dgxt_vector_small_shift(v->kind);
        at += v->first;
        first = (uint32_t)at & ((1u << shift) - 1);
        at >>= shift;
    } else at *= dgx_tcl_vector_element(v->kind);
    return (dgx_tcl_vector_t){.data = (uint8_t *)v->data + at, .count = n, .kind = v->kind, .first = (uint8_t)first};
}

/* the elements that lie together from each row's first one on: all of them when the rows touch */
static uint32_t run_length(const dgx_tcl_vector_t *v)
{
    return dgxt_vector_together(v) ? v->count : v->width;
}

/* ---- Words -------------------------------------------------------------- */

/* a number or a color of a word, by the type of the vector */
typedef union
{
    int32_t i;
    float   f;
} number_t;

static bool number_of(dgx_tcl_call_t *call, uint32_t kind, dgx_tcl_value_t word, number_t *n)
{
    if (kind == DGX_TCL_VECTOR_FLOAT) return dgx_tcl_value_float(call, word, &n->f) == DGX_TCL_OK;
    if (word.kind == DGXT_INT) n->i = word.i;
    else if (dgx_tcl_value_int(call, word, &n->i) != DGX_TCL_OK) return false;
    if (!dgxt_vector_color(kind) || (n->i >= 0 && n->i <= 0xffffff)) return true;
    dgx_tcl_errorf(call, "bad color %d: must be 0xRRGGBB, from 0 to 0xffffff", (int)n->i);
    return false;
}

bool dgxt_vector_writable(dgx_tcl_call_t *call, const dgx_tcl_vector_t *v)
{
    if (!v->constant) return true;
    dgx_tcl_error(call, DGX_TCL_LIT("the vector is constant"));
    return false;
}

static bool index_ok(dgx_tcl_call_t *call, const dgx_tcl_vector_t *v, int32_t index)
{
    if (index >= 0 && (uint32_t)index < v->count) return true;
    dgx_tcl_errorf(call, "bad index %d: must be from 0 to %u", (int)index, (unsigned)(v->count - 1));
    return false;
}

static bool count_ok(dgx_tcl_call_t *call, int32_t count)
{
    if (count >= 1) return true;
    dgx_tcl_errorf(call, "bad count %d: must be at least 1", (int)count);
    return false;
}

/* whether count elements from index on, which is in the vector, are too */
static bool span_ok(dgx_tcl_call_t *call, const dgx_tcl_vector_t *v, int32_t index, size_t count)
{
    if (count <= v->count - (uint32_t)index) return true;
    dgx_tcl_errorf(call, "%u elements from the index %d on do not fit a vector of %u", (unsigned)count, (int)index, (unsigned)v->count);
    return false;
}

/*
 * Texts of errors put together here and not by snprintf(), which would bring 11 KB of the library of C into a firmware
 * that uses it nowhere else. Each returns the end, where a NUL is.
 */
static char *add_text(char *to, const char *text)
{
    while ((*to = *text++))
        to++;
    return to;
}

static char *add_int(char *to, int32_t i)
{
    char text[DGXT_NUM_TEXT_MAX];
    dgxt_num_int_text(i, text);
    return add_text(to, text);
}

/* a size or a place as a message has it: a count, or {width height} */
typedef struct
{
    char text[28];
} pair_t;

static pair_t pair_text(int32_t a, int32_t b, bool two)
{
    pair_t p;
    if (two) add_text(add_int(add_text(add_int(add_text(p.text, "{"), a), " "), b), "}");
    else add_int(p.text, a);
    return p;
}

static pair_t size_text(const dgx_tcl_vector_t *v)
{
    return pair_text((int32_t)(v->height ? v->width : v->count), (int32_t)v->height, v->height);
}

/* the one or the two integers of a word, *two telling which; what is the error of another count of them */
static bool pair_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, const char *what, int32_t n[2], bool *two)
{
    dgx_tcl_list_t list;
    dgx_tcl_str_t  text;
    *two = false;
    if (word.kind == DGXT_INT) {
        n[0] = word.i;
        return true;
    }
    if (dgx_tcl_value_list(call, word, &list) != DGX_TCL_OK) return false;
    const size_t count = dgx_tcl_list_count(list);
    if (count == 1 || count == 2) {
        *two = count == 2;
        return dgx_tcl_list_int(call, list, 0, &n[0]) == DGX_TCL_OK && (!*two || dgx_tcl_list_int(call, list, 1, &n[1]) == DGX_TCL_OK);
    }
    if (dgx_tcl_value_str(call, word, &text) == DGX_TCL_OK) dgx_tcl_errorf(call, what, text.text);
    return false;
}

/* a count, or {width height} */
static bool size_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, int32_t n[2], bool *two)
{
    return pair_of(call, word, "bad size \"%.255s\": must be a count or {width height}", n, two) && count_ok(call, n[0]) &&
           (!*two || count_ok(call, n[1]));
}

bool dgx_tcl_vector_of(dgx_tcl_call_t *call, dgx_tcl_value_t word, dgx_tcl_vector_kind_t kind, bool write, dgx_tcl_vector_t **vector)
{
    void *object;
    if (dgx_tcl_value_ref(call, word, &dgx_tcl_vector_vector_type, &object) != DGX_TCL_OK) return false;
    dgx_tcl_vector_t *v = object;
    if (v->kind != kind) {
        dgx_tcl_errorf(call, "expected a vector of %s but got one of %s", names[kind], names[v->kind]);
        return false;
    }
    if (write && !dgxt_vector_writable(call, v)) return false;
    if (!dgxt_vector_together(v)) {
        dgx_tcl_error(call, DGX_TCL_LIT("the rows of the vector do not lie together"));
        return false;
    }
    if (v->first) {
        dgx_tcl_error(call, DGX_TCL_LIT("the vector does not begin at a byte"));
        return false;
    }
    *vector = v;
    return true;
}

/* ---- Elements ----------------------------------------------------------- */

/* the bits of an element, the low ones first; of RGB888 the number 0xRRGGBB */
static uint32_t bits_of(uint32_t kind, number_t n)
{
    const uint32_t c = (uint32_t)n.i; /* of a float its bits: they share the place */
    return kind == DGX_TCL_VECTOR_RGB565 ? dgx_rgb_to_16((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c) : c;
}

static void put(const dgx_tcl_vector_t *v, size_t i, uint32_t bits)
{
    switch (dgx_tcl_vector_element(v->kind)) {
    case 0:
        dgxt_vector_small_put(v, i, bits);
        break;
    case 1:
        ((uint8_t *)v->data)[i] = (uint8_t)bits;
        break;
    case 2:
        ((uint16_t *)v->data)[i] = (uint16_t)bits;
        break;
    case 3: {
        uint8_t *c = (uint8_t *)v->data + 3 * i;
        c[0]       = (uint8_t)(bits >> 16);
        c[1]       = (uint8_t)(bits >> 8);
        c[2]       = (uint8_t)bits;
        break;
    }
    default:
        ((uint32_t *)v->data)[i] = bits;
    }
}

/* an element of any type as a number, a float by its bits */
int32_t dgxt_vector_int_at(const dgx_tcl_vector_t *v, size_t i)
{
    switch (v->kind) {
    case DGX_TCL_VECTOR_INT8:
        return ((const int8_t *)v->data)[i];
    case DGX_TCL_VECTOR_UINT8:
        return ((const uint8_t *)v->data)[i];
    case DGX_TCL_VECTOR_INT16:
        return ((const int16_t *)v->data)[i];
    case DGX_TCL_VECTOR_UINT16:
        return ((const uint16_t *)v->data)[i];
    case DGX_TCL_VECTOR_UINT1:
    case DGX_TCL_VECTOR_UINT4:
        return dgxt_vector_small_at(v, i);
    case DGX_TCL_VECTOR_RGB565:
        return (int32_t)dgxt_vector_rgb16(((const uint16_t *)v->data)[i]);
    case DGX_TCL_VECTOR_RGB888:
        return (int32_t)dgxt_vector_rgb24((const uint8_t *)v->data + 3 * i);
    default: {
        int32_t k;
        memcpy(&k, (const uint8_t *)v->data + i * sizeof k, sizeof k);
        return k;
    }
    }
}

/* an element of any type as a value */
static dgxt_value_t value_at(const dgx_tcl_vector_t *v, size_t i)
{
    return v->kind == DGX_TCL_VECTOR_FLOAT ? dgxt_value_float(((const float *)v->data)[i]) : dgxt_value_int(dgxt_vector_int_at(v, i));
}

/* the float a value holds */
static int32_t float_of(dgxt_ctx_t *x, dgxt_value_t v, float *f, dgxt_value_t *out)
{
    static const dgx_tcl_word_t word = {.kind = DGX_TCL_FLOAT};
    dgxt_value_t                a    = dgxt_ref(v);
    const int32_t               c    = dgxt_convert(x, &word, &a, false, out);
    if (!c) *f = a.f;
    dgxt_drop(x->tcl->config.memory, a);
    return c;
}

/* dgxt_elements_t::at: $v(3) and $v($x,$y), and their writes */
static int32_t element(dgxt_ctx_t *x, void *object, dgxt_elem_op_t op, const int32_t *at, uint32_t n, dgxt_value_t *value, char *why,
                       dgxt_value_t *out)
{
    dgx_tcl_vector_t *v = object;
    size_t            i;
    if (n > 1 && !v->height) {
        if (why) add_text(why, "\": the vector has no rows");
        return DGXT_ELEM_REFUSED;
    }
    if (n > 1 ? (uint32_t)at[0] >= v->width || (uint32_t)at[1] >= v->height : (uint32_t)at[0] >= v->count) {
        if (why) add_text(add_text(why, "\": outside the vector of "), size_text(v).text);
        return DGXT_ELEM_OUTSIDE;
    }
    i = n > 1 ? (size_t)(uint32_t)at[1] * v->stride + (uint32_t)at[0] : dgxt_vector_place(v, (uint32_t)at[0]);
    if (op == DGXT_ELEM_FIND) return DGX_TCL_OK;
    if (op == DGXT_ELEM_WRITE) {
        number_t k;
        if (v->constant) {
            if (why) add_text(why, "\": the vector is constant");
            return DGXT_ELEM_REFUSED;
        }
        const int32_t c = v->kind == DGX_TCL_VECTOR_FLOAT ? float_of(x, *value, &k.f, out) : dgxt_get_int(x, *value, &k.i, out);
        if (c) return c;
        if (dgxt_vector_color(v->kind) && (uint32_t)k.i > 0xffffffu) {
            if (why) add_text(add_int(add_text(why, "\": bad color "), k.i), ": must be from 0 to 0xffffff");
            return DGXT_ELEM_REFUSED;
        }
        put(v, i, bits_of(v->kind, k));
    }
    *value = value_at(v, i);
    return DGX_TCL_OK;
}

const dgxt_elements_t dgx_tcl_vector_elements = {element};

/* ---- Commands ----------------------------------------------------------- */

/* the vector just made as the result, under the name of the first of the args when there is one */
static dgx_tcl_status_t give(dgx_tcl_call_t *call, dgx_tcl_list_t args, bool named, dgx_tcl_vector_t *v)
{
    dgx_tcl_str_t name;
    if (!named) return dgx_tcl_return_ref(call, &dgx_tcl_vector_vector_type, v);
    if (dgx_tcl_value_str(call, dgx_tcl_list_item(args, 0), &name) == DGX_TCL_OK)
        return dgx_tcl_return_named_ref(call, name.text, name.len, &dgx_tcl_vector_vector_type, v);
    dgx_tcl_vector_release(v);
    return DGX_TCL_ERROR;
}

dgx_tcl_status_t dgx_tcl_vector_new(dgx_tcl_call_t *call, dgx_tcl_list_t args, dgx_tcl_vector_memory_t memory)
{
#ifdef MALLOC_CAP_CACHE_ALIGNED
#define FOR_DMA (MALLOC_CAP_DMA | MALLOC_CAP_CACHE_ALIGNED)
#else
#define FOR_DMA MALLOC_CAP_DMA
#endif
    static const uint32_t    caps[]   = {0, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, FOR_DMA, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT};
    static const char *const places[] = {"", " in internal", " in dma", " in psram"};
    const size_t             n        = dgx_tcl_list_count(args);
    dgx_tcl_str_t            type;
    int32_t                  size[2];
    bool                     rows;
    size_t                   kind = 0;
    if (n != 2 && n != 3) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"vector new ?name? type size ?-memory memory?\""));
    if (dgx_tcl_value_str(call, dgx_tcl_list_item(args, n - 2), &type) != DGX_TCL_OK) return DGX_TCL_ERROR;
    while (kind < NKINDS && strcmp(names[kind], type.text))
        kind++;
    if (kind == NKINDS)
        return dgx_tcl_errorf(call, "bad type \"%.255s\": must be int8, uint8, int16, uint16, int32, float, uint1, uint4, rgb565, or rgb888",
                              type.text);
    if (!size_of(call, dgx_tcl_list_item(args, n - 1), size, &rows)) return DGX_TCL_ERROR;
    dgx_tcl_vector_t *v = dgx_tcl_vector_new_in((dgx_tcl_vector_kind_t)kind, (uint32_t)size[0], rows ? (uint32_t)size[1] : 0, caps[memory]);
    if (!v) {
        /* in 64 bits, as the product may not fit in fewer */
        const unsigned long long n8 = (unsigned long long)size[0] * (rows ? (unsigned)size[1] : 1u);
        return dgx_tcl_errorf(call, "no memory%s for a vector of %llu bytes", places[memory],
                              dgxt_vector_small((uint32_t)kind)
                                  ? (n8 + (1u << dgxt_vector_small_shift((uint32_t)kind)) - 1) >> dgxt_vector_small_shift((uint32_t)kind)
                                  : n8 * dgx_tcl_vector_element((dgx_tcl_vector_kind_t)kind));
    }
    return give(call, args, n == 3, v);
}

/* whether size elements from the place at on are in the vector, a rectangle of its rows */
static bool rectangle_ok(dgx_tcl_call_t *call, const dgx_tcl_vector_t *v, const int32_t at[2], const int32_t size[2])
{
    const int32_t right = (int32_t)v->width - at[0], below = (int32_t)v->height - at[1];
    if (size[0] <= right && size[1] <= below) return true;
    dgx_tcl_errorf(call, "%s elements from %s on do not fit a vector of %s", pair_text(size[0], size[1], true).text,
                   pair_text(at[0], at[1], true).text, size_text(v).text);
    return false;
}

dgx_tcl_status_t dgx_tcl_vector_part(dgx_tcl_call_t *call, dgx_tcl_list_t args)
{
    const size_t n = dgx_tcl_list_count(args);
    void        *object;
    int32_t      at[2], size[2];
    bool         placed, rows;
    if (n != 3 && n != 4) return dgx_tcl_error(call, DGX_TCL_LIT("wrong # args: should be \"vector part ?name? vector from size\""));
    if (dgx_tcl_value_ref(call, dgx_tcl_list_item(args, n - 3), &dgx_tcl_vector_vector_type, &object) != DGX_TCL_OK ||
        !pair_of(call, dgx_tcl_list_item(args, n - 2), "bad place \"%.255s\": must be an index or {x y}", at, &placed))
        return DGX_TCL_ERROR;
    dgx_tcl_vector_t *whole = object;
    int32_t           from  = at[0];
    if (placed) {
        if (!whole->height) return dgx_tcl_errorf(call, "bad place \"%d %d\": the vector has no rows", (int)at[0], (int)at[1]);
        if (at[0] < 0 || at[1] < 0 || (uint32_t)at[0] >= whole->width || (uint32_t)at[1] >= whole->height)
            return dgx_tcl_errorf(call, "bad place %s: must be from {0 0} to %s", pair_text(at[0], at[1], true).text,
                                  pair_text((int32_t)whole->width - 1, (int32_t)whole->height - 1, true).text);
        from = (int32_t)((uint32_t)at[1] * whole->width + (uint32_t)at[0]);
    } else if (!index_ok(call, whole, from)) return DGX_TCL_ERROR;
    if (!size_of(call, dgx_tcl_list_item(args, n - 1), size, &rows)) return DGX_TCL_ERROR;
    const uint64_t   count = (uint64_t)size[0] * (rows ? (uint32_t)size[1] : 1u);
    dgx_tcl_vector_t part  = run_of(whole, (size_t)from, (uint32_t)count);
    if (rows) part.width = part.stride = (uint32_t)size[0], part.height = (uint32_t)size[1];
    if (placed && rows) {
        if (!rectangle_ok(call, whole, at, size)) return DGX_TCL_ERROR;
        /* a rectangle of one row has no gaps to tell of */
        if (size[1] > 1) part.stride = whole->stride;
    } else {
        if (count > UINT32_MAX || !span_ok(call, whole, from, (size_t)count)) return DGX_TCL_ERROR;
        if (!dgxt_vector_together(whole) && (uint32_t)from % whole->width + count > whole->width)
            return dgx_tcl_errorf(call, "%u elements from the index %d on do not lie together", (unsigned)count, (int)from);
    }
    dgx_tcl_vector_t *v = malloc(sizeof *v);
    if (!v) return dgx_tcl_error(call, DGX_TCL_LIT("no memory for a part of a vector"));
    /* a part of a part holds the vector itself, so that parts taken one of another do not gather */
    dgx_tcl_vector_t *of = whole->let_go == part_let_go ? whole->from : whole;
    part.constant        = whole->constant;
    part.let_go          = part_let_go;
    part.from            = of;
    *v                   = part;
    dgx_tcl_vector_hold(of);
    return give(call, args, n == 4, v);
}

dgx_tcl_status_t dgx_tcl_vector_size(dgx_tcl_call_t *call, dgx_tcl_vector_t *v)
{
    if (!v->height) return dgx_tcl_return_int(call, (int32_t)v->count);
    const dgx_tcl_status_t st = dgx_tcl_append_int(call, (int32_t)v->width);
    return st == DGX_TCL_OK ? dgx_tcl_append_int(call, (int32_t)v->height) : st;
}

dgx_tcl_status_t dgx_tcl_vector_get(dgx_tcl_call_t *call, dgx_tcl_vector_t *v, int32_t from, int32_t n)
{
    if (from == INT32_MIN) {
        from = 0;
        n    = (int32_t)v->count;
    } else if (!index_ok(call, v, from)) {
        return DGX_TCL_ERROR;
    } else if (n == INT32_MIN) {
        if (v->kind == DGX_TCL_VECTOR_FLOAT) return dgx_tcl_return_float(call, ((const float *)v->data)[dgxt_vector_place(v, (size_t)from)]);
        return dgx_tcl_return_int(call, dgxt_vector_int_at(v, dgxt_vector_place(v, (size_t)from)));
    } else if (!count_ok(call, n) || !span_ok(call, v, from, (size_t)n)) {
        return DGX_TCL_ERROR;
    }
    dgxt_value_t *const items = dgxt_append_room(call, (size_t)n);
    if (!items) return DGX_TCL_ERROR;
    for (int32_t i = 0; i < n; i++)
        items[i] = value_at(v, dgxt_vector_place(v, (size_t)from + (size_t)i));
    return DGX_TCL_OK;
}

/* item i of a list, which has it */
static inline dgxt_value_t item(dgxt_value_t list, size_t i)
{
    return list.kind == DGXT_LIST ? list.list->items[i] : dgxt_ulist_value(list.ulist, i);
}

/* number_of() for a word that holds a number of the type as it is; false for any other one */
static inline bool quick(uint32_t kind, dgxt_value_t word, number_t *n)
{
    if (kind == DGX_TCL_VECTOR_FLOAT) {
        n->f = word.f;
        return word.kind == DGXT_FLOAT;
    }
    n->i = word.i;
    return word.kind == DGXT_INT && (!dgxt_vector_color(kind) || (n->i >= 0 && n->i <= 0xffffff));
}

dgx_tcl_status_t dgx_tcl_vector_set(dgx_tcl_call_t *call, dgx_tcl_vector_t *v, int32_t index, dgx_tcl_value_t values)
{
    number_t       x;
    dgx_tcl_list_t list;
    if (!dgxt_vector_writable(call, v) || !index_ok(call, v, index)) return DGX_TCL_ERROR;
    if (values.kind == DGXT_INT || values.kind == DGXT_FLOAT) {
        if (!number_of(call, v->kind, values, &x)) return DGX_TCL_ERROR;
        put(v, dgxt_vector_place(v, (size_t)index), bits_of(v->kind, x));
        return DGX_TCL_OK;
    }
    if (dgx_tcl_value_list(call, values, &list) != DGX_TCL_OK) return DGX_TCL_ERROR;
    const size_t n = dgx_tcl_list_count(list);
    if (!n) return dgx_tcl_error(call, DGX_TCL_LIT("no elements to set"));
    if (!span_ok(call, v, index, n)) return DGX_TCL_ERROR;
    /* first all are read, then written: a word that is no number leaves the vector as it was */
    const uint32_t kind = v->kind;
    for (size_t i = 0; i < n; i++) {
        const dgxt_value_t word = item(list.value, i);
        if (!quick(kind, word, &x) && !number_of(call, kind, word, &x)) return DGX_TCL_ERROR;
    }
    const uint32_t row = run_length(v);
    reg_t          some;
    for (size_t i = 0, at = (size_t)index; i < n;) {
        /* no further than the elements lie together */
        size_t count = row - at % row;
        if (count > LANES) count = LANES;
        if (count > n - i) count = n - i;
        for (size_t k = 0; k < count; k++) {
            const dgxt_value_t word = item(list.value, i + k);
            if (!quick(kind, word, &x)) number_of(call, kind, word, &x);
            some.i[k] = x.i;
        }
        const size_t place = dgxt_vector_place(v, at);
        if (dgxt_vector_small(kind)) dgxt_vector_small_store(some.i, v, place, (int)count);
        else dgxt_vector_store(&some, (uint8_t *)v->data + place * dgx_tcl_vector_element(v->kind), kind, (int)count);
        i += count;
        at += count;
    }
    return DGX_TCL_OK;
}

/* the k-th of the numbers from a to b, which is the last one, rounded to the nearest, a half up */
static int32_t between(int32_t a, int32_t b, uint32_t k, uint32_t last)
{
    const int64_t sum = (int64_t)a * (last - k) + (int64_t)b * k + last / 2u;
    int64_t       q   = sum / last;
    if (sum < 0 && q * last != sum) q--;
    return (int32_t)q;
}

/* the same of each channel of two colors */
static int32_t color_between(uint32_t a, uint32_t b, uint32_t k, uint32_t last)
{
    uint32_t c = 0;
    for (int shift = 0; shift < 24; shift += 8)
        c |= (uint32_t)between((int32_t)(a >> shift & 0xffu), (int32_t)(b >> shift & 0xffu), k, last) << shift;
    return (int32_t)c;
}

/* xorshift32: the numbers of -random are for pictures and noise, not for secrets */
static uint32_t random_next(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

/* one of the whole numbers from low to high */
static int32_t random_between(uint32_t *state, int32_t low, int32_t high)
{
    const uint64_t span = (uint64_t)((int64_t)high - low) + 1u;
    return (int32_t)(low + (int64_t)(random_next(state) * span >> 32));
}

static void fill_random(const dgx_tcl_vector_t *v, number_t a, number_t b)
{
    static uint32_t state;
    uint32_t        s = state ? state : SEED() | 1u;
    if (v->kind == DGX_TCL_VECTOR_FLOAT) {
        for (size_t i = 0; i < v->count; i++)
            ((float *)v->data)[i] = a.f + (b.f - a.f) * ((float)random_next(&s) * 0x1p-32f);
    } else if (dgxt_vector_color(v->kind)) {
        for (size_t i = 0; i < v->count; i++) {
            number_t c = {.i = 0};
            for (int shift = 0; shift < 24; shift += 8) {
                const int32_t x = a.i >> shift & 0xff, y = b.i >> shift & 0xff;
                c.i |= random_between(&s, x < y ? x : y, x < y ? y : x) << shift;
            }
            put(v, i, bits_of(v->kind, c));
        }
    } else {
        const int32_t low = a.i < b.i ? a.i : b.i, high = a.i < b.i ? b.i : a.i;
        for (size_t i = 0; i < v->count; i++)
            put(v, i, (uint32_t)random_between(&s, low, high));
    }
    state = s;
}

/* the same bits in every element of a run */
static void fill_bits(const dgx_tcl_vector_t *v, uint32_t bits)
{
    switch (dgx_tcl_vector_element(v->kind)) {
    case 0: {
        /* those that share the bytes at the ends one by one, and between them whole bytes */
        const uint32_t per = 1u << dgxt_vector_small_shift(v->kind);
        uint32_t       i   = 0;
        for (; i < v->count && (v->first + i) % per; i++)
            dgxt_vector_small_put(v, i, bits);
        const uint32_t whole = (v->count - i) / per;
        memset((uint8_t *)v->data + (v->first + i) / per, (int)(per == 8 ? 0u - (bits & 1) : (bits & 15) * 17), whole);
        for (i += whole * per; i < v->count; i++)
            dgxt_vector_small_put(v, i, bits);
        break;
    }
    case 1:
        memset(v->data, (int)(bits & 0xffu), v->count);
        break;
    case 2:
        for (uint32_t i = 0; i < v->count; i++)
            ((uint16_t *)v->data)[i] = (uint16_t)bits;
        break;
    case 3:
        for (uint32_t i = 0; i < v->count; i++)
            put(v, i, bits);
        break;
    default:
        for (uint32_t i = 0; i < v->count; i++)
            ((uint32_t *)v->data)[i] = bits;
    }
}

dgx_tcl_status_t dgx_tcl_vector_fill(dgx_tcl_call_t *call, dgx_tcl_vector_t *v, dgx_tcl_value_t value, dgx_tcl_value_t to, dgx_tcl_value_t random,
                                     uint32_t given)
{
    number_t       a, b;
    const uint32_t length = run_length(v);
    if (!dgxt_vector_writable(call, v) || !number_of(call, v->kind, value, &a)) return DGX_TCL_ERROR;
    if (given == (DGX_TCL_VECTOR_FILL_GIVEN_TO | DGX_TCL_VECTOR_FILL_GIVEN_RANDOM))
        return dgx_tcl_error(call, DGX_TCL_LIT("-to and -random exclude each other"));
    if (given & DGX_TCL_VECTOR_FILL_GIVEN_RANDOM) {
        if (!number_of(call, v->kind, random, &b)) return DGX_TCL_ERROR;
        for (uint32_t i = 0; i < v->count; i += length) {
            const dgx_tcl_vector_t run = run_of(v, i, length);
            fill_random(&run, a, b);
        }
        return DGX_TCL_OK;
    }
    if (given & DGX_TCL_VECTOR_FILL_GIVEN_TO && v->count > 1) {
        const uint32_t last = v->count - 1;
        if (!number_of(call, v->kind, to, &b)) return DGX_TCL_ERROR;
        for (uint32_t k = 0; k <= last; k++) {
            number_t    x;
            const float t = (float)k / (float)last;
            if (v->kind == DGX_TCL_VECTOR_FLOAT) x.f = a.f * (1.0f - t) + b.f * t;
            else x.i = dgxt_vector_color(v->kind) ? color_between((uint32_t)a.i, (uint32_t)b.i, k, last) : between(a.i, b.i, k, last);
            put(v, dgxt_vector_place(v, k), bits_of(v->kind, x));
        }
        return DGX_TCL_OK;
    }
    for (uint32_t i = 0; i < v->count; i += length) {
        const dgx_tcl_vector_t run = run_of(v, i, length);
        fill_bits(&run, bits_of(v->kind, a));
    }
    return DGX_TCL_OK;
}

/* n numbers of the type of s as those of type at d; a float loses its fraction on the way to a whole number, as (int) does */
#define COPY(type, from_type, by)        \
    do {                                 \
        type            *d_ = d;         \
        const from_type *s_ = s->data;   \
        for (uint32_t i = 0; i < n; i++) \
            d_[i] = (type)(by)s_[i];     \
    } while (0)

/* the numbers of s, whose elements are of another size or of another nature than those of type, where d is */
#define COPY_FROM(type, by, by_float)    \
    do {                                 \
        switch (s->kind) {               \
        case DGX_TCL_VECTOR_INT8:        \
            COPY(type, int8_t, by);      \
            break;                       \
        case DGX_TCL_VECTOR_UINT8:       \
            COPY(type, uint8_t, by);     \
            break;                       \
        case DGX_TCL_VECTOR_INT16:       \
            COPY(type, int16_t, by);     \
            break;                       \
        case DGX_TCL_VECTOR_UINT16:      \
            COPY(type, uint16_t, by);    \
            break;                       \
        case DGX_TCL_VECTOR_INT32:       \
            COPY(type, int32_t, by);     \
            break;                       \
        default:                         \
            COPY(type, float, by_float); \
        }                                \
    } while (0)

/* a run to another of as many elements, colors to colors and numbers to numbers */
void dgxt_vector_small_load(int32_t *d, const dgx_tcl_vector_t *v, size_t at, int n, bool add)
{
    const uint32_t per = dgxt_vector_small_shift(v->kind), bits = 8u >> per, mask = (1u << bits) - 1;
    at += v->first;
    const uint8_t *s    = (const uint8_t *)v->data + (at >> per);
    uint32_t       left = 8 - (uint32_t)(at & ((1u << per) - 1)) * bits, byte = *s; /* the bits of the byte not taken yet */
    for (int i = 0; i < n; i++) {
        if (!left) byte = *++s, left = 8;
        left -= bits;
        const uint32_t k = byte >> left & mask;
        d[i]             = (int32_t)(add ? (uint32_t)d[i] + k : k);
    }
}

void dgxt_vector_small_store(const int32_t *s, const dgx_tcl_vector_t *v, size_t at, int n)
{
    const uint32_t per = dgxt_vector_small_shift(v->kind), bits = 8u >> per, mask = (1u << bits) - 1;
    at += v->first;
    uint8_t *d    = (uint8_t *)v->data + (at >> per);
    uint32_t left = 8 - (uint32_t)(at & ((1u << per) - 1)) * bits, byte = *d;
    for (int i = 0; i < n; i++) {
        if (!left) *d++ = (uint8_t)byte, byte = *d, left = 8;
        left -= bits;
        byte = (byte & ~(mask << left)) | ((uint32_t)s[i] & mask) << left;
    }
    *d = (uint8_t)byte;
}

/* the elements from i on of a run to another one, when either is of UINT1 or UINT4: by portions, as numbers */
static void copy_small(const dgx_tcl_vector_t *s, const dgx_tcl_vector_t *to, uint32_t i)
{
    int32_t some[32];
    for (uint32_t n; i < to->count; i += n) {
        n = to->count - i < 32 ? to->count - i : 32;
        if (dgxt_vector_small(s->kind)) dgxt_vector_small_load(some, s, i, (int)n, false);
        else if (s->kind == DGX_TCL_VECTOR_UINT8)
            for (uint32_t k = 0; k < n; k++)
                some[k] = ((const uint8_t *)s->data)[i + k];
        else
            for (uint32_t k = 0; k < n; k++)
                some[k] = s->kind == DGX_TCL_VECTOR_FLOAT ? (int32_t)((const float *)s->data)[i + k] : dgxt_vector_int_at(s, i + k);
        if (dgxt_vector_small(to->kind)) dgxt_vector_small_store(some, to, i, (int)n);
        else if (to->kind == DGX_TCL_VECTOR_UINT8)
            for (uint32_t k = 0; k < n; k++)
                ((uint8_t *)to->data)[i + k] = (uint8_t)some[k];
        else if (to->kind == DGX_TCL_VECTOR_FLOAT)
            for (uint32_t k = 0; k < n; k++)
                ((float *)to->data)[i + k] = (float)some[k];
        else
            for (uint32_t k = 0; k < n; k++)
                put(to, i + k, (uint32_t)some[k]);
    }
}

static void copy_run(const dgx_tcl_vector_t *s, const dgx_tcl_vector_t *to)
{
    void          *d = to->data;
    const uint32_t n = to->count;
    if (dgxt_vector_small(s->kind) || dgxt_vector_small(to->kind)) {
        /* they lie apart, dgx_tcl_vector_copy() sees to it */
        uint32_t i = 0;
        if (s->kind == to->kind && !s->first && !to->first) {
            const uint32_t whole = n >> dgxt_vector_small_shift(s->kind);
            memcpy(d, s->data, whole);
            i = whole << dgxt_vector_small_shift(s->kind);
        }
        copy_small(s, to, i);
        return;
    }
    if (s->kind == to->kind) {
        const size_t    size = n * dgx_tcl_vector_element(s->kind);
        const uintptr_t x = (uintptr_t)s->data, y = (uintptr_t)d;
        /* memmove() of the ROM of an ESP32 goes byte by byte, 3.5 times slower than memcpy() */
        if ((x < y ? y - x : x - y) >= size) memcpy(d, s->data, size);
        else memmove(d, s->data, size);
        return;
    }
    switch (to->kind) {
    case DGX_TCL_VECTOR_INT8:
    case DGX_TCL_VECTOR_UINT8:
        COPY_FROM(uint8_t, uint8_t, int32_t);
        break;
    case DGX_TCL_VECTOR_INT16:
    case DGX_TCL_VECTOR_UINT16:
        COPY_FROM(int16_t, int16_t, int32_t);
        break;
    case DGX_TCL_VECTOR_INT32:
        COPY_FROM(int32_t, int32_t, int32_t);
        break;
    case DGX_TCL_VECTOR_FLOAT:
        COPY_FROM(float, float, float);
        break;
    default:
        for (uint32_t i = 0; i < n; i++)
            put(to, i, bits_of(to->kind, (number_t){.i = dgxt_vector_int_at(s, i)}));
    }
}

dgx_tcl_status_t dgx_tcl_vector_copy(dgx_tcl_call_t *call, dgx_tcl_vector_t *s, dgx_tcl_vector_t *to)
{
    if (!dgxt_vector_writable(call, to)) return DGX_TCL_ERROR;
    if (s->count != to->count || (s->height && to->height && s->width != to->width))
        return dgx_tcl_errorf(call, "cannot copy %s elements to a vector of %s", size_text(s).text, size_text(to).text);
    if (dgxt_vector_color(s->kind) != dgxt_vector_color(to->kind))
        return dgx_tcl_errorf(call, "cannot copy %s of %s to %s of %s", dgxt_vector_color(s->kind) ? "colors" : "numbers", names[s->kind],
                              dgxt_vector_color(to->kind) ? "colors" : "numbers", names[to->kind]);
    const uint32_t  length = run_length(s) < run_length(to) ? run_length(s) : run_length(to);
    const uintptr_t x = (uintptr_t)s->data, y = (uintptr_t)to->data;
    const bool      small = dgxt_vector_small(s->kind) || dgxt_vector_small(to->kind);
    const bool      over  = (small || length < s->count) && x < y + dgxt_vector_span(to) && y < x + dgxt_vector_span(s);
    if (over && (small || s->stride != to->stride)) {
        /* a rectangle over a run of the same numbers, or elements that share bytes: through a copy apart */
        dgx_tcl_vector_t *apart = dgx_tcl_vector_new_in((dgx_tcl_vector_kind_t)s->kind, s->count, 0, 0);
        if (!apart) return dgx_tcl_error(call, DGX_TCL_LIT("no memory to copy a vector over itself"));
        dgx_tcl_status_t st = dgx_tcl_vector_copy(call, s, apart);
        if (st == DGX_TCL_OK) st = dgx_tcl_vector_copy(call, apart, to);
        dgx_tcl_vector_release(apart);
        return st;
    }
    /* over itself further on, from the last row, so that none is written before it is read */
    for (uint32_t i = 0; i < s->count; i += length) {
        const uint32_t         at   = over && y > x ? s->count - length - i : i;
        const dgx_tcl_vector_t from = run_of(s, at, length), run = run_of(to, at, length);
        copy_run(&from, &run);
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_vector_destroy(dgx_tcl_call_t *call, dgx_tcl_value_t vector)
{
    return dgx_tcl_ref_destroy(call, vector, &dgx_tcl_vector_vector_type);
}

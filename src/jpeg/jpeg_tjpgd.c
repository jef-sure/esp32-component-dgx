/*
 * jpeg_tjpgd.c: pictures decoded by TJpgDec, DGX's own copy of it in tjpgd.c.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  The decoder puts only the part of the picture that is seen, block by
 *  block, in the pixels of the screen. Blocks next to each other are
 *  gathered into pieces of about 1 KB, as a short piece costs a display
 *  behind a bus as much to start as a long one, and SPI sends pieces under
 *  256 bytes with the processor waiting. A virtual screen of 16 bits, or the
 *  copy a display keeps of its picture in memory, gets the pixels written
 *  straight into its memory instead, with no pieces.
 *
 *  On a chip of two processors a larger picture is decoded by both: a task
 *  of its own on the other processor reads the Huffman codes and lists what
 *  they give, the task that called makes the blocks of the lists and the
 *  pixels and sends them, as the screen is its own; when that task falls
 *  behind, half of the ring waiting, the other makes the chroma blocks of
 *  the next MCUs itself, or the blocks of a grayscale picture. Between the two lies a ring of a few MCUs.
 */
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "sdkconfig.h"
#include "tjpgd.h"

#if defined(ESP_PLATFORM) && CONFIG_DGX_JPEG_TWO_CORES && defined(CONFIG_FREERTOS_NUMBER_OF_CORES) && CONFIG_FREERTOS_NUMBER_OF_CORES > 1
#include <stdatomic.h>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#define DGX_TJPGD_TWO 1
#endif


#include "dgx_jpeg_priv.h"

static const char TAG[] = "DGX JPEG TJPGD";

/*
 * the input buffer, the tables, a block and the blocks of an MCU on 16 bytes: 7594 bytes at most on 32 bits, four tables of
 * quantizers, four Huffman tables with their look up, the fast tables of the two of AC, and 4:2:0
 */
#define DGX_TJPGD_WORK 7680u

#define DGX_TJPGD_PIECE 1024u

typedef struct {
    const dgx_jpeg_t *jpeg;
    size_t            at; /* of the data in memory */
    dgx_jpeg_sink_t  *s;
    uint8_t          *piece[2];
    int               which;
    int               kind;       /* of the pixels of a piece: 565, or 888 for a screen that is not of 16 bits */
    int               across;     /* blocks of a piece */
    int               block_w;    /* a block is so wide, reduced */
    int               left, w;    /* the piece being gathered; w 0: none */
    esp_err_t         rc;
    uint8_t          *memory;     /* of the screen, the pixels written straight there; NULL: by pieces */
    size_t            pitch;      /* of its rows */
} dgx_tjpgd_job_t;

static size_t dgx_tjpgd_in(dgx_jdec_t *d, uint8_t *to, size_t len)
{
    dgx_tjpgd_job_t  *j    = (dgx_tjpgd_job_t *)d->device;
    const dgx_jpeg_t *jpeg = j->jpeg;
    if (!jpeg->data) {
        /* a connection gives what it has: the decoder takes less for the end */
        size_t got = 0;
        while (got < len) {
            const size_t n = jpeg->read(jpeg->user_data, to ? to + got : NULL, len - got);
            if (!n || n > len - got) break;
            got += n;
        }
        return got;
    }
    const size_t left = jpeg->size - j->at, n = len < left ? len : left;
    if (to) memcpy(to, (const uint8_t *)jpeg->data + j->at, n);
    j->at += n;
    return n;
}

/* where the decoder writes the pixels of a block: into the piece being gathered */
static uint8_t *dgx_tjpgd_place(dgx_jdec_t *d, const dgx_jd_rect_t *r, size_t *pitch)
{
    dgx_tjpgd_job_t *j = (dgx_tjpgd_job_t *)d->device;
    if (!j->w) {
        /* a piece starts: so many blocks as it takes, the first one maybe cut by what is seen */
        const int end = r->left - r->left % j->block_w + j->across * j->block_w;
        j->left       = r->left;
        j->w          = (end <= j->s->vr ? end : j->s->vr + 1) - j->left;
    }
    *pitch = (size_t)j->w * (size_t)j->kind;
    return j->piece[j->which] + (size_t)(r->left - j->left) * (size_t)j->kind;
}

/* straight into the memory of the screen */
static uint8_t *dgx_tjpgd_place_memory(dgx_jdec_t *d, const dgx_jd_rect_t *r, size_t *pitch)
{
    dgx_tjpgd_job_t *j = (dgx_tjpgd_job_t *)d->device;
    *pitch             = j->pitch;
    return j->memory + (size_t)(j->s->y + r->top) * j->pitch + (size_t)(j->s->x + r->left) * 2u;
}

static int dgx_tjpgd_done_memory(dgx_jdec_t *d, const dgx_jd_rect_t *r)
{
    return 1;
}

/* a block is there: a whole piece goes */
static int dgx_tjpgd_done(dgx_jdec_t *d, const dgx_jd_rect_t *r)
{
    dgx_tjpgd_job_t *j = (dgx_tjpgd_job_t *)d->device;
    if (r->right + 1 < j->left + j->w) return 1;
    j->rc = dgx_jpeg_put(j->s, j->left, r->top, j->w, r->bottom - r->top + 1, j->piece[j->which], (size_t)j->w * (size_t)j->kind, j->kind);
    j->w  = 0;
    if (j->piece[1]) j->which ^= 1;
    return j->rc == ESP_OK;
}

#if DGX_TJPGD_TWO
/* MCUs between the two processors */
#define DGX_TJPGD_RING 8
/* a picture of fewer MCUs seen is decoded by one: a task costs more than it brings */
#define DGX_TJPGD_TWO_FROM 32
/* the stack of the task that reads the picture: its read function runs there */
#define DGX_TJPGD_STACK 4096
/* times a side looks again before it sleeps: an MCU comes every few tens of microseconds */
#define DGX_TJPGD_SPIN 2000

typedef struct {
    dgx_jdec_t       *d;
    uint8_t           shift;
    dgx_jd_mcu_t      mcu[DGX_TJPGD_RING];
    atomic_uint       loaded, put; /* MCUs, counted from the start */
    atomic_int        stop;        /* the putting side has stopped: the loading side stops too */
    atomic_int        finished;    /* the loading side has ended, with `rc` */
    dgx_jd_result_t   rc;
    atomic_int        loader_waits, putter_waits; /* a side sleeps, and is to be woken */
    SemaphoreHandle_t to_loader, to_putter;       /* which wakes it */
    SemaphoreHandle_t gone;                        /* the loading side touches the ring no more */
} dgx_tjpgd_ring_t;

static bool dgx_tjpgd_room(const dgx_tjpgd_ring_t *r)
{
    return atomic_load(&r->stop) || atomic_load(&r->loaded) - atomic_load(&r->put) < DGX_TJPGD_RING;
}

static bool dgx_tjpgd_ready(const dgx_tjpgd_ring_t *r)
{
    return atomic_load(&r->finished) || atomic_load(&r->put) != atomic_load(&r->loaded);
}

/*
 * Wait until `ready`: looking again for a while, then asleep. The side that
 * sleeps says so first and looks once more; the other changes the ring
 * first and then wakes it if it said so: one of the two sees what the other
 * did, and no wake is lost. A wake left over only makes it look again.
 */
static void dgx_tjpgd_wait(dgx_tjpgd_ring_t *r, atomic_int *waits, SemaphoreHandle_t wake, bool (*ready)(const dgx_tjpgd_ring_t *))
{
    for (int i = 0; i < DGX_TJPGD_SPIN; ++i)
        if (ready(r)) return;
    for (;;) {
        atomic_store(waits, 1);
        if (ready(r)) break;
        xSemaphoreTake(wake, portMAX_DELAY);
    }
    atomic_store(waits, 0);
}

static inline void dgx_tjpgd_wake(atomic_int *waits, SemaphoreHandle_t wake)
{
    if (atomic_load(waits)) xSemaphoreGive(wake);
}

static dgx_jd_mcu_t *dgx_tjpgd_take(void *ctx)
{
    dgx_tjpgd_ring_t *r = (dgx_tjpgd_ring_t *)ctx;
    dgx_tjpgd_wait(r, &r->loader_waits, r->to_loader, dgx_tjpgd_room);
    if (atomic_load(&r->stop)) return NULL;
    const unsigned loaded = atomic_load(&r->loaded);
    dgx_jd_mcu_t  *m      = &r->mcu[loaded % DGX_TJPGD_RING];
    /* half of the ring waits: the putting side is behind, and the chroma of this one, or its gray, is made here */
    m->make = loaded - atomic_load(&r->put) >= DGX_TJPGD_RING / 2;
    return m;
}

static void dgx_tjpgd_loaded(void *ctx, dgx_jd_mcu_t *m)
{
    dgx_tjpgd_ring_t *r = (dgx_tjpgd_ring_t *)ctx;
    (void)m;
    atomic_fetch_add(&r->loaded, 1u);
    dgx_tjpgd_wake(&r->putter_waits, r->to_putter);
}

/* the task on the other processor: the picture read and its MCUs turned into blocks */
static void dgx_tjpgd_loader(void *arg)
{
    dgx_tjpgd_ring_t *r = (dgx_tjpgd_ring_t *)arg;
    r->rc               = dgx_jd_decomp_load(r->d, r->shift, dgx_tjpgd_take, dgx_tjpgd_loaded, r);
    atomic_store(&r->finished, 1);
    dgx_tjpgd_wake(&r->putter_waits, r->to_putter);
    xSemaphoreGive(r->gone);
    vTaskDelete(NULL);
}

/*
 * dgx_jd_decomp() by two processors. Returns false when there is no memory
 * or no task for it and nothing was decoded: one processor decodes then.
 */
static bool dgx_tjpgd_two(dgx_jdec_t *d, uint8_t shift, dgx_jd_place_t place, dgx_jd_done_t done, dgx_jd_result_t *result)
{
    /*
     * Each MCU of the ring: the loading side only reads the Huffman codes and
     * lists what they give, the putting side makes the blocks of the list in
     * blocks of its own, on 16 bytes, as the decoder's own lie, and the
     * pixels: about the same time each. Made smaller, the pixels are means of
     * squares, which take the putting side long enough: the loading side
     * makes the blocks, into the ring.
     */
    const size_t      blocks = dgx_jd_mcu_bytes(d), bytes = shift ? blocks : (dgx_jd_list_bytes(d) + 15u) & ~(size_t)15u;
    const size_t      head   = (sizeof(dgx_tjpgd_ring_t) + 15u) & ~(size_t)15u, own = shift ? 0 : blocks;
    dgx_tjpgd_ring_t *r =
        (dgx_tjpgd_ring_t *)heap_caps_aligned_calloc(16, 1, head + own + DGX_TJPGD_RING * bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!r) return false;
    r->d = d, r->shift = shift;
    int16_t *putting = shift ? NULL : (int16_t *)(void *)((uint8_t *)r + head);
    for (int i = 0; i < DGX_TJPGD_RING; ++i) {
        uint8_t *at      = (uint8_t *)r + head + own + i * bytes;
        r->mcu[i].blocks = shift ? (int16_t *)(void *)at : putting;
        r->mcu[i].list   = shift ? NULL : at;
    }
    r->to_loader = xSemaphoreCreateBinary();
    r->to_putter = xSemaphoreCreateBinary();
    r->gone      = xSemaphoreCreateBinary();
    /* the scale and the format are set before the putting side reads them: the loading side sets the scale too, to the same */
    d->scale     = shift;
    const BaseType_t other = xPortGetCoreID() ? 0 : 1;
    bool             made  = r->to_loader && r->to_putter && r->gone &&
                xTaskCreatePinnedToCore(dgx_tjpgd_loader, "dgx jpeg", DGX_TJPGD_STACK, r, uxTaskPriorityGet(NULL), NULL, other) == pdPASS;
    if (made) {
        dgx_jd_result_t put = DGX_JDR_OK;
        for (;;) {
            dgx_tjpgd_wait(r, &r->putter_waits, r->to_putter, dgx_tjpgd_ready);
            const unsigned p = atomic_load(&r->put);
            if (p == atomic_load(&r->loaded)) break; /* the loading side has ended, and everything is put */
            put = dgx_jd_mcu_put(d, place, done, &r->mcu[p % DGX_TJPGD_RING]);
            if (put != DGX_JDR_OK) {
                atomic_store(&r->stop, 1);
                dgx_tjpgd_wake(&r->loader_waits, r->to_loader);
                break;
            }
            atomic_store(&r->put, p + 1u);
            dgx_tjpgd_wake(&r->loader_waits, r->to_loader);
        }
        xSemaphoreTake(r->gone, portMAX_DELAY);
        *result = put != DGX_JDR_OK ? put : r->rc;
    }
    if (r->to_loader) vSemaphoreDelete(r->to_loader);
    if (r->to_putter) vSemaphoreDelete(r->to_putter);
    if (r->gone) vSemaphoreDelete(r->gone);
    heap_caps_free(r);
    return made;
}
#endif

esp_err_t dgx_jpeg_by_tjpgd(const dgx_jpeg_t *jpeg, const dgx_jpeg_head_t *head, dgx_jpeg_sink_t *s)
{
    (void)head;
    const int       reduce = jpeg->reduce ? jpeg->reduce : 1, shift = reduce == 8 ? 3 : reduce == 4 ? 2 : reduce == 2 ? 1 : 0;
    dgx_tjpgd_job_t j      = {.jpeg = jpeg, .s = s, .kind = s->dst->color_bits == 16 ? DGX_JPEG_565 : DGX_JPEG_888};
    dgx_jdec_t     *d      = (dgx_jdec_t *)malloc(sizeof(dgx_jdec_t));
    uint32_t       *work   = (uint32_t *)malloc(DGX_TJPGD_WORK);
    esp_err_t       rc     = ESP_ERR_NO_MEM;
    if (d && work) {
        dgx_jd_result_t r = dgx_jd_prepare(d, dgx_tjpgd_in, work, DGX_TJPGD_WORK, &j);
        if (r == DGX_JDR_OK) {
            dgx_jpeg_sink_size(s, d->width >> shift, d->height >> shift, true);
            /* blocks of 8 or 16 pixels a side, smaller by what is reduced */
            j.block_w            = (d->msx * 8) >> shift;
            const int    block_h = (d->msy * 8) >> shift;
            const size_t block   = (size_t)(j.block_w * block_h) * (size_t)j.kind;
            j.across             = block < DGX_TJPGD_PIECE ? (int)(DGX_TJPGD_PIECE / block) : 1;
            const size_t piece   = (size_t)j.across * block;
            rc                   = ESP_OK;
            if (s->vl <= s->vr && s->vt <= s->vb) {
                /* into the memory of the screen where it may be, else by pieces */
                j.memory = dgx_jpeg_memory(s, &j.pitch);
                if (!j.memory) j.piece[0] = dgx_jpeg_piece(s, piece);
                /* a second piece is filled while the first is on its way; without memory for it every piece is waited for */
                if (j.piece[0] && s->direct) {
                    j.piece[1] = dgx_jpeg_piece(s, piece);
                    if (!j.piece[1]) s->direct = false;
                }
                const dgx_jd_place_t place = j.memory ? dgx_tjpgd_place_memory : dgx_tjpgd_place;
                const dgx_jd_done_t  done  = j.memory ? dgx_tjpgd_done_memory : dgx_tjpgd_done;
                rc                         = ESP_ERR_NO_MEM;
                if (j.memory || j.piece[0]) {
                    d->format = j.kind == DGX_JPEG_565 ? DGX_JD_565 : DGX_JD_888;
                    d->exact  = s->exact;
                    d->want   = (dgx_jd_rect_t){(uint16_t)s->vl, (uint16_t)s->vr, (uint16_t)s->vt, (uint16_t)s->vb};
#if DGX_TJPGD_TWO
                    /* the MCUs seen: enough of them for the other processor to be worth asking */
                    const int across_seen = s->vr / j.block_w - s->vl / j.block_w + 1, down_seen = s->vb / block_h - s->vt / block_h + 1;
                    if (across_seen * down_seen < DGX_TJPGD_TWO_FROM || !dgx_tjpgd_two(d, (uint8_t)shift, place, done, &r))
#endif
                        r = dgx_jd_decomp(d, place, done, (uint8_t)shift);
                    rc        = r == DGX_JDR_OK ? ESP_OK : r == DGX_JDR_INTR ? j.rc : ESP_FAIL;
                    /* what is written into the memory is drawn: the screen shows it when the batch ends */
                    if (j.memory) dgx_jpeg_memory_written(s);
                }
            }
        } else {
            rc = r == DGX_JDR_FMT2 || r == DGX_JDR_FMT3 ? ESP_ERR_NOT_SUPPORTED : r == DGX_JDR_MEM1 || r == DGX_JDR_MEM2 ? ESP_ERR_NO_MEM : ESP_FAIL;
        }
        if (rc == ESP_ERR_NOT_SUPPORTED)
            ESP_LOGE(TAG, "a JPEG of a kind TJpgDec does not take: progressive and the like");
        else if (rc == ESP_FAIL)
            ESP_LOGE(TAG, "the JPEG is cut or spoiled: %d of TJpgDec", (int)r);
    }
    if (rc == ESP_ERR_NO_MEM) ESP_LOGE(TAG, "no memory to decode a JPEG: %u bytes and the pieces", (unsigned)(DGX_TJPGD_WORK + sizeof(dgx_jdec_t)));
    /* a piece on its way is out before its memory goes */
    if (s->direct) s->dst->wait(s->dst);
    dgx_jpeg_piece_free(j.piece[0]);
    dgx_jpeg_piece_free(j.piece[1]);
    free(work);
    free(d);
    return rc;
}

/*
 * qspi_queue_esp32.c
 *
 *  Windows with their pixels in the queue of the SPI driver, each not before
 *  its time: see dgx_qspi_queue_priv.h.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_qspi_queue_priv.h"

#include <string.h>

#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "dgx_qspi_priv.h"
#include "dgx_spi_esp32_priv.h"

static const char TAG[] = "DGX QSPI BUS";

#define DGX_QSPI_CASET 0x2Au
#define DGX_QSPI_RASET 0x2Bu

/* a piece this close to its time goes at once: a timer would come no sooner */
#define DGX_QSPI_QUEUE_CLOSE_US 20
/*
 * What a piece takes besides its pixels: two transfers of the bounds, 64
 * clocks each, and the turns of the driver between the three. On an ESP32-S3
 * at 240 MHz it is 58 us before the pixels when the piece starts on its own,
 * 34 us when it follows another, and 6 us with them.
 */
#define DGX_QSPI_QUEUE_WINDOW_US 65

typedef struct
{
    spi_transaction_t trans[DGX_QSPI_QUEUE_TRANSFERS]; /* the columns, the rows, the pixels */
    int64_t           at_us;
} dgx_qspi_piece_t;

struct dgx_qspi_queue_t
{
    dgx_qspi_piece_t   piece[DGX_QSPI_QUEUE_PIECES]; /* in turn; DMA memory, as the bounds are sent from here */
    dgx_spi_dev_t     *dev;
    SemaphoreHandle_t  lock; /* over the order of the pieces, between the program and the timer */
    esp_timer_handle_t timer;
    uint32_t           ns_per_byte;
    int                put;     /* the next piece to fill */
    int                on_way;  /* pieces sent and not known to be out */
    int                next;    /* the first piece whose time has not come */
    int                waiting; /* how many of those there are; next and waiting under the lock */
};

/* under the lock */
static void dgx_qspi_queue_start(dgx_qspi_queue_t *queue, dgx_qspi_piece_t *piece)
{
    for (int i = 0; i < DGX_QSPI_QUEUE_TRANSFERS; ++i) {
        const esp_err_t rc = spi_device_queue_trans(queue->dev->spi, &piece->trans[i], portMAX_DELAY);
        if (rc != ESP_OK) ESP_LOGE(TAG, "spi_device_queue_trans of a piece failed: %s", esp_err_to_name(rc));
    }
    queue->next = (queue->next + 1) % DGX_QSPI_QUEUE_PIECES;
}

/* the pieces whose time has come, and the timer set for the first of the others */
static void dgx_qspi_queue_due(void *arg)
{
    dgx_qspi_queue_t *queue = (dgx_qspi_queue_t *)arg;
    xSemaphoreTake(queue->lock, portMAX_DELAY);
    while (queue->waiting) {
        dgx_qspi_piece_t *piece = &queue->piece[queue->next];
        const int64_t     early = piece->at_us - esp_timer_get_time();
        if (early > DGX_QSPI_QUEUE_CLOSE_US) {
            esp_timer_start_once(queue->timer, (uint64_t)early);
            break;
        }
        dgx_qspi_queue_start(queue, piece);
        --queue->waiting;
    }
    xSemaphoreGive(queue->lock);
}

dgx_qspi_queue_t *dgx_qspi_queue_new(dgx_bus_protocols_t *bus, uint32_t most)
{
    dgx_spi_dev_t *dev = (dgx_spi_dev_t *)bus;
    if (bus->bus_type != DGX_BUS_QSPI) {
        ESP_LOGE(TAG, "pieces are queued on a QSPI bus only");
        return NULL;
    }
    size_t longest = 0;
    int    khz     = 0;
    if (spi_bus_get_max_transaction_len(dev->host_id, &longest) != ESP_OK || longest < most) {
        ESP_LOGE(TAG, "the host takes transfers of %u bytes, and pieces have %u: give it a longer max_transfer_sz", (unsigned)longest,
                 (unsigned)most);
        return NULL;
    }
    if (dev->commands_at_init_hz) {
        ESP_LOGE(TAG, "a window goes with its pixels at their clock: commands_at_init_hz is not for queued pieces");
        return NULL;
    }
    if (spi_device_get_actual_freq(dev->spi, &khz) != ESP_OK || khz <= 0) return NULL;
    dgx_qspi_queue_t *queue = (dgx_qspi_queue_t *)heap_caps_calloc(1, sizeof(dgx_qspi_queue_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!queue) return NULL;
    queue->dev                         = dev;
    queue->ns_per_byte                 = 2000000u / (uint32_t)khz; /* two clocks a byte */
    queue->lock                        = xSemaphoreCreateMutex();
    const esp_timer_create_args_t args = {.callback = dgx_qspi_queue_due, .arg = queue, .name = "dgx_qspi"};
    if (!queue->lock || esp_timer_create(&args, &queue->timer) != ESP_OK) {
        if (queue->lock) vSemaphoreDelete(queue->lock);
        heap_caps_free(queue);
        return NULL;
    }
    return queue;
}

void dgx_qspi_queue_free(dgx_qspi_queue_t *queue)
{
    if (!queue) return;
    dgx_qspi_queue_wait(queue, 0);
    /* the timer has nothing left to start, but may still be letting go of the lock */
    xSemaphoreTake(queue->lock, portMAX_DELAY);
    esp_timer_stop(queue->timer);
    xSemaphoreGive(queue->lock);
    esp_timer_delete(queue->timer);
    vSemaphoreDelete(queue->lock);
    heap_caps_free(queue);
}

static void dgx_qspi_queue_bounds(spi_transaction_t *trans, uint8_t command, const uint8_t bounds[4])
{
    memset(trans, 0, sizeof(*trans));
    trans->flags  = SPI_TRANS_USE_TXDATA;
    trans->cmd    = DGX_QSPI_OP_COMMAND;
    trans->addr   = (uint32_t)command << 8;
    trans->length = 32;
    memcpy(trans->tx_data, bounds, 4);
}

void dgx_qspi_queue_send(dgx_qspi_queue_t *queue, const uint8_t columns[4], const uint8_t rows[4], const uint8_t *pixels, uint32_t bytes,
                         int64_t at_us)
{
    dgx_qspi_queue_wait(queue, DGX_QSPI_QUEUE_PIECES - 1);
    if (!queue->on_way) dgx_spi_dev_ready(queue->dev);
    dgx_qspi_piece_t *piece = &queue->piece[queue->put];
    queue->put              = (queue->put + 1) % DGX_QSPI_QUEUE_PIECES;
    piece->at_us            = at_us;
    dgx_qspi_queue_bounds(&piece->trans[0], DGX_QSPI_CASET, columns);
    dgx_qspi_queue_bounds(&piece->trans[1], DGX_QSPI_RASET, rows);
    spi_transaction_t *trans = &piece->trans[2];
    memset(trans, 0, sizeof(*trans));
    trans->flags     = SPI_TRANS_MODE_QIO;
    trans->cmd       = DGX_QSPI_OP_PIXELS;
    trans->addr      = (uint32_t)DGX_QSPI_RAMWR << 8;
    trans->length    = bytes * 8u;
    trans->tx_buffer = pixels;
    ++queue->on_way;
    xSemaphoreTake(queue->lock, portMAX_DELAY);
    const int64_t early = at_us - esp_timer_get_time();
    if (queue->waiting) {
        ++queue->waiting; /* the timer comes to it after those before it */
    } else if (early > DGX_QSPI_QUEUE_CLOSE_US) {
        queue->waiting = 1;
        esp_timer_start_once(queue->timer, (uint64_t)early);
    } else {
        dgx_qspi_queue_start(queue, piece);
    }
    xSemaphoreGive(queue->lock);
}

void dgx_qspi_queue_wait(dgx_qspi_queue_t *queue, int left)
{
    while (queue->on_way > left) {
        for (int i = 0; i < DGX_QSPI_QUEUE_TRANSFERS; ++i) {
            spi_transaction_t *trans = NULL;
            const esp_err_t    rc    = spi_device_get_trans_result(queue->dev->spi, &trans, portMAX_DELAY);
            if (rc != ESP_OK) ESP_LOGE(TAG, "a piece was not sent: %s", esp_err_to_name(rc));
        }
        --queue->on_way;
    }
}

uint32_t dgx_qspi_queue_us(const dgx_qspi_queue_t *queue, uint32_t bytes)
{
    return DGX_QSPI_QUEUE_WINDOW_US + bytes * queue->ns_per_byte / 1000u;
}

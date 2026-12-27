/*
 * The queue of windows and pixels of a QSPI bus against a model of the SPI
 * driver, its wire and the timer of ESP-IDF, on one clock. Every piece must
 * reach the wire whole and in order, the columns and the rows of its window
 * before its pixels, not before its time and soon after it; the program is
 * held only when all the pieces are taken; nothing of a piece changes while
 * it is on its way.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"

#include "freertos/semphr.h"

/* a mutex: free at first, and the one thread never takes it twice */
static SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    SemaphoreHandle_t mutex = xSemaphoreCreateBinary();
    *mutex                  = 1;
    return mutex;
}
static BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
    CHECK(*mutex == 0);
    *mutex = 1;
    return pdTRUE;
}

#include "bus/qspi_queue_esp32.c"

/* ---- the clock, the timer, the wire ---- */

#define KHZ 80000

static int64_t now;
static struct esp_timer
{
    esp_timer_create_args_t args;
    bool                    armed;
    int64_t                 at;
} timer;
static int timers, late_us; /* how much later than asked the timer comes */

static struct
{
    spi_transaction_t *trans;
    spi_transaction_t  as;
    int64_t            start, end;
    uint32_t           sum;
} queue_model[64];
static int     queued, taken; /* transfers given to the driver and results taken from it, in all */
static int64_t wire_free;
static int     readied;
static size_t  longest = 32000;

int64_t esp_timer_get_time(void)
{
    return now;
}

esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out)
{
    timer = (struct esp_timer){.args = *args};
    *out  = &timer;
    ++timers;
    return ESP_OK;
}

esp_err_t esp_timer_start_once(esp_timer_handle_t t, uint64_t timeout_us)
{
    CHECK(!t->armed); /* the timer refuses to be set twice */
    t->armed = true;
    t->at    = now + (int64_t)timeout_us + late_us;
    return ESP_OK;
}

esp_err_t esp_timer_stop(esp_timer_handle_t t)
{
    if (!t->armed) return ESP_ERR_INVALID_STATE;
    t->armed = false;
    return ESP_OK;
}

esp_err_t esp_timer_delete(esp_timer_handle_t t)
{
    CHECK(!t->armed);
    --timers;
    return ESP_OK;
}

static void pass_to(int64_t to)
{
    while (timer.armed && timer.at <= to) {
        if (timer.at > now) now = timer.at;
        timer.armed = false;
        timer.args.callback(timer.args.arg);
    }
    if (to > now) now = to;
}

static uint32_t sum_of(const spi_transaction_t *t)
{
    const uint8_t *bytes = t->flags & SPI_TRANS_USE_TXDATA ? t->tx_data : t->tx_buffer;
    uint32_t       sum   = 0;
    for (size_t i = 0; i < t->length / 8; ++i) sum = sum * 31 + bytes[i];
    return sum;
}

esp_err_t spi_device_queue_trans(spi_device_handle_t handle, spi_transaction_t *trans, TickType_t ticks)
{
    const int i = queued++ % 64;
    CHECK(queued - taken <= DGX_QSPI_QUEUE_SIZE);
    queue_model[i].trans = trans;
    memcpy(&queue_model[i].as, trans, sizeof(*trans));
    queue_model[i].sum   = sum_of(trans);
    queue_model[i].start = wire_free > now ? wire_free : now;
    const int lines      = trans->flags & SPI_TRANS_MODE_QIO ? 4 : 1;
    wire_free = queue_model[i].end = queue_model[i].start + 3 + (int64_t)(32 + trans->length / lines) * 1000 / KHZ;
    return ESP_OK;
}

esp_err_t spi_device_get_trans_result(spi_device_handle_t handle, spi_transaction_t **trans, TickType_t ticks)
{
    /* a piece that waits for its time is not in the driver yet: the time passes until the timer has given it */
    for (int turns = 0; taken == queued && turns < 100 && timer.armed; ++turns) pass_to(timer.at);
    if (taken == queued) {
        fprintf(stderr, "spi_device_get_trans_result: nothing is queued, the task would wait for ever\n");
        exit(EXIT_FAILURE);
    }
    const int i = taken++ % 64;
    pass_to(queue_model[i].end);
    CHECK(memcmp(queue_model[i].trans, &queue_model[i].as, sizeof(spi_transaction_t)) == 0);
    CHECK(sum_of(queue_model[i].trans) == queue_model[i].sum);
    *trans = queue_model[i].trans;
    return ESP_OK;
}

esp_err_t spi_device_get_actual_freq(spi_device_handle_t handle, int *khz)
{
    *khz = KHZ;
    return ESP_OK;
}

esp_err_t spi_bus_get_max_transaction_len(spi_host_device_t host, size_t *bytes)
{
    *bytes = longest;
    return ESP_OK;
}

void dgx_spi_dev_ready(dgx_spi_dev_t *dev)
{
    CHECK(taken == queued);
    ++readied;
}

/* ---- the tests ---- */

static uint32_t seed = 4711;
static int      rnd(int lo, int hi)
{
    seed = seed * 1664525u + 1013904223u;
    return lo + (int)((seed >> 8) % (uint32_t)(hi - lo + 1));
}

static uint8_t pixels[4][14912];

/* the transfers from `from` on are the piece: its bounds by commands on one line, its pixels on four */
static void is_piece(int from, uint8_t n, uint32_t bytes)
{
    CHECK(queued >= from + 3);
    const spi_transaction_t *c = &queue_model[from % 64].as, *r = &queue_model[(from + 1) % 64].as, *p = &queue_model[(from + 2) % 64].as;
    CHECK(c->cmd == 0x02 && c->addr == 0x2A00 && c->length == 32 && c->flags == SPI_TRANS_USE_TXDATA && c->tx_data[0] == n && c->tx_data[3] == 4);
    CHECK(r->cmd == 0x02 && r->addr == 0x2B00 && r->length == 32 && r->flags == SPI_TRANS_USE_TXDATA && r->tx_data[0] == n && r->tx_data[3] == 8);
    CHECK(p->cmd == 0x32 && p->addr == 0x2C00 && p->length == bytes * 8 && p->flags == SPI_TRANS_MODE_QIO && p->tx_buffer == pixels[n % 4]);
}

int main(void)
{
    dgx_spi_dev_t dev = {.protocols = {.bus_type = DGX_BUS_QSPI}};
    /* a bus of another kind, a host with too short transfers, commands at a clock of their own: none */
    dev.protocols.bus_type = DGX_BUS_SPI;
    CHECK(dgx_qspi_queue_new(&dev.protocols, 14912) == NULL);
    dev.protocols.bus_type = DGX_BUS_QSPI;
    longest                = 4092;
    CHECK(dgx_qspi_queue_new(&dev.protocols, 14912) == NULL);
    longest                 = 32000;
    dev.commands_at_init_hz = true;
    CHECK(dgx_qspi_queue_new(&dev.protocols, 14912) == NULL && timers == 0);
    dev.commands_at_init_hz = false;

    dgx_qspi_queue_free(NULL);
    dgx_qspi_queue_t *queue = dgx_qspi_queue_new(&dev.protocols, 14912);
    CHECK(queue != NULL);
    if (!queue) return EXIT_FAILURE;
    CHECK(dgx_qspi_queue_us(queue, 14912) >= 373 + 64 && dgx_qspi_queue_us(queue, 14912) <= 470);

    int     sent = 0, idle_readied = 0;
    int64_t asked[4096], given[4096];
    for (int round = 0; round < 600; ++round) {
        late_us         = rnd(0, 3) ? 0 : rnd(1, 40);
        const int  burst = rnd(1, 6);
        const bool timed = rnd(0, 2);
        ++idle_readied;
        for (int k = 0; k < burst; ++k, ++sent) {
            const uint8_t  n     = (uint8_t)sent;
            const uint32_t bytes = (uint32_t)rnd(1, 3728) * 4;
            /* the buffer after three others: the piece that had it is out by the wait */
            dgx_qspi_queue_wait(queue, 2);
            memset(pixels[n % 4], rnd(0, 255), bytes);
            const uint8_t columns[4] = {n, 0, 0, 4}, rows[4] = {n, 0, 0, 8};
            const int64_t before = now;
            asked[sent]          = timed ? now + rnd(-500, 3000) : 0;
            given[sent]          = now;
            dgx_qspi_queue_send(queue, columns, rows, pixels[n % 4], bytes, asked[sent]);
            CHECK(now == before); /* room was made above: the program is not held */
            pass_to(now + rnd(0, 700));
            /* what lies in the driver is whole pieces, in order */
            CHECK(queued % 3 == 0);
            if (queued == 3 * (sent + 1)) is_piece(3 * sent, n, bytes);
        }
        dgx_qspi_queue_wait(queue, 0);
        CHECK(taken == queued && queued == 3 * sent && !timer.armed);
        /* not before its time by more than what a timer is not set for, and at once when the time and the wire allow */
        for (int k = sent - burst; k < sent; ++k) {
            const int64_t start = queue_model[3 * k % 64].start, end_before = k ? queue_model[(3 * k - 1) % 64].end : 0;
            CHECK(start >= asked[k] - DGX_QSPI_QUEUE_CLOSE_US && start >= given[k]);
            int64_t earliest = given[k];
            if (asked[k] > earliest) earliest = asked[k];
            for (int j = sent - burst; j < k; ++j)
                if (asked[j] > earliest) earliest = asked[j]; /* a piece waits for those before it */
            if (k && end_before > earliest) earliest = end_before;
            CHECK(start <= earliest + late_us + 1);
        }
        CHECK(readied >= idle_readied);
        pass_to(now + rnd(0, 2000));
    }
    /* freed with a piece still waiting for its time: that goes first */
    const uint8_t bounds[4] = {(uint8_t)sent, 0, 0, 4}, rows[4] = {(uint8_t)sent, 0, 0, 8};
    dgx_qspi_queue_send(queue, bounds, rows, pixels[sent % 4], 400, now + 5000);
    CHECK(queued == 3 * sent);
    dgx_qspi_queue_free(queue);
    CHECK(queued == 3 * sent + 3 && taken == queued && timers == 0);
    is_piece(3 * sent, (uint8_t)sent, 400);
    CHECK_DONE();
}

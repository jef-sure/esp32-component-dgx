/*
 * dgx_sdspi_recover(): what it sends to an SD card on SPI, by a small model of the SPI driver of ESP-IDF that keeps the
 * bytes and lets a call fail.
 */
#include "../../src/bus/sdspi_esp32.c"
#include "check.h"

struct spi_device_t {
    spi_host_device_t host;
    int               clock_speed_hz, cs, mode;
};

static struct spi_device_t the_device;
static int                 devices, transactions;
static esp_err_t           add_gives, transmit_gives;
static uint8_t             wire[2048]; /* what the card gets with its CS low */
static size_t              wire_len;

esp_err_t spi_bus_add_device(spi_host_device_t host_id, const spi_device_interface_config_t *dev_config, spi_device_handle_t *handle)
{
    if (add_gives != ESP_OK) return add_gives;
    CHECK(dev_config->queue_size >= 1); /* the driver refuses a device without a queue */
    the_device = (struct spi_device_t){host_id, dev_config->clock_speed_hz, dev_config->spics_io_num, dev_config->mode};
    ++devices;
    *handle = &the_device;
    return ESP_OK;
}

esp_err_t spi_bus_remove_device(spi_device_handle_t handle)
{
    CHECK(handle == &the_device);
    --devices;
    return ESP_OK;
}

esp_err_t spi_device_polling_transmit(spi_device_handle_t handle, spi_transaction_t *t)
{
    CHECK(handle == &the_device && devices == 1);
    ++transactions;
    if (transmit_gives != ESP_OK) return transmit_gives;
    CHECK(t->length % 8 == 0 && t->length / 8 <= sizeof wire && !(t->flags & SPI_TRANS_USE_TXDATA));
    wire_len = t->length / 8;
    memcpy(wire, t->tx_buffer, wire_len);
    return ESP_OK;
}

/* the CRC7 of a command of a card, with the bit that ends it */
static uint8_t crc7(const uint8_t *p, size_t n)
{
    uint8_t crc = 0;
    for (size_t i = 0; i < n; ++i) {
        for (int bit = 7; bit >= 0; --bit) {
            const bool in = ((p[i] >> bit) & 1) ^ ((crc >> 6) & 1);
            crc           = (uint8_t)((crc << 1) & 0x7F);
            if (in) crc ^= 0x09;
        }
    }
    return (uint8_t)(crc << 1 | 1);
}

/* one CMD12 with its CRC, then ones for the rest of a block of 512 bytes with its CRC16, all under one CS */
static void test_bytes(void)
{
    CHECK(dgx_sdspi_recover(SPI3_HOST, 5) == ESP_OK);
    CHECK(the_device.host == SPI3_HOST && the_device.cs == 5 && the_device.mode == 0);
    CHECK(the_device.clock_speed_hz <= 400 * 1000); /* the most a card that is not started yet takes */
    CHECK(devices == 0 && transactions == 1);

    size_t at = 0;
    while (at < wire_len && wire[at] == 0xFF) ++at;
    CHECK(at >= 1 && at + 6 <= wire_len);
    if (at + 6 > wire_len) return;
    const uint8_t stop[5] = {0x40 | 12, 0, 0, 0, 0};
    CHECK(memcmp(wire + at, stop, sizeof stop) == 0);
    CHECK(wire[at + 5] == crc7(stop, sizeof stop));
    size_t ones = 0;
    for (size_t i = at + 6; i < wire_len; ++i) ones += wire[i] == 0xFF;
    CHECK(ones == wire_len - at - 6);
    CHECK(ones >= 512 + 2);
}

/* an error of the driver is the answer, and no device is left on the host */
static void test_errors(void)
{
    add_gives = ESP_ERR_INVALID_STATE; /* a host that is not set up */
    transactions = 0;
    CHECK(dgx_sdspi_recover(SPI2_HOST, 5) == ESP_ERR_INVALID_STATE);
    CHECK(devices == 0 && transactions == 0);
    add_gives      = ESP_OK;
    transmit_gives = ESP_ERR_INVALID_ARG; /* a host without DMA, longer than its buffer */
    CHECK(dgx_sdspi_recover(SPI2_HOST, 5) == ESP_ERR_INVALID_ARG);
    CHECK(devices == 0 && transactions == 1);
}

int main(void)
{
    test_bytes();
    test_errors();
    CHECK_DONE();
}

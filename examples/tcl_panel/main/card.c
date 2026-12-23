/*
 * The SD card of the CYD (ESP32-2432S028R): on SPI3, pins of its own, read by the drivers of ESP-IDF.
 *
 * Both SPI buses of the ESP32 send and receive by one DMA. Setting up a bus resets it, which would spoil a drawing on
 * its way to the display on SPI2: so the bus of the card is set up before anything is drawn. Freeing a bus turns the
 * DMA off for both: so the bus of the card is not freed, only the card is taken off.
 *
 * A reset of the chip does not take the power from the card. One that was sending a block when RST was pressed goes on
 * with it at the next start, in place of its answers: dgx_sdspi_recover() lets it finish.
 */
#include "card.h"

#include "bus/dgx_sdspi_esp32.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

#define CARD_HOST SPI3_HOST

static const char *TAG = "card";

enum
{
    PIN_MOSI = 23,
    PIN_MISO = 19,
    PIN_CLK  = 18,
    PIN_CS   = 5,
};

static sdmmc_card_t *card;

esp_err_t card_bus(void)
{
    const spi_bus_config_t bus = {
        .mosi_io_num     = PIN_MOSI,
        .miso_io_num     = PIN_MISO,
        .sclk_io_num     = PIN_CLK,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = 4096,
    };
    return spi_bus_initialize(CARD_HOST, &bus, SPI_DMA_CH_AUTO);
}

esp_err_t card_mount(void)
{
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot         = CARD_HOST;

    sdspi_device_config_t device = SDSPI_DEVICE_CONFIG_DEFAULT();
    device.host_id               = CARD_HOST;
    device.gpio_cs               = (gpio_num_t)PIN_CS;

    const esp_vfs_fat_sdmmc_mount_config_t mount = {.format_if_mount_failed = false, .max_files = 1};

    esp_err_t err = esp_vfs_fat_sdspi_mount(CARD_ROOT, &host, &device, &mount, &card);
    if (err != ESP_OK) { /* an empty slot, or a card in the middle of a reading: that one answers after this */
        dgx_sdspi_recover(CARD_HOST, PIN_CS);
        err = esp_vfs_fat_sdspi_mount(CARD_ROOT, &host, &device, &mount, &card);
    }
    if (err != ESP_ERR_TIMEOUT) return err; /* ESP_FAIL: the card answers, and FATFS does not take it */
    ESP_LOGI(TAG, "no card");               /* nothing answers in an empty slot */
    return ESP_ERR_NOT_FOUND;
}

void card_unmount(void) { esp_vfs_fat_sdcard_unmount(CARD_ROOT, card); }

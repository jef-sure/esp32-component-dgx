#pragma once
/*
 * dgx_sdspi_esp32.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * The SPI bus of an SD card after a reset of the chip.
 */

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/**
 * @brief Recover the SPI bus of an SD card that a reset of the chip has left in the middle of a block.
 *
 * A reset does not take the power from the card. A card that was sending a
 * block of 512 bytes goes on with it at the next start, and
 * esp_vfs_fat_sdspi_mount() takes these bytes for answers: it fails with
 * ESP_ERR_NOT_SUPPORTED, ESP_ERR_INVALID_CRC or another error, not always the
 * same. This call sends CMD12, which ends a reading, and the clocks of a whole
 * block, about 11 ms in all. After it the bus is free and the card listens:
 *
 *     esp_err_t err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &device, &mount, &card);
 *     if (err != ESP_OK) {
 *         dgx_sdspi_recover(SPI3_HOST, GPIO_NUM_5);
 *         err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &device, &mount, &card);
 *     }
 *
 * The files of the card are not touched. A card at rest and an empty slot take
 * no notice. Call it only while the card is not mounted: it would end a reading
 * of the program's own.
 *
 * The host is the program's, set up by spi_bus_initialize() with DMA. On a host
 * that dgx_spi_init() or dgx_qspi_init() has set up for a display the call waits
 * for ever, as any other device there: see dgx_spi_init().
 *
 * @param host_id SPI host of the card (e.g. SPI3_HOST).
 * @param cs      Chip-select GPIO of the card.
 * @return ESP_OK when the bytes are sent, whether there is a card or not;
 *         otherwise the error of the SPI driver, ESP_ERR_INVALID_STATE for a
 *         host that is not set up.
 */
esp_err_t dgx_sdspi_recover(spi_host_device_t host_id, gpio_num_t cs);

#ifdef __cplusplus
}
#endif

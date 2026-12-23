/*
 * The SD card of the CYD (ESP32-2432S028R).
 */
#pragma once

#include "esp_err.h"

/* the pack on a mounted card. The name is one of 8.3: FATFS of ESP-IDF takes longer ones only with
   CONFIG_FATFS_LFN_HEAP or CONFIG_FATFS_LFN_STACK */
#define CARD_ROOT "/sdcard"
#define CARD_PACK CARD_ROOT "/res.rom"

/* sets up the SPI bus of the card; before the first drawing on the display, see card.c */
esp_err_t card_bus(void);

/* mounts the card: ESP_ERR_NOT_FOUND if there is none in the slot, ESP_FAIL if there is one and no FAT file system is
   found on it, another error if the card does not start */
esp_err_t card_mount(void);

/* takes the card off, its files closed: it may be pulled out */
void card_unmount(void);

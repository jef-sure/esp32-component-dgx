/*
 * The SD card of the CYD (ESP32-2432S028R) and the pack on it, /sdcard/res.rom.
 */
#pragma once

#include "dgx_romfs.h"
#include "esp_err.h"

/* sets up the SPI bus of the card; before the first drawing on the display, see card.c */
esp_err_t card_bus(void);

/* mounts the card and opens the pack on it: ESP_ERR_NOT_FOUND if there is no card or no file, another error if the file
   is not a pack. After ESP_OK, card_close() */
esp_err_t card_open(dgx_romfs_t *pack);

/* closes the pack and takes the card off: it may be pulled out */
void card_close(dgx_romfs_t *pack);

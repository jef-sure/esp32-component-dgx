/*
 * sensor_lib.c
 *
 *  The made-up library of sensors of sensor_lib.h: its sensors live in the
 *  common heap and count how many are made and deleted, so that the tests
 *  see each let go exactly once.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdlib.h>
#include <string.h>

#include "sensor_lib.h"

struct sensor
{
    int      bus;
    uint32_t hz;
    bool     broken;
    int      mode;
    char     label[16];
};

int sensors_made, sensors_deleted;

const char *sensor_err_text(sensor_err_t code)
{
    return code == SENSOR_ERR_POINTS ? "too few points" : "unknown";
}

esp_err_t sensor_new(int bus, sensor_handle_t *out)
{
    if (bus < 0) return ESP_ERR_INVALID_ARG;
    sensor_handle_t dev = calloc(1, sizeof *dev);
    if (!dev) return ESP_ERR_NO_MEM;
    dev->bus = bus;
    dev->hz  = 1;
    sensors_made++;
    *out = dev;
    return ESP_OK;
}

void sensor_delete(sensor_handle_t dev)
{
    sensors_deleted++;
    free(dev);
}

esp_err_t sensor_read_temperature(sensor_handle_t dev, float *celsius)
{
    if (dev->broken) return ESP_ERR_TIMEOUT;
    *celsius = 20.5f + (float)dev->bus;
    return ESP_OK;
}

esp_err_t sensor_read_all(sensor_handle_t dev, float *celsius, float *humidity, int16_t *raw)
{
    if (dev->broken) return ESP_ERR_TIMEOUT;
    *celsius  = 20.5f + (float)dev->bus;
    *humidity = 40.25f;
    *raw      = -300;
    return ESP_OK;
}

esp_err_t sensor_read_scaled(sensor_handle_t dev, float *value, int scale)
{
    *value = 1.5f * (float)scale + (float)dev->bus;
    return ESP_OK;
}

esp_err_t sensor_set_rate(sensor_handle_t dev, uint32_t hz)
{
    if (!hz) return ESP_ERR_INVALID_ARG;
    dev->hz = hz;
    return ESP_OK;
}

uint32_t sensor_rate(sensor_handle_t dev)
{
    return dev->hz;
}

esp_err_t sensor_break(sensor_handle_t dev, bool broken)
{
    dev->broken = broken;
    return ESP_OK;
}

esp_err_t sensor_set_label(sensor_handle_t dev, const char *text)
{
    if (strlen(text) >= sizeof dev->label) return ESP_ERR_INVALID_ARG;
    strcpy(dev->label, text);
    return ESP_OK;
}

const char *sensor_label(sensor_handle_t dev)
{
    return dev->label;
}

int sensor_count(void)
{
    return sensors_made - sensors_deleted;
}

bool sensor_busy(sensor_handle_t dev)
{
    return dev->mode == 2;
}

sensor_handle_t sensor_open(int bus)
{
    sensor_handle_t dev;
    return sensor_new(bus, &dev) == ESP_OK ? dev : NULL;
}

int sensor_mode(sensor_handle_t dev, int mode)
{
    int old   = dev->mode;
    dev->mode = mode;
    return old;
}

uint8_t sensor_id(sensor_handle_t dev)
{
    return (uint8_t)(200 + dev->bus);
}

void sensor_reset(sensor_handle_t dev)
{
    dev->mode   = 0;
    dev->broken = false;
}

sensor_err_t sensor_calibrate(sensor_handle_t dev, int32_t points, bool verbose)
{
    (void)dev, (void)verbose;
    return points < 2 ? SENSOR_ERR_POINTS : SENSOR_OK;
}

int64_t sensor_clock(void)
{
    return 7000000001;
}

esp_err_t sensor_since(int64_t from, int64_t to, int64_t *us)
{
    if (from > to) return ESP_ERR_INVALID_ARG;
    *us = to - from;
    return ESP_OK;
}

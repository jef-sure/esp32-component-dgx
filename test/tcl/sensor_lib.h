#pragma once
/*
 * sensor_lib.h
 *
 *  A made-up library of sensors, written as the drivers of ESP-IDF are: a
 *  handle made by a function that returns esp_err_t and writes the handle,
 *  functions of the handle that write what they read through pointers, and
 *  a function that deletes it. sensor.tcmd binds commands to it.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct sensor *sensor_handle_t;

/* the codes of a calibration, of the library's own kind, and their texts */
typedef int sensor_err_t;
#define SENSOR_OK         0
#define SENSOR_ERR_POINTS 7
const char *sensor_err_text(sensor_err_t code);

/* a sensor on a bus: ESP_ERR_INVALID_ARG for a bus below 0, ESP_ERR_NO_MEM */
esp_err_t sensor_new(int bus, sensor_handle_t *out);
void      sensor_delete(sensor_handle_t dev);
/* what it reads: ESP_ERR_TIMEOUT while it is broken */
esp_err_t sensor_read_temperature(sensor_handle_t dev, float *celsius);
esp_err_t sensor_read_all(sensor_handle_t dev, float *celsius, float *humidity, int16_t *raw);
esp_err_t sensor_read_scaled(sensor_handle_t dev, float *value, int scale);
/* ESP_ERR_INVALID_ARG for 0 */
esp_err_t   sensor_set_rate(sensor_handle_t dev, uint32_t hz);
uint32_t    sensor_rate(sensor_handle_t dev);
esp_err_t   sensor_break(sensor_handle_t dev, bool broken);
esp_err_t   sensor_set_label(sensor_handle_t dev, const char *text);
const char *sensor_label(sensor_handle_t dev);
/* the sensors there are */
int  sensor_count(void);
bool sensor_busy(sensor_handle_t dev);
/* a sensor on a bus, NULL for a bus below 0 */
sensor_handle_t sensor_open(int bus);
/* sets the mode, 0 idle, 1 normal, 2 fast, and gives the one it had */
int     sensor_mode(sensor_handle_t dev, int mode);
uint8_t sensor_id(sensor_handle_t dev);
void    sensor_reset(sensor_handle_t dev);
/* microseconds: a time, and those between two times */
int64_t   sensor_clock(void);
esp_err_t sensor_since(int64_t from, int64_t to, int64_t *us);
/* SENSOR_ERR_POINTS for fewer than 2 points */
sensor_err_t sensor_calibrate(sensor_handle_t dev, int32_t points, bool verbose);

/* the sensors made and deleted so far */
extern int sensors_made, sensors_deleted;

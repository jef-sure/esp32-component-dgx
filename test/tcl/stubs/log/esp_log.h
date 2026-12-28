#pragma once
/*
 * esp_log.h
 *
 *  The log of ESP-IDF for test_tcl_log_chip.c: the levels, and the calls
 *  that write a line and set or read the level of a tag, which the test
 *  has. As that of ESP-IDF, it remembers a tag by its address.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

typedef enum
{
    ESP_LOG_NONE,
    ESP_LOG_ERROR,
    ESP_LOG_WARN,
    ESP_LOG_INFO,
    ESP_LOG_DEBUG,
    ESP_LOG_VERBOSE,
} esp_log_level_t;

/* the most the build keeps, CONFIG_LOG_MAXIMUM_LEVEL */
#define LOG_LOCAL_LEVEL ESP_LOG_DEBUG

void            esp_log_level_set(const char *tag, esp_log_level_t level);
esp_log_level_t esp_log_level_get(const char *tag);
void            stub_log(esp_log_level_t level, const char *tag, const char *format, ...) __attribute__((format(printf, 3, 4)));

#define ESP_LOG_LEVEL_LOCAL(level, tag, format, ...)                                 \
    do {                                                                             \
        if (LOG_LOCAL_LEVEL >= (level)) stub_log(level, tag, format, ##__VA_ARGS__); \
    } while (0)

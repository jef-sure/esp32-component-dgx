#pragma once
/*
 * asan_cap.h
 *
 *  Included by one file of each test program. Under AddressSanitizer the
 *  program stops itself once it holds more than 2 GB, however it is built
 *  and run, so that a test that runs away with memory fails alone instead
 *  of starving the machine.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

const char *__asan_default_options(void);

const char *__asan_default_options(void)
{
    return "hard_rss_limit_mb=2048";
}

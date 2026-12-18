#pragma once

/*
 * Flip clock face: an hours card and a minutes card with a date line below. It keeps no time itself: the caller gives
 * the texts and the current time in microseconds. No ESP-IDF calls, so the same code draws on a PC.
 */
#include <stdbool.h>
#include <stdint.h>

#include "dgx_screen.h"

typedef enum
{
    CLOCK_HOURS,
    CLOCK_MINUTES
} clock_card_t;

/* The size of a card's text, two digits or "--", with its terminating zero. */
#define CLOCK_TEXT_MAX 3

/* Draw the face on a 16-bit screen, laid out for its size. false when out of memory. */
bool clock_face_start(dgx_screen_t *screen, const char *hours, const char *minutes, const char *date);

/*
 * Flip a card to `text`, starting at now_us. A card that is moving takes the text once it stops. Both cards may flip at
 * once. Returns false when out of memory; the card then shows the text without a flip.
 */
bool clock_face_flip(clock_card_t card, const char *text, int64_t now_us);

/*
 * Start a fast flap to `text`, with no bounce, for catching up with the time. Returns false when the card cannot take
 * one yet: the previous flap is not halfway down, a normal flip is running or waiting, or there is no memory. Call it
 * again later.
 */
bool clock_face_rush(clock_card_t card, const char *text, int64_t now_us);

/* Redraw the date line. */
void clock_face_date(const char *date);

/* Draw one frame of each moving card. Returns false when nothing is moving. */
bool clock_face_frame(int64_t now_us);

#pragma once
/*
 * A bulb of the extension lamp, which the scripts make at a path, and the
 * function that lets one go.
 */
typedef struct lamp_bulb lamp_bulb_t;

void lamp_bulb_free(lamp_bulb_t *bulb);

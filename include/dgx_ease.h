#pragma once
/*
 * dgx_ease.h
 *
 *  How far an animation has got by the clock, and the easing of that
 *  progress, for any animation. Both kinds of morph take such a t from 0 to
 *  1: the dot morphs of dgx_morph.h and the handwriting morphs of
 *  dgx_hw_font.h, which include this header. The functions are inline: they
 *  are there with any build options, also without CONFIG_DGX_ENABLE_MORPH.
 *
 *      int64_t t0 = esp_timer_get_time();
 *      float   t;
 *      do {
 *          t = dgx_ease_progress(t0, esp_timer_get_time(), 1000000);
 *          draw(dgx_ease(DGX_EASE_SMOOTHSTEP, t));
 *      } while (t < 1.0f);
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>

#include "dgx_deprecated.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @return (now - start) / duration clamped to [0, 1]; 1 if duration <= 0. */
static inline float dgx_ease_progress(int64_t start_us, int64_t now_us, int64_t duration_us)
{
    if (duration_us <= 0) return 1.0f;
    float t = (float)(now_us - start_us) / (float)duration_us;
    return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
}

typedef enum {
    DGX_EASE_LINEAR = 0,
    DGX_EASE_IN_OUT,    ///< 2t² / 1-2(1-t)²
    DGX_EASE_IN_OUT_3,  ///< cubic variant
    DGX_EASE_SMOOTHSTEP, ///< t²(3-2t)

    /* The names of 0.12.20 and before. */
    DGX_MORPH_LINEAR DGX_DEPRECATED("use DGX_EASE_LINEAR")                 = DGX_EASE_LINEAR,
    DGX_MORPH_EASE_IN_OUT DGX_DEPRECATED("use DGX_EASE_IN_OUT")            = DGX_EASE_IN_OUT,
    DGX_MORPH_EASE_IN_OUT_3 DGX_DEPRECATED("use DGX_EASE_IN_OUT_3")        = DGX_EASE_IN_OUT_3,
    DGX_MORPH_SMOOTHSTEP DGX_DEPRECATED("use DGX_EASE_SMOOTHSTEP")         = DGX_EASE_SMOOTHSTEP,
} dgx_easing_t;

/** @return t, a progress from 0 to 1, eased: slow at both ends for every easing but the linear one. */
static inline float dgx_ease(dgx_easing_t easing, float t)
{
    switch (easing) {
    case DGX_EASE_IN_OUT:
        return t < 0.5f ? t * t * 2.0f : 1.0f - (1.0f - t) * (1.0f - t) * 2.0f;
    case DGX_EASE_IN_OUT_3:
        return t < 0.5f ? t * t * t * 4.0f : 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t) * 4.0f;
    case DGX_EASE_SMOOTHSTEP:
        return t * t * (3.0f - 2.0f * t);
    case DGX_EASE_LINEAR:
    default:
        return t;
    }
}

/** @deprecated The names dgx_ease_progress(), dgx_easing_t and dgx_ease() had before. */
DGX_DEPRECATED("use dgx_ease_progress()")
static inline float dgx_morph_progress(int64_t start_us, int64_t now_us, int64_t duration_us)
{
    return dgx_ease_progress(start_us, now_us, duration_us);
}

typedef dgx_easing_t dgx_morph_easing_t DGX_DEPRECATED("use dgx_easing_t");

DGX_DEPRECATED("use dgx_ease()")
static inline float dgx_morph_ease(dgx_easing_t easing, float t) { return dgx_ease(easing, t); }

#ifdef __cplusplus
}
#endif

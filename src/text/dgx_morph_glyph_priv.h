#pragma once
/*
 * dgx_morph_glyph_priv.h
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  The morph of one glyph into another by the order of their dots, as dgx_morph_glyph_create() makes it: in dots of
 *  the font, placed and sized when it is drawn. text/font_morph.c makes it, morph/morph_sources.c draws it.
 */

#include "dgx_morph_sources.h"

struct dgx_morph_glyph_t {
    int number_of_dots; /* of the glyph with more of them; 0 when both glyphs are empty */
    /*
     * Dot i of each glyph, from the origin of the glyph, x_offset and y_offset counted in; the dots one glyph has
     * fewer than the other repeat its last dot. NULL for a glyph with no dots: its dots are all at the middle of the
     * other glyph.
     */
    dgx_point_2d_t *from, *to;
    dgx_point_2d_t  middle_at;   /* the corner of the glyph that has dots, the one an empty glyph comes out of or goes into */
    dgx_point_2d_t  middle_size; /* its width and height less 1: the middle is at middle_at + middle_size * cell / 2 */
};

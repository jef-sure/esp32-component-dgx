/*
 * scale.c
 *
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_scale_priv.h"
#include "dgx_vscreen_priv.h"

/*
 * A line is of indices, a byte a point, or of values, a word a point. The
 * few small helpers that touch the points are put into the code that calls
 * them, where the size is a constant, so the loops over the points of a
 * line are made once for each size; the rest takes the size as it comes.
 */
#define DGX_SCALE_INLINE static inline __attribute__((always_inline))

/* v / n rounded down, also left of 0: the point of the smaller picture a point of the larger one lies in */
static inline int32_t dgx_scale_div(int32_t v, int32_t n)
{
    return v >= 0 ? v / n : -((n - 1 - v) / n);
}

static inline int32_t dgx_scale_clamp(int32_t v, int32_t size)
{
    return v < 0 ? 0 : v >= size ? size - 1 : v;
}

DGX_SCALE_INLINE uint32_t dgx_scale_get(const void *line, size_t bytes, int32_t i)
{
    return bytes == 1 ? ((const uint8_t *)line)[i] : ((const uint32_t *)line)[i];
}

DGX_SCALE_INLINE void dgx_scale_put(void *line, size_t bytes, int32_t i, uint32_t value)
{
    if (bytes == 1) ((uint8_t *)line)[i] = (uint8_t)value;
    else ((uint32_t *)line)[i] = value;
}

/*
 * The neighbourhood of a point E of a line, with the lines one and two
 * before it, towards the top of the picture made larger, and after it:
 *
 *       J
 *     A B C
 *   K D E F L
 *     G H I
 *       M
 *
 * D is the point before E along the line, F the one after it. Scale2x and
 * Scale3x look at A to I, their SFX kin at all of them.
 */
typedef struct {
    uint32_t A, B, C, D, E, F, G, H, I, J, K, L, M;
} dgx_scale_around_t;

/* the neighbourhood of the point k of lines[2], lines[0 .. 4] being the lines two before it to two after it */
DGX_SCALE_INLINE void dgx_scale_around(dgx_scale_around_t *n, const void *const lines[5], size_t bytes, int32_t k, bool sfx)
{
    n->A = dgx_scale_get(lines[1], bytes, k - 1), n->B = dgx_scale_get(lines[1], bytes, k), n->C = dgx_scale_get(lines[1], bytes, k + 1);
    n->D = dgx_scale_get(lines[2], bytes, k - 1), n->E = dgx_scale_get(lines[2], bytes, k), n->F = dgx_scale_get(lines[2], bytes, k + 1);
    n->G = dgx_scale_get(lines[3], bytes, k - 1), n->H = dgx_scale_get(lines[3], bytes, k), n->I = dgx_scale_get(lines[3], bytes, k + 1);
    if (!sfx) return;
    n->J = dgx_scale_get(lines[0], bytes, k), n->K = dgx_scale_get(lines[2], bytes, k - 2);
    n->L = dgx_scale_get(lines[2], bytes, k + 2), n->M = dgx_scale_get(lines[4], bytes, k);
}

/*
 * Scale2x of a point: the two points of its first half, the one towards B,
 * into out[0] and out[1], and of its second half into out[2] and out[3].
 * A corner where two neighbours meet equal, and the two across from them
 * differ, takes their pixel: the steps of a slanted edge are filled in.
 * Scale2xSFX does not fill a corner when the pixel beyond it is E and that
 * diagonal goes no further, which keeps a thin slanted line from growing
 * lumps. Where B and H, or D and F, are equal all four points are E: most
 * of a picture, which dgx_scale_block2() passes over.
 */
static inline void dgx_scale_corners2(const dgx_scale_around_t *n, bool sfx, uint32_t out[4])
{
    const uint32_t B = n->B, D = n->D, E = n->E, F = n->F, H = n->H;
    if (!sfx) {
        out[0] = D == B ? D : E;
        out[1] = B == F ? F : E;
        out[2] = D == H ? D : E;
        out[3] = H == F ? F : E;
        return;
    }
    const uint32_t A = n->A, C = n->C, G = n->G, I = n->I;
    const bool     par0 = B != F && D != H, par1 = B != D && F != H;
    const bool     AE = A == E, CE = C == E, EG = E == G, EI = E == I;
    const bool     art0 = CE || EG, art1 = AE || EI;
    out[0] = B == D && par0 && (!AE || art0 || A == n->J || A == n->K) ? B : E;
    out[1] = B == F && par1 && (!CE || art1 || C == n->J || C == n->L) ? F : E;
    out[2] = D == H && par1 && (!EG || art1 || G == n->K || G == n->M) ? D : E;
    out[3] = F == H && par0 && (!EI || art0 || I == n->L || I == n->M) ? F : E;
}

/* the same, but false and nothing put where B and H, or D and F, are equal: all four points are E there */
static inline bool dgx_scale_block2(const dgx_scale_around_t *n, bool sfx, uint32_t out[4])
{
    if (n->B == n->H || n->D == n->F) return false;
    dgx_scale_corners2(n, sfx, out);
    return true;
}

/*
 * Scale3x of a point: three rows of three points into out[0 .. 8]. The
 * corners are filled as by Scale2x; a point between two corners takes the
 * pixel too where the corner on its other side does not fill in. Scale3xSFX
 * keeps the corners of Scale2xSFX and fills the corner of a 45-degree edge
 * as well. Returns false when all nine points are E.
 */
static inline bool dgx_scale_block3(const dgx_scale_around_t *n, bool sfx, uint32_t out[9])
{
    const uint32_t A = n->A, B = n->B, C = n->C, D = n->D, E = n->E, F = n->F, G = n->G, H = n->H, I = n->I;
    if (!sfx) {
        if (B == H || D == F) return false;
        const bool BD = B == D, BF = B == F, HD = H == D, HF = H == F;
        out[0] = BD ? B : E;
        out[1] = (BD && E != C) || (BF && E != A) ? B : E;
        out[2] = BF ? B : E;
        out[3] = (BD && E != G) || (HD && E != A) ? D : E;
        out[4] = E;
        out[5] = (BF && E != I) || (HF && E != C) ? F : E;
        out[6] = HD ? H : E;
        out[7] = (HD && E != I) || (HF && E != G) ? H : E;
        out[8] = HF ? H : E;
        return true;
    }
    /* every point takes B, D, F or H where it is not E: nothing to do where they are all E, nor where no two of them are equal */
    const bool BD = B == D, BF = B == F, DH = D == H, FH = F == H;
    if ((B == E && D == E && F == E && H == E) || !(BD || BF || DH || FH)) return false;
    const uint32_t J = n->J, K = n->K, L = n->L, M = n->M;
    const bool     AE = A == E, CE = C == E, EG = E == G, EI = E == I;
    const bool     par0 = !(BF || DH), par1 = !(BD || FH);
    const bool     dia0 = AE || EI, dia1 = CE || EG;
    const bool     art0 = BD && par0 && (!AE || dia1 || A == J || A == K);
    const bool     art2 = BF && par1 && (!CE || dia0 || C == J || C == L);
    const bool     art6 = DH && par1 && (!EG || dia0 || G == K || G == M);
    const bool     art8 = FH && par0 && (!EI || dia1 || I == L || I == M);
    out[0] = art0 || (BD && ((CE && C != J && !AE) || (EG && !AE && G != K))) ? B : E;
    out[1] = (art0 && !CE) || (art2 && !AE) ? B : E;
    out[2] = art2 || (BF && ((AE && A != J && !CE) || (EI && !CE && I != L))) ? B : E;
    out[3] = (art0 && !EG) || (art6 && !AE) ? D : E;
    out[4] = E;
    out[5] = (art8 && !CE) || (art2 && !EI) ? F : E;
    out[6] = art6 || (DH && ((AE && A != K && !EG) || (EI && !EG && I != M))) ? H : E;
    out[7] = (art8 && !EG) || (art6 && !EI) ? H : E;
    out[8] = art8 || (FH && ((CE && C != L && !EI) || (EG && !EI && G != M))) ? H : E;
    return true;
}

/*
 * The points from .. from + count - 1 of the n lines (2 or 3) that a pass
 * makes of lines[2], the line of the smaller picture, into rows[0 .. n - 1],
 * the line towards lines[1] first. lines[0 .. 4] are the lines two before
 * it to two after it, their point p at [p - base]; only SFX looks at the
 * outer two.
 */
DGX_SCALE_INLINE void dgx_scale_rows_of(void *const rows[3], size_t bytes, int n, bool sfx, const void *const lines[5], int32_t base, int32_t from,
                                        uint32_t count)
{
    const int32_t last = from + (int32_t)count - 1;
    int32_t       k = dgx_scale_div(from, n), at = 0;
    int           first = (int)(from - k * n);
    for (; k * n <= last; ++k, first = 0) {
        /* the points of this one of the smaller picture the lines take: first .. end of its n */
        const int          end = k * n + n - 1 <= last ? n - 1 : (int)(last - k * n);
        dgx_scale_around_t around;
        dgx_scale_around(&around, lines, bytes, k - base, sfx);
        uint32_t   block[9];
        const bool edge = n == 2 ? dgx_scale_block2(&around, sfx, block) : dgx_scale_block3(&around, sfx, block);
        for (int j = 0; j < n; ++j) {
            for (int s = first; s <= end; ++s) dgx_scale_put(rows[j], bytes, at + s - first, edge ? block[j * n + s] : around.E);
        }
        at += end - first + 1;
    }
}

static void dgx_scale_rows8(void *const rows[3], int n, bool sfx, const void *const lines[5], int32_t base, int32_t from, uint32_t count)
{
    dgx_scale_rows_of(rows, 1, n, sfx, lines, base, from, count);
}

static void dgx_scale_rows32(void *const rows[3], int n, bool sfx, const void *const lines[5], int32_t base, int32_t from, uint32_t count)
{
    dgx_scale_rows_of(rows, 4, n, sfx, lines, base, from, count);
}

static inline void dgx_scale_rows(void *const rows[3], size_t bytes, int n, bool sfx, const void *const lines[5], int32_t base, int32_t from,
                                  uint32_t count)
{
    if (bytes == 1) dgx_scale_rows8(rows, n, sfx, lines, base, from, count);
    else dgx_scale_rows32(rows, n, sfx, lines, base, from, count);
}

/*
 * Scale3x or Scale3xSFX straight into colors of a table, for a display:
 * the three rows a line of the smaller picture makes, rows[0] towards the
 * top, a point `step` pixels after the one before it, -1 for a row made
 * from its end backwards. A point with no edge, most of a picture, puts its
 * nine pixels at once; a point cut by an end of the line goes by its block.
 */
DGX_SCALE_INLINE void dgx_scale_triple_colors(uint16_t *const rows[3], ptrdiff_t step, const void *const lines[5], bool sfx, int32_t base,
                                              int32_t from, uint32_t count, const uint16_t *restrict lut)
{
    const uint8_t *restrict up = lines[1], *restrict mid = lines[2], *restrict down = lines[3];
    const int32_t last = from + (int32_t)count - 1, k_last = dgx_scale_div(last, 3);
    int32_t       k = dgx_scale_div(from, 3);
    uint16_t     *p0 = rows[0], *p1 = rows[1], *p2 = rows[2];
    /* the points first .. end of the block of k, looked at whole */
#define DGX_SCALE_PART(first, end)                                                                                \
    do {                                                                                                          \
        dgx_scale_around_t around;                                                                                \
        dgx_scale_around(&around, lines, 1, k - base, sfx);                                                       \
        uint32_t   block[9];                                                                                      \
        const bool edge = dgx_scale_block3(&around, sfx, block);                                                  \
        for (int s_ = (first); s_ <= (end); ++s_, p0 += step, p1 += step, p2 += step) {                           \
            *p0 = lut[edge ? block[s_] : around.E];                                                               \
            *p1 = lut[edge ? block[3 + s_] : around.E];                                                           \
            *p2 = lut[edge ? block[6 + s_] : around.E];                                                           \
        }                                                                                                         \
    } while (0)
    const int head = (int)(from - 3 * k);
    if (head || k == k_last) {
        DGX_SCALE_PART(head, k == k_last ? (int)(last - 3 * k) : 2);
        if (k == k_last) return;
        ++k;
    }
    /* the whole blocks, d e f sliding along the middle line */
    const int32_t whole_last = 3 * k_last + 2 == last ? k_last : k_last - 1;
    int32_t       i = k - base;
    uint8_t       d = mid[i - 1], e = mid[i], f = mid[i + 1];
    for (; k <= whole_last; ++k, ++i, d = e, e = f, f = mid[i + 1]) {
        const uint8_t b = up[i], h = down[i];
        /* nothing but E comes out where Scale3x finds no edge, and where SFX finds the four around equal to E or no two of them equal */
        const bool flat = !sfx ? b == h || d == f : (b == e && d == e && f == e && h == e) || !(b == d || b == f || d == h || f == h);
        if (flat) {
            const uint16_t c = lut[e];
            p0[0] = p0[step] = p0[2 * step] = c;
            p1[0] = p1[step] = p1[2 * step] = c;
            p2[0] = p2[step] = p2[2 * step] = c;
        } else {
            dgx_scale_around_t around;
            dgx_scale_around(&around, lines, 1, i, sfx);
            uint32_t block[9];
            if (!dgx_scale_block3(&around, sfx, block))
                for (int j = 0; j < 9; ++j) block[j] = e;
            p0[0] = lut[block[0]], p0[step] = lut[block[1]], p0[2 * step] = lut[block[2]];
            p1[0] = lut[block[3]], p1[step] = lut[block[4]], p1[2 * step] = lut[block[5]];
            p2[0] = lut[block[6]], p2[step] = lut[block[7]], p2[2 * step] = lut[block[8]];
        }
        p0 += 3 * step, p1 += 3 * step, p2 += 3 * step;
    }
    if (k == k_last) DGX_SCALE_PART(0, (int)(last - 3 * k));
#undef DGX_SCALE_PART
}

/*
 * Scale2x or Scale2xSFX of a line of indices, both halves at once, into
 * `top` and `bottom`: the picture twice as large that 4 is made from, and
 * the lines of a virtual screen. A point with no edge, most of a picture,
 * is put at once; only the others look at their neighbours.
 */
DGX_SCALE_INLINE void dgx_scale_index_pair(uint8_t *restrict top, uint8_t *restrict bottom, const void *const lines[5], bool sfx, int32_t base,
                                           int32_t from, uint32_t count)
{
    if (!count) return;
    const uint8_t *restrict up = lines[1], *restrict mid = lines[2], *restrict down = lines[3];
    uint32_t k = (uint32_t)(dgx_scale_div(from, 2) - base);
    uint8_t  d = mid[k - 1], e = mid[k], f = mid[k + 1];
    uint32_t left = count;
    if (from & 1) {
        /* the line starts with the second point of a pair */
        dgx_scale_around_t around;
        dgx_scale_around(&around, lines, 1, (int32_t)k, sfx);
        uint32_t   block[4];
        const bool edge = dgx_scale_block2(&around, sfx, block);
        *top++          = (uint8_t)(edge ? block[1] : e);
        *bottom++       = (uint8_t)(edge ? block[3] : e);
        --left;
        ++k;
        d = e, e = f, f = mid[k + 1];
    }
    for (; left >= 2; left -= 2, ++k, d = e, e = f, f = mid[k + 1]) {
        const uint8_t b = up[k], h = down[k];
        if (b == h || d == f) {
            top[0] = top[1] = bottom[0] = bottom[1] = e;
        } else if (!sfx) {
            top[0]    = d == b ? d : e;
            top[1]    = b == f ? f : e;
            bottom[0] = d == h ? d : e;
            bottom[1] = h == f ? f : e;
        } else {
            dgx_scale_around_t around;
            dgx_scale_around(&around, lines, 1, (int32_t)k, true);
            uint32_t block[4];
            dgx_scale_corners2(&around, true, block);
            top[0] = (uint8_t)block[0], top[1] = (uint8_t)block[1];
            bottom[0] = (uint8_t)block[2], bottom[1] = (uint8_t)block[3];
        }
        top += 2, bottom += 2;
    }
    if (left) {
        /* the line ends with the first point of a pair */
        dgx_scale_around_t around;
        dgx_scale_around(&around, lines, 1, (int32_t)k, sfx);
        uint32_t   block[4];
        const bool edge = dgx_scale_block2(&around, sfx, block);
        *top            = (uint8_t)(edge ? block[0] : e);
        *bottom         = (uint8_t)(edge ? block[2] : e);
    }
}

static void dgx_scale_plain_pair(uint8_t *top, uint8_t *bottom, const void *const lines[5], int32_t base, int32_t from, uint32_t count)
{
    dgx_scale_index_pair(top, bottom, lines, false, base, from, count);
}

static void dgx_scale_sfx_pair(uint8_t *top, uint8_t *bottom, const void *const lines[5], int32_t base, int32_t from, uint32_t count)
{
    dgx_scale_index_pair(top, bottom, lines, true, base, from, count);
}

/* a word of two pixels, where the pointer is on a boundary of a word */
static inline void dgx_scale_put_word(uint32_t *to, uint32_t word)
{
    memcpy(to, &word, sizeof(word));
}

/*
 * The same as dgx_scale_plain_pair() straight into colors: half 0 into
 * `top`, half 1 into `bottom`, a point `step` pixels from the one before it
 * (-1 for a line made backwards). With `sfx` the corners are those of
 * Scale2xSFX, which looks at lines[0] and lines[4] too.
 */
DGX_SCALE_INLINE void dgx_scale_pair_colors(uint16_t *restrict top, uint16_t *restrict bottom, ptrdiff_t step, const void *const lines[5], bool sfx,
                                            int32_t base, int32_t from, uint32_t count, const uint16_t *restrict lut)
{
    if (!count) return;
    const uint8_t *restrict up = lines[1], *restrict mid = lines[2], *restrict down = lines[3];
    uint32_t k = (uint32_t)(dgx_scale_div(from, 2) - base);
    uint8_t  d = mid[k - 1], e = mid[k], f = mid[k + 1];
    uint32_t left = count;
    if (from & 1) {
        /* the line starts with the second point of a pair */
        dgx_scale_around_t around;
        dgx_scale_around(&around, lines, 1, (int32_t)k, sfx);
        uint32_t   block[4];
        const bool edge = dgx_scale_block2(&around, sfx, block);
        *top            = lut[edge ? block[1] : e];
        *bottom         = lut[edge ? block[3] : e];
        top += step, bottom += step;
        --left;
        ++k;
        d = e, e = f, f = mid[k + 1];
    }
    /*
     * The two points of a pair lie side by side in memory, the first one at
     * the higher address when the line is made backwards. Where both rows
     * have a pair on a boundary of a word, a pair goes as one word.
     */
    uint32_t *word_top = (uint32_t *)(step > 0 ? top : top - 1), *word_bottom = (uint32_t *)(step > 0 ? bottom : bottom - 1);
    if (left >= 2 && !(((uintptr_t)word_top | (uintptr_t)word_bottom) & 3u)) {
        /* where the first point and the second go in a word: the low half is the lower address */
        const unsigned first_at = step > 0 ? 0u : 16u, second_at = 16u - first_at;
        for (; left >= 2; left -= 2, ++k, d = e, e = f, f = mid[k + 1]) {
            const uint8_t  b = up[k], h = down[k];
            const uint32_t c = lut[e];
            if (b == h || d == f) {
                /* no edge here: most of a picture */
                const uint32_t both = c | c << 16;
                dgx_scale_put_word(word_top, both);
                dgx_scale_put_word(word_bottom, both);
            } else if (!sfx) {
                const uint32_t cd = lut[d], cf = lut[f];
                dgx_scale_put_word(word_top, (d == b ? cd : c) << first_at | (b == f ? cf : c) << second_at);
                dgx_scale_put_word(word_bottom, (d == h ? cd : c) << first_at | (h == f ? cf : c) << second_at);
            } else {
                dgx_scale_around_t around;
                dgx_scale_around(&around, lines, 1, (int32_t)k, true);
                uint32_t block[4];
                dgx_scale_corners2(&around, true, block);
                dgx_scale_put_word(word_top, (uint32_t)lut[block[0]] << first_at | (uint32_t)lut[block[1]] << second_at);
                dgx_scale_put_word(word_bottom, (uint32_t)lut[block[2]] << first_at | (uint32_t)lut[block[3]] << second_at);
            }
            word_top += step, word_bottom += step;
        }
        top    = (uint16_t *)word_top + (step > 0 ? 0 : 1);
        bottom = (uint16_t *)word_bottom + (step > 0 ? 0 : 1);
    }
    for (; left >= 2; left -= 2, ++k, d = e, e = f, f = mid[k + 1]) {
        const uint8_t  b = up[k], h = down[k];
        const uint16_t c = lut[e];
        if (b == h || d == f) {
            /* no edge here: most of a picture */
            top[0] = top[step] = bottom[0] = bottom[step] = c;
        } else if (!sfx) {
            const uint16_t cd = lut[d], cf = lut[f];
            top[0]            = d == b ? cd : c;
            top[step]         = b == f ? cf : c;
            bottom[0]         = d == h ? cd : c;
            bottom[step]      = h == f ? cf : c;
        } else {
            dgx_scale_around_t around;
            dgx_scale_around(&around, lines, 1, (int32_t)k, true);
            uint32_t block[4];
            dgx_scale_corners2(&around, true, block);
            top[0] = lut[block[0]], top[step] = lut[block[1]];
            bottom[0] = lut[block[2]], bottom[step] = lut[block[3]];
        }
        top += 2 * step, bottom += 2 * step;
    }
    if (left) {
        /* the line ends with the first point of a pair */
        dgx_scale_around_t around;
        dgx_scale_around(&around, lines, 1, (int32_t)k, sfx);
        uint32_t   block[4];
        const bool edge = dgx_scale_block2(&around, sfx, block);
        *top            = lut[edge ? block[0] : e];
        *bottom         = lut[edge ? block[2] : e];
    }
}

/*
 * The points of the smaller picture a pass n times as large needs for the
 * points from .. from + count - 1 of its lines, with two more on either
 * side for the neighbours of the outermost ones.
 */
static void dgx_scale_span(int32_t from, uint32_t count, int32_t n, int32_t *base, uint32_t *len)
{
    *base = dgx_scale_div(from, n) - 2;
    *len  = (uint32_t)(dgx_scale_div(from + (int32_t)count - 1, n) + 2 - *base + 1);
}

/* the scratch of the lines, in this order: rows of colors not asked for, the lines made last, the kept lines of the two pictures */
typedef struct {
    size_t   spare, made, kept0, kept1;
    uint32_t len0, len1; /* points a kept line may have at most */
    uint8_t  block;
    bool     smoothed;
} dgx_scale_layout_t;

static inline size_t dgx_scale_words(size_t bytes)
{
    return (bytes + 3u) & ~(size_t)3u;
}

static void dgx_scale_layout(uint8_t scale, uint8_t smooth, uint32_t count, size_t bytes, dgx_scale_layout_t *l)
{
    if (!scale) scale = 1;
    l->smoothed = smooth && (scale == 2 || scale == 3 || scale == 4);
    l->block    = l->smoothed ? (scale == 3 ? 3 : 2) : scale;
    /* dgx_scale_span() of any `from` takes at most so many points */
    if (l->smoothed && scale == 4) {
        l->len1 = count / 2u + 6u;
        l->len0 = l->len1 / 2u + 6u;
    } else {
        l->len1 = 0;
        l->len0 = count / l->block + 6u;
    }
    l->spare = bytes == 1 ? dgx_scale_words(2u * 2u * (size_t)count) : 0;
    l->made  = dgx_scale_words((l->smoothed ? l->block : 1u) * (size_t)count * bytes);
    l->kept0 = 8u * dgx_scale_words((size_t)l->len0 * bytes);
    l->kept1 = 8u * dgx_scale_words((size_t)l->len1 * bytes);
}

size_t dgx_scale_scratch(uint8_t scale, uint8_t smooth, uint32_t count, size_t bytes)
{
    dgx_scale_layout_t l;
    dgx_scale_layout(scale, smooth, count, bytes, &l);
    return l.spare + l.made + l.kept0 + l.kept1;
}

static void dgx_scale_begin(dgx_scale_lines_t *lines, size_t bytes, uint32_t width, uint32_t height, uint8_t scale, uint8_t smooth, bool along_y,
                            int32_t from, uint32_t count, uint8_t *scratch)
{
    dgx_scale_layout_t l;
    dgx_scale_layout(scale, smooth, count, bytes, &l);
    lines->width   = width;
    lines->height  = height;
    lines->scale   = scale ? scale : 1;
    lines->smooth  = l.smoothed ? smooth : 0;
    lines->block   = l.block;
    lines->along_y = along_y;
    lines->from    = from;
    lines->count   = count;
    if (l.smoothed && lines->scale == 4) {
        /* the points of the picture twice as large the last pass needs, and of the picture itself those need */
        dgx_scale_span(from, count, 2, &lines->base[1], &lines->len[1]);
        dgx_scale_span(lines->base[1], lines->len[1], 2, &lines->base[0], &lines->len[0]);
    } else {
        dgx_scale_span(from, count, lines->block, &lines->base[0], &lines->len[0]);
        lines->base[1] = 0, lines->len[1] = 0;
    }
    lines->spare[0] = (uint16_t *)scratch;
    lines->spare[1] = lines->spare[0] + count;
    scratch += l.spare;
    for (int j = 0; j < 3; ++j) lines->made[j] = scratch + (j < (l.smoothed ? l.block : 1) ? (size_t)j * count * bytes : 0u);
    scratch += l.made;
    lines->made_from = INT32_MIN;
    for (int i = 0; i < 8; ++i) {
        lines->tag[0][i]  = INT32_MIN;
        lines->tag[1][i]  = INT32_MIN;
        lines->line[0][i] = scratch + (size_t)i * (l.kept0 / 8u);
        lines->line[1][i] = scratch + l.kept0 + (size_t)i * (l.kept1 / 8u);
    }
}

void dgx_scale_lines_begin(dgx_scale_lines_t *lines, const dgx_bus_indexed_t *picture, bool along_y, int32_t from, uint32_t count, uint8_t *scratch)
{
    lines->picture = picture;
    memset(&lines->source, 0, sizeof(lines->source));
    dgx_scale_begin(lines, 1, picture->width, picture->height, picture->scale, picture->smooth, along_y, from, count, scratch);
}

void dgx_scale_values_begin(dgx_scale_lines_t *lines, const dgx_scale_source_t *source, uint8_t scale, uint8_t smooth, bool along_y, int32_t from,
                            uint32_t count, uint8_t *scratch)
{
    lines->picture = NULL;
    lines->source  = *source;
    dgx_scale_begin(lines, 4, (uint32_t)source->screen->width, (uint32_t)source->screen->height, scale, smooth, along_y, from, count, scratch);
}

/* the values of the line c of a source, its points base .. base + len - 1 cut by `run`, the length of a line */
static void dgx_scale_fetch_values(const dgx_scale_source_t *source, bool along_y, int32_t c, int32_t base, uint32_t len, int32_t run, uint32_t *out)
{
    for (uint32_t i = 0; i < len; ++i) {
        const int32_t p = dgx_scale_clamp(base + (int32_t)i, run), x = along_y ? c : p, y = along_y ? p : c;
        if (!source->memory) {
            out[i] = source->screen->get_pixel((dgx_screen_t *)source->screen, x, y);
            continue;
        }
        out[i] = dgx_vscreen_value(source->memory + (size_t)y * source->pitch + (size_t)x * source->bytes, source->bytes);
    }
}

/* the line t of the picture itself made into its slot, its points base[0] .. base[0] + len[0] - 1; past its edges its last pixel goes on */
static const void *dgx_scale_make0(dgx_scale_lines_t *lines, size_t bytes, int32_t t)
{
    void *line = lines->line[0][t & 7];
    lines->tag[0][t & 7] = t;
    const int32_t run    = lines->along_y ? lines->height : lines->width;
    const int32_t c      = dgx_scale_clamp(t, lines->along_y ? lines->width : lines->height);
    if (bytes == 1) {
        const dgx_bus_indexed_t *picture = lines->picture;
        const uint32_t           step    = lines->along_y ? picture->pitch : 1u;
        const uint8_t           *first   = picture->pixels + (size_t)c * (lines->along_y ? 1u : picture->pitch);
        uint8_t                 *out     = line;
        /* the points before the picture, those of it, and those past its end */
        const int32_t base = lines->base[0], len = (int32_t)lines->len[0];
        const int32_t begin = dgx_scale_clamp(-base, len + 1), end = run - base < begin ? begin : run - base < len ? run - base : len;
        memset(out, first[0], (size_t)begin);
        if (step == 1u) memcpy(out + begin, first + (base + begin), (size_t)(end - begin));
        else for (int32_t i = begin; i < end; ++i) out[i] = first[(size_t)(base + i) * step];
        memset(out + end, first[(size_t)(run - 1) * step], (size_t)(len - end));
    } else {
        dgx_scale_fetch_values(&lines->source, lines->along_y, c, lines->base[0], lines->len[0], run, line);
    }
    return line;
}

/* the line t of the picture itself: kept, or made now */
static inline const void *dgx_scale_kept0(dgx_scale_lines_t *lines, size_t bytes, int32_t t)
{
    return lines->tag[0][t & 7] == t ? lines->line[0][t & 7] : dgx_scale_make0(lines, bytes, t);
}

/* the five lines of the picture itself around its line t; plain smoothing does not look at the outer two, and they are not made */
static void dgx_scale_around0(dgx_scale_lines_t *lines, size_t bytes, bool sfx, int32_t t, const void *around[5])
{
    around[1] = dgx_scale_kept0(lines, bytes, t - 1);
    around[2] = dgx_scale_kept0(lines, bytes, t);
    around[3] = dgx_scale_kept0(lines, bytes, t + 1);
    around[0] = sfx ? dgx_scale_kept0(lines, bytes, t - 2) : around[1];
    around[4] = sfx ? dgx_scale_kept0(lines, bytes, t + 2) : around[3];
}

/*
 * The line t of the picture twice as large, at 4. It is made with the other
 * line of its pair into the slots next to each other: the five lines in a
 * row a line of the larger picture needs lie in three pairs, in six of the
 * eight slots, and none of them is put out by another while they are used.
 */
static const void *dgx_scale_make1(dgx_scale_lines_t *lines, size_t bytes, int32_t t)
{
    void *line = lines->line[1][t & 7];
    const int32_t half = dgx_scale_div(t, 2), even = 2 * half;
    lines->tag[1][even & 7]       = even;
    lines->tag[1][(even + 1) & 7] = even + 1;
    const bool  sfx               = lines->smooth == DGX_BUS_SMOOTH_SFX;
    const void *around[5];
    dgx_scale_around0(lines, bytes, sfx, half, around);
    void *const rows[3] = {lines->line[1][even & 7], lines->line[1][(even + 1) & 7], NULL};
    if (bytes == 1 && !sfx) dgx_scale_plain_pair(rows[0], rows[1], around, lines->base[0], lines->base[1], lines->len[1]);
    else if (bytes == 1) dgx_scale_sfx_pair(rows[0], rows[1], around, lines->base[0], lines->base[1], lines->len[1]);
    else dgx_scale_rows(rows, bytes, 2, sfx, around, lines->base[0], lines->base[1], lines->len[1]);
    return line;
}

/* the line t of the picture twice as large: kept, or made now with the other line of its pair */
static inline const void *dgx_scale_kept1(dgx_scale_lines_t *lines, size_t bytes, int32_t t)
{
    return lines->tag[1][t & 7] == t ? lines->line[1][t & 7] : dgx_scale_make1(lines, bytes, t);
}

/* the five lines the last pass makes the lines of block b from, and the point at [0] of them */
static inline int32_t dgx_scale_around_last(dgx_scale_lines_t *lines, size_t bytes, int32_t b, const void *around[5])
{
    const bool sfx = lines->smooth == DGX_BUS_SMOOTH_SFX;
    if (lines->scale != 4) {
        dgx_scale_around0(lines, bytes, sfx, b, around);
        return lines->base[0];
    }
    around[1] = dgx_scale_kept1(lines, bytes, b - 1);
    around[2] = dgx_scale_kept1(lines, bytes, b);
    around[3] = dgx_scale_kept1(lines, bytes, b + 1);
    around[0] = sfx ? dgx_scale_kept1(lines, bytes, b - 2) : around[1];
    around[4] = sfx ? dgx_scale_kept1(lines, bytes, b + 2) : around[3];
    return lines->base[1];
}

/* the points of `line`, the point p at [p - base], each repeated n times, into the `count` points of `out` from `from` on */
static void dgx_scale_repeat(void *out, size_t bytes, const void *line, int32_t base, int32_t from, uint32_t count, int32_t n)
{
    int32_t k   = dgx_scale_div(from, n);
    int32_t run = (k + 1) * n - from; /* what is left of the first square */
    for (uint32_t i = 0; i < count; ++k, run = n) {
        const uint32_t value = dgx_scale_get(line, bytes, k - base);
        for (; run > 0 && i < count; --run, ++i) dgx_scale_put(out, bytes, (int32_t)i, value);
    }
}

static const void *dgx_scale_line_of(dgx_scale_lines_t *lines, size_t bytes, int32_t at)
{
    const int32_t n = lines->block, b = dgx_scale_div(at, n);
    if (b != lines->made_from) {
        lines->made_from = b;
        if (!lines->smooth) {
            /* every point a square: the line of the picture it lies in, each point repeated */
            dgx_scale_repeat(lines->made[0], bytes, dgx_scale_kept0(lines, bytes, b), lines->base[0], lines->from, lines->count, n);
        } else {
            const void   *around[5];
            const int32_t base = dgx_scale_around_last(lines, bytes, b, around);
            const bool    sfx  = lines->smooth == DGX_BUS_SMOOTH_SFX;
            if (n == 2 && bytes == 1 && !sfx) {
                dgx_scale_plain_pair(lines->made[0], lines->made[1], around, base, lines->from, lines->count);
            } else if (n == 2 && bytes == 1) {
                dgx_scale_sfx_pair(lines->made[0], lines->made[1], around, base, lines->from, lines->count);
            } else {
                dgx_scale_rows(lines->made, bytes, n, sfx, around, base, lines->from, lines->count);
            }
        }
    }
    return lines->smooth ? lines->made[at - b * n] : lines->made[0];
}

const uint8_t *dgx_scale_line(dgx_scale_lines_t *lines, int32_t at)
{
    return dgx_scale_line_of(lines, 1, at);
}

const uint32_t *dgx_scale_values(dgx_scale_lines_t *lines, int32_t at)
{
    return dgx_scale_line_of(lines, 4, at);
}

void dgx_scale_colors(dgx_scale_lines_t *lines, int32_t at, int dir, uint32_t asked, uint16_t *row, ptrdiff_t pitch, ptrdiff_t step)
{
    const bool      sfx = lines->smooth == DGX_BUS_SMOOTH_SFX;
    const uint16_t *lut = lines->picture->lut;
    const void     *around[5];
    if (lines->block == 2) {
        /* a pair, the usual block, without a division: the line asked first, and its other one, asked too or not */
        uint16_t     *pair[2];
        const int32_t j = at & 1;
        pair[j]         = row;
        pair[j ^ 1]     = asked == 2 ? row + pitch : lines->spare[0] + (step < 0 ? lines->count - 1u : 0u);
        const int32_t base = dgx_scale_around_last(lines, 1, dgx_scale_div(at, 2), around);
        if (sfx) dgx_scale_pair_colors(pair[0], pair[1], step, around, true, base, lines->from, lines->count, lut);
        else dgx_scale_pair_colors(pair[0], pair[1], step, around, false, base, lines->from, lines->count, lut);
        return;
    }
    const int32_t n = lines->block, b = dgx_scale_div(at, n), j = at - b * n;
    /* the lines asked for go to their rows, the others of the block to rows nobody looks at */
    uint16_t *rows[3] = {NULL, NULL, NULL};
    for (uint32_t i = 0; i < asked; ++i) rows[j + (int32_t)i * dir] = row + (ptrdiff_t)i * pitch;
    for (int r = 0, s = 0; r < n; ++r) {
        if (!rows[r]) rows[r] = lines->spare[s++] + (step < 0 ? lines->count - 1u : 0u);
    }
    const int32_t base = dgx_scale_around_last(lines, 1, b, around);
    if (sfx) dgx_scale_triple_colors(rows, step, around, true, base, lines->from, lines->count, lut);
    else dgx_scale_triple_colors(rows, step, around, false, base, lines->from, lines->count, lut);
}

/* ------------------------------------------------------------------------- */
/*  Half again as large                                                      */
/* ------------------------------------------------------------------------- */

/* RGB565 with room above every channel, for the sum of four */
#define DGX_SCALE_ROOMY(c) (((c) | (c) << 16) & 0x07E0F81Fu)
#define DGX_SCALE_HALVES   (2u << 21 | 2u << 11 | 2u)

/* a sum of four such colors made their mean, halves up, the high byte first as a display takes it */
DGX_SCALE_INLINE uint16_t dgx_scale_mean16(uint32_t sum)
{
    const uint32_t m = (sum + DGX_SCALE_HALVES) >> 2 & 0x07E0F81Fu, color = (m | m >> 16) & 0xffffu;
    return (uint16_t)(color << 8 | color >> 8);
}

/* the mean of n values of a depth, 2 to 4 of them, channel by channel, halves up; the channels are those of dgx_alpha_mix() */
static uint32_t dgx_scale_mean(uint8_t bits, const uint32_t *values, uint32_t n)
{
    static const struct {
        uint8_t bits, mask, shift[4]; /* of the channels, a shift of 255 for none */
    } depths[] = {{1, 1, {0, 255, 255, 255}},  {4, 15, {4, 255, 255, 255}}, {8, 255, {0, 255, 255, 255}}, {12, 15, {4, 8, 12, 255}},
                  {18, 63, {2, 10, 18, 255}}, {24, 255, {0, 8, 16, 255}},  {32, 255, {0, 8, 16, 24}}};
    uint32_t mean = 0;
    if (bits == 16) {
        static const uint8_t shift[3] = {0, 5, 11}, mask[3] = {31, 63, 31};
        for (int c = 0; c < 3; ++c) {
            uint32_t sum = n / 2u;
            for (uint32_t i = 0; i < n; ++i) sum += values[i] >> shift[c] & mask[c];
            mean |= sum / n << shift[c];
        }
        return mean;
    }
    unsigned d = 0;
    while (d + 1u < sizeof(depths) / sizeof(depths[0]) && depths[d].bits != bits) ++d;
    for (int c = 0; c < 4 && depths[d].shift[c] != 255; ++c) {
        uint32_t sum = n / 2u;
        for (uint32_t i = 0; i < n; ++i) sum += values[i] >> depths[d].shift[c] & depths[d].mask;
        mean |= sum / n << depths[d].shift[c];
    }
    return mean;
}

/*
 * The 6x6 points Scale3x makes of the 2x2 points of the picture from the
 * point i of upper[2] on, lower[2] the line after it, into `points`.
 */
static __attribute__((noinline)) void dgx_scale_3_2_points(uint32_t points[36], const void *const upper[5], const void *const lower[5], size_t bytes,
                                                           uint8_t smooth, int32_t i)
{
    for (int q = 0; q < 4; ++q) {
        dgx_scale_around_t around;
        dgx_scale_around(&around, q & 2 ? lower : upper, bytes, i + (q & 1), smooth == DGX_BUS_SMOOTH_SFX);
        uint32_t   block[9];
        const bool edge = smooth && dgx_scale_block3(&around, smooth == DGX_BUS_SMOOTH_SFX, block);
        uint32_t  *to   = points + (q & 2 ? 18 : 0) + (q & 1 ? 3 : 0);
        for (int k = 0; k < 9; ++k) to[k / 3 * 6 + k % 3] = edge ? block[k] : around.E;
    }
}

/*
 * What a point E of the picture gives the pixels around it: it is one of
 * four, the pixel at the outer corner of the four is made of its points
 * alone, two pixels are shared with the points beside it, and the middle one
 * with all. In the sums 4 points of its 9 go to `corner`, 2 to `along`, the
 * pixel shared with the point next to it along the line, 2 to `across` and 1
 * to `middle`. The neighbours are named for the first point of the four,
 * outer ones above and to the left; for the others they are given mirrored,
 * which changes nothing in Scale3x or its SFX kin.
 */
typedef struct {
    uint32_t corner, along, across, middle;
} dgx_scale_share_t;

DGX_SCALE_INLINE uint32_t dgx_scale_roomy(size_t bytes, const uint16_t *lut, uint32_t value)
{
    const uint32_t color = bytes == 1 ? lut[value] : value;
    return DGX_SCALE_ROOMY(color);
}

/* what E gives by Scale3xSFX, apart from the loop: its rules are long, and the four points of a block share them */
static __attribute__((noinline)) void dgx_scale_3_2_share_sfx(dgx_scale_share_t *share, const dgx_scale_around_t *n, size_t bytes, const uint16_t *lut)
{
    uint32_t block[9];
    if (!dgx_scale_block3(n, true, block)) return;
    for (int k = 0; k < 9; ++k) block[k] = dgx_scale_roomy(bytes, lut, block[k]);
    share->corner = block[0] + block[1] + block[3] + block[4];
    share->along  = block[2] + block[5];
    share->across = block[6] + block[7];
    share->middle = block[8];
}

/* the points of E where two of its neighbours are equal, and more may come out than E */
DGX_SCALE_INLINE void dgx_scale_3_2_share(dgx_scale_share_t *share, const dgx_scale_around_t *n, uint8_t smooth, size_t bytes, const uint16_t *lut)
{
    if (smooth == DGX_BUS_SMOOTH_SFX) {
        dgx_scale_3_2_share_sfx(share, n, bytes, lut);
        return;
    }
    /* Scale3x: what each neighbour puts in place of E, by the rules of dgx_scale_block3() */
    const uint32_t E = n->E;
    if (n->B == n->H || n->D == n->F) return;
    const bool     A = E != n->A, C = E != n->C, G = E != n->G, I = E != n->I;
    const uint32_t e = share->middle;
    if (n->B == n->D) {
        const uint32_t more = dgx_scale_roomy(bytes, lut, n->B) - e;
        share->corner += more * (1u + C + G);
    }
    if (n->H == n->F) {
        const uint32_t more = dgx_scale_roomy(bytes, lut, n->H) - e;
        share->middle += more;
        if (C) share->along += more;
        if (G) share->across += more;
    }
    if (n->B == n->F) {
        const uint32_t more = dgx_scale_roomy(bytes, lut, n->B) - e;
        share->along += more;
        if (A) share->corner += more;
        if (I) share->along += more;
    }
    if (n->H == n->D) {
        const uint32_t more = dgx_scale_roomy(bytes, lut, n->H) - e;
        share->across += more;
        if (A) share->corner += more;
        if (I) share->across += more;
    }
}

/* the same not in line: for the loop that serves many kinds, to keep the code small */
static __attribute__((noinline)) void dgx_scale_3_2_share_apart(dgx_scale_share_t *share, const dgx_scale_around_t *n, uint8_t smooth, size_t bytes,
                                                                const uint16_t *lut)
{
    dgx_scale_3_2_share(share, n, smooth, bytes, lut);
}

typedef void (*dgx_scale_3_2_share_func_t)(dgx_scale_share_t *share, const dgx_scale_around_t *n, uint8_t smooth, size_t bytes, const uint16_t *lut);

/* a word of points or colors, whatever type they are of */
typedef uint32_t __attribute__((may_alias)) dgx_scale_word_t;

/* the four points of a byte from the point i of a line on, i a multiple of 4 */
static inline uint32_t dgx_scale_word_at(const void *line, int32_t i)
{
    return *(const dgx_scale_word_t *)(const void *)((const uint8_t *)line + i);
}

/*
 * The three lines two lines of the picture make, of RGB565 colors, with no
 * holes, the high byte of a color first. Four points alike, most of a picture
 * of a game, are one color nine times unless a corner of them is cut.
 */
DGX_SCALE_INLINE void dgx_scale_3_2_colors(dgx_scale_3_2_t *s, const void *const upper[5], const void *const lower[5], size_t bytes, uint8_t smooth,
                                           const uint16_t *lut, dgx_scale_3_2_share_func_t share)
{
    uint16_t *restrict r0 = (uint16_t *)s->row[0], *restrict r1 = (uint16_t *)s->row[1], *restrict r2 = (uint16_t *)s->row[2];
    const void *up = upper[1], *m0 = upper[2], *m1 = lower[2], *down = lower[3];
    int32_t     i  = 2 * s->first - s->lines.base[0];
    uint32_t    l0 = dgx_scale_get(m0, bytes, i - 1), l1 = dgx_scale_get(m1, bytes, i - 1);
    uint32_t    a = dgx_scale_get(m0, bytes, i), c = dgx_scale_get(m1, bytes, i);
    for (uint32_t left = s->blocks; left; --left, i += 2, r0 += 3, r1 += 3, r2 += 3) {
        const uint32_t b = dgx_scale_get(m0, bytes, i + 1), d = dgx_scale_get(m1, bytes, i + 1);
        const uint32_t e0 = dgx_scale_get(m0, bytes, i + 2), e1 = dgx_scale_get(m1, bytes, i + 2);
        uint32_t       ua = 0, ub = 0, da = 0, db = 0;
        if (smooth) {
            ua = dgx_scale_get(up, bytes, i), ub = dgx_scale_get(up, bytes, i + 1);
            da = dgx_scale_get(down, bytes, i), db = dgx_scale_get(down, bytes, i + 1);
        }
        const uint32_t ra = dgx_scale_roomy(bytes, lut, a);
        if (a == b && a == c && a == d &&
            (!smooth || ((ua != l0 || ua == a) && (ub != e0 || ub == a) && (da != l1 || da == a) && (db != e1 || db == a)))) {
            const uint32_t color = dgx_scale_mean16(4u * ra);
            r0[0] = color, r0[1] = color, r0[2] = color;
            r1[0] = color, r1[1] = color, r1[2] = color;
            r2[0] = color, r2[1] = color, r2[2] = color;
            l0 = b, l1 = d, a = e0, c = e1;
            if (bytes == 1 && a == b && c == b) {
                /*
                 * The color goes on: blocks with its points on both sides have no corner to cut, whatever lies above and
                 * below, and are put two at a time, by words. The points of an even block and its three colors in the
                 * lines are aligned for that.
                 */
                const uint32_t four = b * 0x01010101u, two = color << 16 | color;
                while (left > 3 && (i + 2) % 4 == 0 && dgx_scale_word_at(m0, i + 2) == four && dgx_scale_word_at(m1, i + 2) == four &&
                       dgx_scale_get(m0, 1, i + 6) == b && dgx_scale_get(m1, 1, i + 6) == b) {
                    dgx_scale_word_t *w0 = (dgx_scale_word_t *)(void *)(r0 + 3), *w1 = (dgx_scale_word_t *)(void *)(r1 + 3);
                    dgx_scale_word_t *w2 = (dgx_scale_word_t *)(void *)(r2 + 3);
                    w0[0] = two, w0[1] = two, w0[2] = two;
                    w1[0] = two, w1[1] = two, w1[2] = two;
                    w2[0] = two, w2[1] = two, w2[2] = two;
                    left -= 2, i += 4, r0 += 6, r1 += 6, r2 += 6;
                }
            }
            continue;
        }
        const uint32_t rb = dgx_scale_roomy(bytes, lut, b), rc = dgx_scale_roomy(bytes, lut, c), rd = dgx_scale_roomy(bytes, lut, d);
        /* two lines or two columns of one color each, with no corner to cut: half of what is not of one color, and three colors in all */
        if (a == b && c == d &&
            (!smooth || ((ua != l0 || ua == a) && (ub != e0 || ub == a) && (da != l1 || da == c) && (db != e1 || db == c) && l0 != c && e0 != c && l1 != a &&
                         e1 != a))) {
            const uint16_t first = dgx_scale_mean16(4u * ra), mixed = dgx_scale_mean16(2u * (ra + rc)), last = dgx_scale_mean16(4u * rc);
            r0[0] = first, r0[1] = first, r0[2] = first;
            r1[0] = mixed, r1[1] = mixed, r1[2] = mixed;
            r2[0] = last, r2[1] = last, r2[2] = last;
            l0 = b, l1 = d, a = e0, c = e1;
            continue;
        }
        if (a == c && b == d &&
            (!smooth || ((l0 != ua || l0 == a) && (l1 != da || l1 == a) && (e0 != ub || e0 == b) && (e1 != db || e1 == b) && ua != b && da != b && ub != a &&
                         db != a))) {
            const uint16_t first = dgx_scale_mean16(4u * ra), mixed = dgx_scale_mean16(2u * (ra + rb)), last = dgx_scale_mean16(4u * rb);
            r0[0] = first, r1[0] = first, r2[0] = first;
            r0[1] = mixed, r1[1] = mixed, r2[1] = mixed;
            r0[2] = last, r1[2] = last, r2[2] = last;
            l0 = b, l1 = d, a = e0, c = e1;
            continue;
        }
        dgx_scale_share_t sa = {4u * ra, 2u * ra, 2u * ra, ra}, sb = {4u * rb, 2u * rb, 2u * rb, rb};
        dgx_scale_share_t sc = {4u * rc, 2u * rc, 2u * rc, rc}, sd = {4u * rd, 2u * rd, 2u * rd, rd};
        if (smooth) {
            /* a point changes only where a neighbour across the line is equal to one along it */
            const bool sfx = smooth == DGX_BUS_SMOOTH_SFX;
#define DGX_SCALE_AT(line, k) dgx_scale_get(line, bytes, i + (k))
            if (ua == l0 || ua == b || c == l0 || c == b) {
                dgx_scale_around_t n = {.A = DGX_SCALE_AT(up, -1), .B = ua, .C = ub, .D = l0, .E = a, .F = b, .G = l1, .H = c, .I = d};
                if (sfx) n.J = DGX_SCALE_AT(upper[0], 0), n.K = DGX_SCALE_AT(m0, -2), n.L = e0, n.M = da;
                share(&sa, &n, smooth, bytes, lut);
            }
            if (ub == e0 || ub == a || d == e0 || d == a) {
                dgx_scale_around_t n = {.A = DGX_SCALE_AT(up, 2), .B = ub, .C = ua, .D = e0, .E = b, .F = a, .G = e1, .H = d, .I = c};
                if (sfx) n.J = DGX_SCALE_AT(upper[0], 1), n.K = DGX_SCALE_AT(m0, 3), n.L = l0, n.M = db;
                share(&sb, &n, smooth, bytes, lut);
            }
            if (da == l1 || da == d || a == l1 || a == d) {
                dgx_scale_around_t n = {.A = DGX_SCALE_AT(down, -1), .B = da, .C = db, .D = l1, .E = c, .F = d, .G = l0, .H = a, .I = b};
                if (sfx) n.J = DGX_SCALE_AT(lower[4], 0), n.K = DGX_SCALE_AT(m1, -2), n.L = e1, n.M = ua;
                share(&sc, &n, smooth, bytes, lut);
            }
            if (db == e1 || db == c || b == e1 || b == c) {
                dgx_scale_around_t n = {.A = DGX_SCALE_AT(down, 2), .B = db, .C = da, .D = e1, .E = d, .F = c, .G = e0, .H = b, .I = a};
                if (sfx) n.J = DGX_SCALE_AT(lower[4], 1), n.K = DGX_SCALE_AT(m1, 3), n.L = l1, n.M = ub;
                share(&sd, &n, smooth, bytes, lut);
            }
#undef DGX_SCALE_AT
        }
        r0[0] = dgx_scale_mean16(sa.corner), r0[1] = dgx_scale_mean16(sa.along + sb.along), r0[2] = dgx_scale_mean16(sb.corner);
        r1[0] = dgx_scale_mean16(sa.across + sc.across), r1[1] = dgx_scale_mean16(sa.middle + sb.middle + sc.middle + sd.middle);
        r1[2] = dgx_scale_mean16(sb.across + sd.across);
        r2[0] = dgx_scale_mean16(sc.corner), r2[1] = dgx_scale_mean16(sc.along + sd.along), r2[2] = dgx_scale_mean16(sd.corner);
        l0 = b, l1 = d, a = e0, c = e1;
    }
}

/* the same with holes, and at any depth: every point by its four */
static void dgx_scale_3_2_values(dgx_scale_3_2_t *s, const void *const upper[5], const void *const lower[5], size_t bytes)
{
    for (uint32_t b = 0; b < s->blocks; ++b) {
        uint32_t points[36];
        dgx_scale_3_2_points(points, upper, lower, bytes, s->lines.smooth, 2 * (s->first + (int32_t)b) - s->lines.base[0]);
        for (uint32_t k = 0; k < 9; ++k) {
            const uint32_t *p = points + k / 3u * 12u + k % 3u * 2u;
            uint32_t        mixed[4], n = 0;
            for (uint32_t q = 0; q < 4; ++q) {
                const uint32_t value = p[(q >> 1) * 6u + (q & 1u)];
                if (!s->holes || value) mixed[n++] = s->lut ? s->lut[value] : value;
            }
            s->row[k / 3u][3u * b + k % 3u] = n < 2 ? 0u : dgx_scale_mean(s->bits, mixed, n);
            if (s->holes) s->put[k / 3u][3u * b + k % 3u] = n >= 2;
        }
    }
}

/* points of a kept line for so many blocks: two a block, four neighbours before them and two after */
static inline uint32_t dgx_scale_3_2_kept(uint32_t blocks)
{
    return 2u * blocks + 6u;
}

size_t dgx_scale_3_2_scratch(uint32_t count, size_t bytes, bool holes)
{
    const uint32_t blocks = (count + 4u) / 3u;
    return 3u * 3u * blocks * sizeof(uint32_t) + 8u * dgx_scale_words(dgx_scale_3_2_kept(blocks) * bytes) + (holes ? 3u * 3u * blocks : 0u);
}

void dgx_scale_3_2_begin(dgx_scale_3_2_t *s, const dgx_bus_indexed_t *picture, const dgx_scale_source_t *source, const uint16_t *lut, uint8_t bits,
                         bool holes, uint8_t smooth, bool along_y, int32_t from, uint32_t count, uint8_t *scratch)
{
    dgx_scale_lines_t *lines = &s->lines;
    const size_t       bytes = picture ? 1u : 4u;
    memset(s, 0, sizeof(*s));
    s->lut    = lut;
    s->bits   = bits;
    s->holes  = holes;
    s->first  = dgx_scale_div(from, 3);
    s->skip   = (uint32_t)(from - 3 * s->first);
    s->blocks = (s->skip + count + 2u) / 3u;
    s->made_from = INT32_MIN;
    s->wire      = bits == 16 && !holes;
    if (picture) lines->picture = picture;
    else lines->source = *source;
    lines->width   = picture ? picture->width : (uint32_t)source->screen->width;
    lines->height  = picture ? picture->height : (uint32_t)source->screen->height;
    lines->scale   = 3;
    lines->smooth  = smooth;
    lines->block   = 3;
    lines->along_y = along_y;
    lines->from    = from;
    lines->count   = count;
    lines->base[0] = 2 * s->first - 4; /* two are looked at; four keep the first point of the lines aligned for a word */
    lines->len[0]  = dgx_scale_3_2_kept(s->blocks);
    for (int j = 0; j < 3; ++j, scratch += 3u * s->blocks * sizeof(uint32_t)) s->row[j] = (uint32_t *)(void *)scratch;
    for (int j = 0; j < 8; ++j, scratch += dgx_scale_words(lines->len[0] * bytes)) {
        lines->tag[0][j]  = INT32_MIN;
        lines->line[0][j] = scratch;
    }
    for (int j = 0; holes && j < 3; ++j, scratch += 3u * s->blocks) s->put[j] = scratch;
}

const void *dgx_scale_3_2_line(dgx_scale_3_2_t *s, int32_t at, const uint8_t **put)
{
    const int32_t b = dgx_scale_div(at, 3), j = at - 3 * b;
    if (b != s->made_from) {
        /* the lines 2 b and 2 b + 1 of the picture with two before and after them, in six of the eight slots */
        const uint8_t smooth = s->lines.smooth;
        const size_t  bytes  = s->lines.picture ? 1u : 4u;
        const void   *upper[5], *lower[5];
        s->made_from = b;
        dgx_scale_around0(&s->lines, bytes, smooth == DGX_BUS_SMOOTH_SFX, 2 * b, upper);
        dgx_scale_around0(&s->lines, bytes, smooth == DGX_BUS_SMOOTH_SFX, 2 * b + 1, lower);
        if (!s->wire) dgx_scale_3_2_values(s, upper, lower, bytes);
        else if (bytes == 1 && smooth == DGX_BUS_SMOOTH) dgx_scale_3_2_colors(s, upper, lower, 1, DGX_BUS_SMOOTH, s->lut, dgx_scale_3_2_share);
        else dgx_scale_3_2_colors(s, upper, lower, bytes, smooth, s->lut, dgx_scale_3_2_share_apart); /* one loop for the rest: less code */
    }
    *put = s->holes ? s->put[j] + s->skip : NULL;
    return s->wire ? (const void *)((const uint16_t *)s->row[j] + s->skip) : (const void *)(s->row[j] + s->skip);
}

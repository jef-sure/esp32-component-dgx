/*
 * test_tcl_mem.c
 *
 *  Memory of the Tcl interpreter: the counters and the limit, the common
 *  heap, small pieces cut from pages, and the allocator of a block of fixed
 *  size, held against a simple model over long random runs.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_tcl_priv.h"
#include "asan_cap.h"

/* a small generator of its own, so that a failure repeats */
static uint64_t rng_state = 0x2545f4914f6cdd1dull;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 16);
}

/* the bytes a piece of this size takes in a block */
static size_t rounded(size_t size)
{
    size_t r = (size + 7) & ~(size_t)7;
    return r < 16 ? 16 : r;
}

static size_t block_free(const dgx_tcl_block_t *b, size_t *largest)
{
    size_t free_bytes = 0, most = 0;
    CHECK(dgxt_block_check(b, &free_bytes, &most));
    if (largest) *largest = most;
    return free_bytes;
}

/* pieces larger than those cut from pages, which count by their size */
static void test_heap(void)
{
    dgxt_mem_t m = DGX_TCL_MEMORY_HEAP(1000);
    void      *a = dgxt_alloc(&m, 600);
    CHECK(a && m.used == 600 && m.peak == 600);
    CHECK(((uintptr_t)a & (sizeof(void *) - 1)) == 0);
    CHECK(dgxt_alloc(&m, 401) == NULL); /* 1001 bytes would pass the limit */
    CHECK(m.used == 600);
    void *b = dgxt_alloc(&m, 400);
    CHECK(b && m.used == 1000 && m.peak == 1000);
    CHECK(dgxt_alloc(&m, 1) == NULL);
    memset(a, 1, 600);
    memset(b, 2, 400);
    dgxt_free(&m, a, 600);
    CHECK(m.used == 400 && m.peak == 1000);
    a = dgxt_alloc(&m, 500);
    CHECK(a && m.used == 900 && m.peak == 1000);
    /* a limit lowered below what is held lets nothing more be taken */
    m.limit = 500;
    CHECK(dgxt_alloc(&m, 1) == NULL && dgxt_alloc(&m, 100) == NULL);
    dgxt_free(&m, a, 500);
    dgxt_free(&m, b, 400);
    CHECK(m.used == 0 && m.peak == 1000);

    /* no limit */
    dgxt_mem_t u   = DGX_TCL_MEMORY_HEAP(0);
    void      *big = dgxt_alloc(&u, 1 << 20);
    CHECK(big && u.used == 1 << 20);
    dgxt_free(&u, big, 1 << 20);
    CHECK(u.used == 0 && u.peak == 1 << 20);
}

static uint64_t block_space[4096 / 8 + 1];

static void test_block_init(void)
{
    uint8_t *raw = (uint8_t *)block_space;
    CHECK(dgx_tcl_block_init(raw, 16) == NULL);
    CHECK(dgx_tcl_block_init(raw, sizeof(dgx_tcl_block_t *)) == NULL);
    /* any alignment of the memory given */
    for (int skew = 0; skew < 8; skew++) {
        dgx_tcl_block_t *b = dgx_tcl_block_init(raw + skew, 4096);
        CHECK(b != NULL);
        if (!b) continue;
        size_t largest, cap = block_free(b, &largest);
        CHECK(cap == largest && cap > 4096 - 300 && cap % 8 == 0);
        /* the whole of it in one piece, and not a byte more */
        CHECK(dgx_tcl_block_alloc(b, cap + 1) == NULL);
        uint8_t *p = dgx_tcl_block_alloc(b, cap);
        CHECK(p && ((uintptr_t)p & 7) == 0 && p >= raw + skew && p + cap <= raw + skew + 4096);
        CHECK(block_free(b, NULL) == 0);
        CHECK(dgx_tcl_block_alloc(b, 1) == NULL);
        dgx_tcl_block_free(b, p, cap);
        CHECK(block_free(b, &largest) == cap && largest == cap);
    }
    /* the smallest block that holds a piece */
    size_t small = 0;
    for (size_t size = 16; size < 400 && !small; size++)
        if (dgx_tcl_block_init(raw, size)) small = size;
    CHECK(small > 0);
    dgx_tcl_block_t *b = dgx_tcl_block_init(raw, small);
    CHECK(b && block_free(b, NULL) == 16);
}

static void test_block_joins(void)
{
    dgx_tcl_block_t *b = dgx_tcl_block_init(block_space, sizeof block_space);
    size_t           largest, cap = block_free(b, NULL);

    /* pieces are cut from the front of the free space, one after another */
    uint8_t *a = dgx_tcl_block_alloc(b, 16), *c = dgx_tcl_block_alloc(b, 10), *d = dgx_tcl_block_alloc(b, 1), *e = dgx_tcl_block_alloc(b, 16);
    CHECK(c == a + 16 && d == c + 16 && e == d + 16);
    CHECK(block_free(b, &largest) == cap - 64 && largest == cap - 64);

    /* joined with the free piece on the right, then on the left, then on both sides */
    dgx_tcl_block_free(b, c, 10);
    CHECK(block_free(b, NULL) == cap - 48);
    dgx_tcl_block_free(b, d, 1);
    CHECK(block_free(b, &largest) == cap - 32 && largest == cap - 64);
    CHECK(dgx_tcl_block_alloc(b, 32) == c); /* the two are one piece of 32 */
    dgx_tcl_block_free(b, c, 32);
    dgx_tcl_block_free(b, a, 16);
    CHECK(block_free(b, &largest) == cap - 16 && largest == cap - 64);
    dgx_tcl_block_free(b, e, 16);
    CHECK(block_free(b, &largest) == cap && largest == cap);

    /* a free piece of 8 bytes, in no list, joins when a neighbour comes back */
    uint8_t *x = dgx_tcl_block_alloc(b, 24), *y = dgx_tcl_block_alloc(b, 16);
    CHECK(y == x + 24);
    dgx_tcl_block_free(b, x, 24);
    uint8_t *z = dgx_tcl_block_alloc(b, 16); /* from the piece of 24: 8 bytes are left */
    CHECK(z == x);
    CHECK(block_free(b, NULL) == cap - 32);
    dgx_tcl_block_free(b, z, 16);
    CHECK(dgx_tcl_block_alloc(b, 24) == x); /* the piece of 24 again */
    dgx_tcl_block_free(b, x, 24);
    dgx_tcl_block_free(b, y, 16);
    CHECK(block_free(b, &largest) == cap && largest == cap);

    /* the same piece of 8 bytes on the left of a piece given back */
    x          = dgx_tcl_block_alloc(b, 16);
    y          = dgx_tcl_block_alloc(b, 8);
    z          = dgx_tcl_block_alloc(b, 24);
    uint8_t *w = dgx_tcl_block_alloc(b, 16);
    CHECK(y == x + 16 && z == y + 16 && w == z + 24);
    dgx_tcl_block_free(b, z, 24);
    uint8_t *v = dgx_tcl_block_alloc(b, 16);
    CHECK(v == z);
    /* x, y, v, 8 free bytes, w */
    dgx_tcl_block_free(b, w, 16); /* joins the 8 bytes on its left and the rest on its right */
    CHECK(block_free(b, &largest) == cap - 48 && largest == cap - 48);
    dgx_tcl_block_free(b, y, 8);
    dgx_tcl_block_free(b, v, 16); /* joins y on its left and everything on its right */
    CHECK(block_free(b, &largest) == cap - 16 && largest == cap - 16);
    dgx_tcl_block_free(b, x, 16);
    CHECK(block_free(b, &largest) == cap && largest == cap);

    /* a piece of each size, given back in another order */
    uint8_t *pieces[64];
    for (int i = 0; i < 64; i++)
        pieces[i] = dgx_tcl_block_alloc(b, (size_t)i + 1);
    for (int i = 0; i < 64; i += 2)
        dgx_tcl_block_free(b, pieces[i], (size_t)i + 1);
    block_free(b, NULL);
    for (int i = 63; i > 0; i -= 2)
        dgx_tcl_block_free(b, pieces[i], (size_t)i + 1);
    CHECK(block_free(b, &largest) == cap && largest == cap);
}

typedef struct
{
    uint8_t *p;
    size_t   size;
    uint8_t  fill;
} piece_t;

#define LIVE_MAX 400

static size_t random_size(void)
{
    uint32_t r = rng() % 100;
    if (r < 70) return 1 + rng() % 64;
    if (r < 95) return 65 + rng() % 448;
    return 513 + rng() % 3584;
}

static bool piece_intact(const piece_t *pc)
{
    for (size_t i = 0; i < pc->size; i++)
        if (pc->p[i] != pc->fill) return false;
    return true;
}

/*
 * Random takes and gives back against a model that knows each piece in use:
 * every piece is aligned and inside the block, holds what was written into
 * it, the free bytes are what the model leaves, a piece that cannot be had
 * is larger than the largest free one, and at the end the block is one
 * free piece again.
 */
static void test_block_random(size_t block_size, int ops)
{
    static uint64_t  space[(1 << 17) / 8];
    uint8_t         *raw = (uint8_t *)space + 3;
    dgx_tcl_block_t *b   = dgx_tcl_block_init(raw, block_size);
    static piece_t   live[LIVE_MAX];
    size_t           n = 0, held = 0, cap = block_free(b, NULL), fails = 0;
    for (int op = 0; op < ops; op++) {
        if (n == 0 || (n < LIVE_MAX && rng() % 100 < 52)) {
            size_t   size = random_size();
            uint8_t *p    = dgx_tcl_block_alloc(b, size);
            if (!p) {
                size_t largest;
                block_free(b, &largest);
                CHECK(largest < rounded(size));
                fails++;
                continue;
            }
            CHECK(((uintptr_t)p & 7) == 0 && p >= raw && p + size <= raw + block_size);
            live[n] = (piece_t){p, size, (uint8_t)rng()};
            memset(p, live[n].fill, size);
            held += rounded(size);
            n++;
        } else {
            size_t i = rng() % n;
            CHECK(piece_intact(&live[i]));
            dgx_tcl_block_free(b, live[i].p, live[i].size);
            held -= rounded(live[i].size);
            live[i] = live[--n];
        }
        if (op < 2000 || op % 97 == 0) CHECK(block_free(b, NULL) == cap - held);
    }
    CHECK(fails > 0); /* the block was full now and then */
    while (n) {
        CHECK(piece_intact(&live[n - 1]));
        dgx_tcl_block_free(b, live[n - 1].p, live[n - 1].size);
        n--;
    }
    size_t largest;
    CHECK(block_free(b, &largest) == cap && largest == cap);
}

/* the counters through a block: the bytes asked for, not the rounded ones */
static void test_block_counters(void)
{
    dgx_tcl_block_t *b   = dgx_tcl_block_init(block_space, sizeof block_space);
    size_t           cap = block_free(b, NULL);
    dgxt_mem_t       m   = DGX_TCL_MEMORY_BLOCK(b, 0);
    void            *p = dgxt_alloc(&m, 65), *q = dgxt_alloc(&m, 100);
    CHECK(p && q && m.used == 165 && m.peak == 165);
    dgxt_free(&m, p, 65);
    CHECK(m.used == 100 && m.peak == 165);
    dgxt_free(&m, q, 100);
    CHECK(m.used == 0 && block_free(b, NULL) == cap);
    /* a limit below what the block has */
    m.limit = 100;
    CHECK(dgxt_alloc(&m, 101) == NULL);
    p = dgxt_alloc(&m, 100);
    CHECK(p != NULL);
    dgxt_free(&m, p, 100);
    CHECK(m.used == 0 && block_free(b, NULL) == cap);
}

/* ---- Small pieces in pages ---------------------------------------------- */

#if DGXT_PAGES

#define PAGE  ((size_t)DGXT_PAGE_SIZE)
#define FIRST ((size_t)DGXT_FIRST_SIZE)
#define PAIR  (2 * PAGE)

/* the functions of a program, which count what they hold and may refuse */
typedef struct
{
    size_t live, bytes, firsts, pairs, calls;
    size_t refuse; /* a size they refuse, 0 for none */
    bool   once;   /* they refuse it once only */
    bool   none;   /* they refuse every size */
} program_t;

static void *program_alloc(void *arg, size_t size)
{
    program_t *g = arg;
    g->calls++;
    if (g->none || size == g->refuse) {
        if (g->once) g->refuse = 0;
        return NULL;
    }
    void *p = malloc(size);
    if (p) {
        g->live++;
        g->bytes += size;
        g->firsts += size == FIRST;
        g->pairs += size == PAIR;
    }
    return p;
}

static void program_free(void *arg, void *ptr, size_t size)
{
    program_t *g = arg;
    g->calls++;
    g->live--;
    g->bytes -= size;
    g->firsts -= size == FIRST;
    g->pairs -= size == PAIR;
    free(ptr);
}

static size_t class_size(unsigned c)
{
    return 16 + 8 * (size_t)c;
}

/* the slots of a page, and of the first page of a class */
static size_t class_slots(unsigned c)
{
    return DGXT_PAGE_ROOM / class_size(c);
}

static size_t first_slots(unsigned c)
{
    return DGXT_FIRST_ROOM / class_size(c);
}

/* the class of a piece of 1 to 64 bytes: the first that holds it */
static unsigned class_by_size(size_t size)
{
    unsigned c = 0;
    while (class_size(c) < size)
        c++;
    return c;
}

static dgxt_pages_info_t pages_of(const dgxt_mem_t *m)
{
    dgxt_pages_info_t info;
    CHECK(dgxt_pages_check(m, &info));
    return info;
}

static bool filled(const uint8_t *p, size_t n, uint8_t fill)
{
    for (size_t i = 0; i < n; i++)
        if (p[i] != fill) return false;
    return true;
}

/*
 * The classes and their bounds: a piece of 1 to 16 bytes is of the first,
 * of 17 to 24 of the second, and so on to 64; one of 65 bytes is taken on
 * its own. The first page of each class is a small one of its own, its
 * pieces one after another, the first at a multiple of 8.
 */
static void test_pages_classes(void)
{
    program_t  g = {0};
    dgxt_mem_t m = {.alloc = program_alloc, .free = program_free, .arg = &g};
    uint8_t   *lo[DGXT_CLASSES], *hi[DGXT_CLASSES];
    for (unsigned c = 0; c < DGXT_CLASSES; c++) {
        size_t small = c ? class_size(c) - 7 : 1, size = class_size(c);
        lo[c] = dgxt_alloc(&m, small);
        hi[c] = dgxt_alloc(&m, size);
        CHECK(lo[c] && hi[c] == lo[c] + size && ((uintptr_t)lo[c] & 7) == 0);
        dgxt_pages_info_t info = pages_of(&m);
        CHECK(info.pages == c + 1 && info.pieces[c] == 2 && !info.spare && info.bytes == (c + 1) * FIRST);
        CHECK(m.used == (c + 1) * FIRST && m.peak == m.used && g.firsts == c + 1 && !g.pairs);
        memset(lo[c], (int)c, small);
        memset(hi[c], (int)c + 100, size);
    }
    /* above the classes: a piece of its own, counted by its size */
    uint8_t *big = dgxt_alloc(&m, DGXT_PIECE_MAX + 1);
    CHECK(big && m.used == DGXT_CLASSES * FIRST + DGXT_PIECE_MAX + 1 && pages_of(&m).pages == DGXT_CLASSES);
    dgxt_free(&m, big, DGXT_PIECE_MAX + 1);
    CHECK(m.used == DGXT_CLASSES * FIRST && m.peak == m.used + DGXT_PIECE_MAX + 1);
    for (unsigned c = 0; c < DGXT_CLASSES; c++) {
        size_t small = c ? class_size(c) - 7 : 1, size = class_size(c);
        CHECK(filled(lo[c], small, (uint8_t)c) && filled(hi[c], size, (uint8_t)(c + 100)));
        dgxt_free(&m, hi[c], size);
        dgxt_free(&m, lo[c], small);
        CHECK(pages_of(&m).pieces[c] == 0);
    }
    /* the last page that held a piece takes what is kept and the table with it */
    CHECK(m.used == 0 && m.pages == NULL && g.live == 0);
}

/*
 * A class fills its first page, then takes a pair of pages, one of which
 * waits empty, counted with the pair, for the next page wanted, of the same
 * class or another. A pair goes back when both its pages are empty, a first
 * page when it is; one of them is kept, out of the counters, and is the
 * next taken.
 */
static void test_pages_fill(void)
{
    for (unsigned c = 0; c < DGXT_CLASSES; c++) {
        program_t  g    = {0};
        dgxt_mem_t m    = {.alloc = program_alloc, .free = program_free, .arg = &g};
        size_t     size = class_size(c), nfirst = first_slots(c), npage = class_slots(c);
        uint8_t   *p[2 * 32 + 16];
        size_t     n = 0;
        for (; n < nfirst; n++) {
            p[n] = dgxt_alloc(&m, size);
            CHECK(p[n] == p[0] + n * size);
        }
        CHECK(pages_of(&m).pages == 1 && m.used == FIRST && g.firsts == 1);
        /* the next piece: a pair, both pages counted */
        p[n++]                 = dgxt_alloc(&m, size);
        dgxt_pages_info_t info = pages_of(&m);
        CHECK(info.pages == 2 && m.used == FIRST + PAIR && g.pairs == 1 && info.bytes == FIRST + PAIR);
        for (; n < nfirst + npage; n++)
            p[n] = dgxt_alloc(&m, size);
        CHECK(p[n - 1] == p[nfirst] + (npage - 1) * size);
        /* the other page of the pair: no more memory */
        p[n++] = dgxt_alloc(&m, size);
        CHECK(p[n - 1] == p[nfirst] + PAGE && pages_of(&m).pages == 3 && m.used == FIRST + PAIR && g.calls == 3);
        /* a piece of another class: a first page of its own */
        unsigned other = (c + 1) % DGXT_CLASSES;
        uint8_t *q     = dgxt_alloc(&m, class_size(other));
        CHECK(q && pages_of(&m).pages == 4 && m.used == 2 * FIRST + PAIR && g.firsts == 2);
        /* the second page of the pair empties: it waits, still counted */
        uint8_t *last = p[--n];
        dgxt_free(&m, last, size);
        CHECK(pages_of(&m).pages == 3 && m.used == 2 * FIRST + PAIR && !pages_of(&m).spare);
        /* ... and is the next page wanted, of any class */
        dgxt_free(&m, q, class_size(other));
        CHECK(pages_of(&m).spare && m.used == FIRST + PAIR && g.firsts == 2);
        uint8_t *r = dgxt_alloc(&m, class_size(other));
        CHECK(r == last && pages_of(&m).spare && m.used == FIRST + PAIR);
        dgxt_free(&m, r, class_size(other));
        /* the first page of the pair empties: both are, and it goes back, as one is kept */
        for (size_t i = nfirst; i < nfirst + npage; i++)
            dgxt_free(&m, p[i], size);
        info = pages_of(&m);
        CHECK(info.pages == 1 && info.spare && m.used == FIRST && !g.pairs && g.firsts == 2);
        for (size_t i = 0; i < nfirst; i++)
            dgxt_free(&m, p[i], size);
        CHECK(m.used == 0 && m.pages == NULL && g.live == 0);
    }
}

/* a piece taken and freed over and over takes nothing from the program while the memory holds a page */
static void test_pages_kept(void)
{
    program_t  g    = {0};
    dgxt_mem_t m    = {.alloc = program_alloc, .free = program_free, .arg = &g};
    void      *hold = dgxt_alloc(&m, 16);
    for (unsigned c = 0; c < DGXT_CLASSES; c++) {
        void *p = dgxt_alloc(&m, class_size(c)); /* the first piece of 16 bytes goes with the one held */
        dgxt_free(&m, p, class_size(c));
    }
    CHECK(m.peak == 2 * FIRST && m.used == FIRST);
    size_t calls = g.calls;
    for (int i = 0; i < 10000; i++) {
        size_t size = (size_t)(i % 64) + 1;
        void  *p    = dgxt_alloc(&m, size);
        CHECK(p != NULL);
        dgxt_free(&m, p, size);
    }
    CHECK(g.calls == calls && m.used == FIRST);
    dgxt_free(&m, hold, 16);
    CHECK(m.used == 0 && m.pages == NULL && g.live == 0);
}

/*
 * The limit counts a first page or a pair whole when it is taken, the one
 * kept as well. A piece for which that would pass the limit is taken on
 * its own, by its size, when that size is within it; a piece with a free
 * slot in a page takes nothing more, even past a limit lowered below what
 * is held.
 */
static void test_pages_limit(void)
{
    program_t  g     = {0};
    dgxt_mem_t m     = {.alloc = program_alloc, .free = program_free, .arg = &g, .limit = FIRST + 100};
    size_t     slots = first_slots(0);
    uint8_t   *p[32];
    for (size_t i = 0; i < slots; i++)
        p[i] = dgxt_alloc(&m, 10);
    CHECK(p[slots - 1] == p[0] + (slots - 1) * 16 && m.used == FIRST);
    uint8_t *own = dgxt_alloc(&m, 10);
    CHECK(own && m.used == FIRST + 10 && pages_of(&m).pages == 1 && !g.pairs);
    uint8_t *own64 = dgxt_alloc(&m, 64); /* a first page of its class would pass the limit too */
    CHECK(own64 && m.used == FIRST + 74 && pages_of(&m).pages == 1);
    CHECK(dgxt_alloc(&m, 27) == NULL && m.used == FIRST + 74);
    memset(own, 1, 10);
    memset(own64, 2, 64);
    /* found in no page: given back by their size */
    dgxt_free(&m, own, 10);
    dgxt_free(&m, own64, 64);
    CHECK(m.used == FIRST && pages_of(&m).pieces[0] == slots);
    /* a free slot takes nothing, even past the limit */
    dgxt_free(&m, p[3], 10);
    m.limit = 1;
    p[3]    = dgxt_alloc(&m, 16);
    CHECK(p[3] == p[0] + 3 * 16 && m.used == FIRST);
    CHECK(dgxt_alloc(&m, 16) == NULL && dgxt_alloc(&m, 1000) == NULL);
    /* what is kept counts when it is taken again */
    m.limit         = 2 * FIRST;
    uint8_t *second = dgxt_alloc(&m, 40);
    CHECK(second && m.used == 2 * FIRST);
    dgxt_free(&m, second, 40);
    CHECK(pages_of(&m).spare && m.used == FIRST && g.firsts == 2);
    m.limit        = FIRST + 50;
    uint8_t *third = dgxt_alloc(&m, 40);
    CHECK(third && m.used == FIRST + 40 && pages_of(&m).pages == 1 && pages_of(&m).spare);
    dgxt_free(&m, third, 40);
    for (size_t i = 0; i < slots; i++)
        dgxt_free(&m, p[i], 16);
    CHECK(m.used == 0 && m.pages == NULL && g.live == 0);
}

/*
 * The program has no memory for a page: the pieces are taken on their own,
 * and those freed later, with pages about, are still found in none. What is
 * kept goes back before the program is found to have no memory.
 */
static void test_pages_refused(void)
{
    program_t  g = {.refuse = FIRST};
    dgxt_mem_t m = {.alloc = program_alloc, .free = program_free, .arg = &g};
    uint8_t   *own[DGXT_CLASSES];
    for (unsigned c = 0; c < DGXT_CLASSES; c++) {
        own[c] = dgxt_alloc(&m, class_size(c));
        CHECK(own[c] && m.pages == NULL && g.live == c + 1);
    }
    CHECK(m.used == 16 + 24 + 32 + 40 + 48 + 56 + 64);
    g.refuse = 0;
    uint8_t *in[DGXT_CLASSES];
    for (unsigned c = 0; c < DGXT_CLASSES; c++)
        in[c] = dgxt_alloc(&m, class_size(c));
    CHECK(pages_of(&m).pages == DGXT_CLASSES);
    for (unsigned c = 0; c < DGXT_CLASSES; c++)
        dgxt_free(&m, own[c], class_size(c));
    CHECK(m.used == DGXT_CLASSES * FIRST && g.live == DGXT_CLASSES + 1);
    dgxt_free(&m, in[2], class_size(2));
    CHECK(pages_of(&m).spare && g.firsts == DGXT_CLASSES);
    /* the program refuses once: what is kept goes back, and the piece is had */
    g.refuse  = 1000;
    g.once    = true;
    void *big = dgxt_alloc(&m, 1000);
    CHECK(big && !pages_of(&m).spare && g.firsts == DGXT_CLASSES - 1);
    dgxt_free(&m, big, 1000);
    /* no memory at all */
    g.none = true;
    CHECK(dgxt_alloc(&m, class_size(2)) == NULL && dgxt_alloc(&m, 100) == NULL);
    g.none = false;
    for (unsigned c = 0; c < DGXT_CLASSES; c++)
        if (c != 2) dgxt_free(&m, in[c], class_size(c));
    CHECK(m.used == 0 && m.pages == NULL && g.live == 0);
}

/* the table of pages grows with them, and is made smaller again as they go back */
static void test_pages_table(void)
{
    program_t  g = {0};
    dgxt_mem_t m = {.alloc = program_alloc, .free = program_free, .arg = &g};
    enum
    {
        N = 900
    };
    static uint8_t *p[N];
    for (int i = 0; i < N; i++)
        p[i] = dgxt_alloc(&m, 64);
    /* a first page, then pairs */
    size_t pairs = (N - first_slots(6) + 2 * class_slots(6) - 1) / (2 * class_slots(6));
    CHECK(pages_of(&m).pages == 1 + 2 * pairs && g.firsts == 1 && g.pairs == pairs && g.live == 1 + pairs + 1);
    size_t table = g.bytes - FIRST - pairs * PAIR;
    CHECK(table >= (1 + 2 * pairs) * sizeof(void *));
    /* every second piece but the last ones, then the others: freed from pages that are not the heads */
    for (int i = 0; i < N - 12; i += 2)
        dgxt_free(&m, p[i], 64);
    CHECK(pages_of(&m).pieces[6] == N / 2 + 6);
    for (int i = 1; i < N - 12; i += 2)
        dgxt_free(&m, p[i], 64);
    /* the pages and pairs of the last ones, which hold them still */
    size_t held_pages = 0, held_pairs = 0, last_page = SIZE_MAX, last_pair = SIZE_MAX;
    for (size_t i = N - 12; i < N; i++) {
        size_t k = (i - first_slots(6)) / class_slots(6);
        held_pages += k != last_page;
        held_pairs += k / 2 != last_pair;
        last_page = k, last_pair = k / 2;
    }
    dgxt_pages_info_t info = pages_of(&m);
    CHECK(info.pieces[6] == 12 && info.spare && info.pages == held_pages && m.used == held_pairs * PAIR);
    /* the first page, which emptied first, is the one kept */
    CHECK(g.pairs == held_pairs && g.firsts == 1 && g.bytes - FIRST - g.pairs * PAIR < table);
    for (int i = N - 12; i < N; i++)
        dgxt_free(&m, p[i], 64);
    CHECK(m.used == 0 && m.pages == NULL && g.live == 0);
}

typedef struct
{
    uint8_t *p;
    size_t   size;
    uint8_t  fill;
} held_t;

/*
 * Random takes and gives back over memory of each kind, most of them small
 * pieces, held for a long or a short time: every piece keeps what was
 * written into it, the pages hold what the model holds by class, the
 * counters are the pages and the larger pieces, and at the end everything
 * is back.
 */
static void test_pages_random(dgxt_mem_t *m, dgx_tcl_block_t *block, int ops)
{
    enum
    {
        HELD = 600
    };
    static held_t held[HELD];
    size_t        n = 0, by_class[DGXT_CLASSES] = {0}, larger = 0, most = 0;
    for (int op = 0; op < ops; op++) {
        /* the number held drifts up and down, so pages fill, empty and come again */
        bool take = n == 0 || (n < HELD && rng() % 1000 < (op / 20000 % 2 ? 400u : 600u));
        if (take) {
            uint32_t r    = rng() % 100;
            size_t   size = r < 85 ? 1 + rng() % DGXT_PIECE_MAX : 65 + rng() % 300;
            uint8_t *p    = dgxt_alloc(m, size);
            CHECK(p != NULL);
            if (!p) continue;
            held[n] = (held_t){p, size, (uint8_t)rng()};
            memset(p, held[n].fill, size);
            if (size <= DGXT_PIECE_MAX) by_class[class_by_size(size)]++;
            else larger += size;
            n++;
        } else {
            size_t i = rng() % n;
            /* most often the newest, as values come and go */
            if (rng() % 2) i = n - 1 - rng() % (n < 8 ? n : 8);
            CHECK(filled(held[i].p, held[i].size, held[i].fill));
            dgxt_free(m, held[i].p, held[i].size);
            if (held[i].size <= DGXT_PIECE_MAX) by_class[class_by_size(held[i].size)]--;
            else larger -= held[i].size;
            held[i] = held[--n];
        }
        if (m->used > most) most = m->used;
        if (op < 3000 || op % 61 == 0) {
            dgxt_pages_info_t info = pages_of(m);
            CHECK(m->used == info.bytes + larger && m->peak == most);
            for (unsigned c = 0; c < DGXT_CLASSES; c++)
                CHECK(info.pieces[c] == by_class[c]);
        }
    }
    while (n) {
        n--;
        CHECK(filled(held[n].p, held[n].size, held[n].fill));
        dgxt_free(m, held[n].p, held[n].size);
    }
    CHECK(m->used == 0 && m->pages == NULL);
    if (block) {
        size_t largest, free_bytes = block_free(block, &largest);
        CHECK(free_bytes == largest);
    }
}

static void test_pages_kinds(void)
{
    dgxt_mem_t heap = DGX_TCL_MEMORY_HEAP(0);
    test_pages_random(&heap, NULL, 200000);
    static uint64_t  space[(1 << 18) / 8];
    dgx_tcl_block_t *b     = dgx_tcl_block_init(space, sizeof space);
    dgxt_mem_t       fixed = DGX_TCL_MEMORY_BLOCK(b, 0);
    test_pages_random(&fixed, b, 200000);
    program_t  g    = {0};
    dgxt_mem_t mine = {.alloc = program_alloc, .free = program_free, .arg = &g};
    test_pages_random(&mine, NULL, 200000);
    CHECK(g.live == 0);
}

#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>

/* under the sanitizer, the bytes past a piece, a piece freed and the header of a page are poisoned */
static void test_pages_poison(void)
{
    dgxt_mem_t m = DGX_TCL_MEMORY_HEAP(0);
    uint8_t   *a = dgxt_alloc(&m, 20), *b = dgxt_alloc(&m, 24);
    CHECK(b == a + 24);
    CHECK(!__asan_region_is_poisoned(a, 20) && __asan_address_is_poisoned(a + 20) && __asan_address_is_poisoned(a + 23));
    CHECK(!__asan_region_is_poisoned(b, 24) && __asan_address_is_poisoned(b + 24) && __asan_address_is_poisoned(a - 1));
    dgxt_free(&m, a, 20);
    CHECK(__asan_address_is_poisoned(a) && !__asan_region_is_poisoned(b, 24));
    uint8_t *c = dgxt_alloc(&m, 17);
    CHECK(c == a && !__asan_region_is_poisoned(c, 17) && __asan_address_is_poisoned(c + 17));
    dgxt_free(&m, c, 17);
    dgxt_free(&m, b, 24);
    CHECK(m.used == 0);
}
#endif

#endif

int main(void)
{
    test_heap();
    test_block_init();
    test_block_joins();
    test_block_counters();
    test_block_random(4096, 100000);
    test_block_random(1 << 17, 300000);
#if DGXT_PAGES
    test_pages_classes();
    test_pages_fill();
    test_pages_kept();
    test_pages_limit();
    test_pages_refused();
    test_pages_table();
    test_pages_kinds();
#if defined(__SANITIZE_ADDRESS__)
    test_pages_poison();
#endif
#endif
    CHECK_DONE();
}

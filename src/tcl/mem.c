/*
 * mem.c
 *
 *  Memory of the Tcl interpreter: every allocation counted and held to the
 *  limit, small pieces cut from pages, and the two ready-made allocators,
 *  the common heap and a block of fixed size with free lists by size.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <string.h>

#include "dgx_tcl_priv.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#else
#include <stdlib.h>
#endif

#if defined(__SANITIZE_ADDRESS__)
#define DGXT_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define DGXT_ASAN 1
#endif
#endif

#if DGXT_ASAN
#include <sanitizer/asan_interface.h>
/* a page is poisoned but for its pieces in use, and only the code here reads its header */
#define NO_ASAN        __attribute__((no_sanitize_address))
#define POISON(p, n)   __asan_poison_memory_region((p), (n))
#define UNPOISON(p, n) __asan_unpoison_memory_region((p), (n))
#else
#define NO_ASAN
#define POISON(p, n)   ((void)(p), (void)(n))
#define UNPOISON(p, n) ((void)(p), (void)(n))
#endif

/* takes size bytes from the program within the limit and counts them; NULL when there are none */
static void *take(dgxt_mem_t *m, size_t size);

#if DGXT_PAGES

/*
 * Small pieces. Each class of pieces, 16 to 64 bytes in steps of 8, has
 * pages of its own. A page is a header and room for slots, and a map in the
 * header has a bit for each slot, set while it is free, so the lowest free
 * slot is one count of trailing zeros away. A piece has no header: its
 * size, given back when it is freed, tells its class, and the page it lies
 * in is found by its address. The map is the idea of
 * https://github.com/jef-sure/micro-allocator, here over pages that come
 * and go as they are needed.
 *
 * The first page of a class is a small one, taken from the program on its
 * own, so that a class with a few pieces holds little. The others are taken
 * two at a time, as one piece, which goes back when both are empty: fewer
 * and larger pieces of the program cut the common heap into fewer holes.
 * The empty page of a pair that holds pieces waits in a list for the next
 * page wanted, of any class.
 *
 * The pages of a class with a free slot are in a list, whose head gives the
 * next piece; a full page is in no list, and goes to the head when a piece
 * of it is freed. The pages are in a table by address, where the page of a
 * piece is found by a binary search when it is not the head of its class,
 * which it most often is.
 *
 * What is taken from the program, a first page or a pair, counts whole in
 * the counters and against the limit while a page of it holds a piece.
 * When one empties, it is kept for the next one wanted, unless one is kept
 * already: a piece taken and freed over and over then takes nothing from
 * the program each time. The table and what is kept are the allocator's
 * own, not counted, and go back with the last that holds a piece. A piece
 * that finds no page, because a page would pass the limit or the program
 * has none, is taken on its own.
 */

typedef struct dgxt_page
{
    struct dgxt_page *next, *prev; /* in the list of its class, or of the empty pages of pairs */
    uint32_t          free;        /* bit i set while slot i is free */
    uint8_t           cls;         /* EMPTY while it waits in the list of empty pages */
    uint8_t           first;       /* the small first page of a class, on its own */
    uint8_t           at;          /* 0 or 1: its place in its pair */
    uint8_t           busy;        /* in the first page of a pair: the pages of the pair that hold a piece */
} dgxt_page_t;

_Static_assert(sizeof(dgxt_page_t) + DGXT_PAGE_ROOM == DGXT_PAGE_SIZE, "a page is its header and its slots");
_Static_assert(sizeof(dgxt_page_t) + DGXT_FIRST_ROOM == DGXT_FIRST_SIZE, "a first page is its header and its slots");
_Static_assert(sizeof(dgxt_page_t) % 8 == 0, "slots of 8 bytes and more start at a multiple of 8");
_Static_assert(DGXT_PAGE_ROOM / 16 <= 32 && DGXT_FIRST_ROOM >= 64 && DGXT_FIRST_ROOM < DGXT_PAGE_ROOM,
               "the slots of a page fit the bits of its map, and a first page holds a piece of each class");

#define PAGE       DGXT_PAGE_SIZE
#define FIRST      DGXT_FIRST_SIZE
#define PAIR       (2 * PAGE)
#define EMPTY      0xffu
#define FIRST_ROOM 8u

typedef struct
{
    dgxt_page_t *head[DGXT_CLASSES];   /* the pages of each class with a free slot */
    dgxt_page_t *idle;                 /* the empty pages of pairs that hold pieces */
    dgxt_page_t *kept;                 /* an empty first page, or the first page of an empty pair, or NULL: in order[], in no list */
    uint16_t     npages[DGXT_CLASSES]; /* the pages of each class */
    uint32_t     units;                /* the first pages and the pairs that hold a piece */
    uint32_t     count;                /* pages in order[], those kept among them */
    uint32_t     room;                 /* pages order[] has room for */
    dgxt_page_t *order[];              /* the pages, by address */
} dgxt_pages_t;

/* the size of the pieces of a class, the slots of its page, and 65536 / size rounded up, which divides by a multiplication */
typedef struct
{
    uint8_t  size;
    uint8_t  slots;
    uint16_t inverse;
} piece_class_t;

#define CLASS(size, room)   {size, (room) / (size), (65536u + (size) - 1) / (size)}
#define PIECE_CLASSES(room) {CLASS(16, room), CLASS(24, room), CLASS(32, room), CLASS(40, room), CLASS(48, room), CLASS(56, room), CLASS(64, room)}
/* [0] in a page, [1] in a first page */
static const piece_class_t classes[2][DGXT_CLASSES] = {PIECE_CLASSES(DGXT_PAGE_ROOM), PIECE_CLASSES(DGXT_FIRST_ROOM)};

/* 1 to 16 bytes: 0; 17 to 24: 1; ... 57 to 64: 6 */
static inline unsigned piece_class(size_t size)
{
    unsigned k = (unsigned)(size - 1) >> 3;
    return k ? k - 1 : 0;
}

NO_ASAN static inline uint32_t all_free(const dgxt_page_t *pg, unsigned c)
{
    return (1u << classes[pg->first][c].slots) - 1;
}

NO_ASAN static inline size_t page_bytes(const dgxt_page_t *pg)
{
    return pg->first ? FIRST : PAGE;
}

/* what was taken from the program, by its first page: a first page, or a pair */
NO_ASAN static inline size_t unit_bytes(const dgxt_page_t *pg)
{
    return pg->first ? FIRST : PAIR;
}

static inline size_t table_bytes(uint32_t room)
{
    return sizeof(dgxt_pages_t) + (size_t)room * sizeof(dgxt_page_t *);
}

static inline uint8_t *slots_of(dgxt_page_t *pg)
{
    return (uint8_t *)(pg + 1);
}

/* the second page of a pair, from its first */
static inline dgxt_page_t *second_of(dgxt_page_t *pg)
{
    return (dgxt_page_t *)((uint8_t *)pg + PAGE);
}

/* the first page of the pair of a page */
NO_ASAN static inline dgxt_page_t *pair_of(dgxt_page_t *pg)
{
    return pg->at ? (dgxt_page_t *)((uint8_t *)pg - PAGE) : pg;
}

/* the place in order[] of the first page above p */
static uint32_t place_after(const dgxt_pages_t *s, const void *p)
{
    uint32_t lo = 0, hi = s->count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if ((uintptr_t)s->order[mid] <= (uintptr_t)p) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

/* the last page at or below p, or the first page when there is none */
static dgxt_page_t *page_below(const dgxt_pages_t *s, const void *p)
{
    dgxt_page_t *const *at = s->order;
    uint32_t            n  = s->count;
    while (n > 1) {
        uint32_t half = n / 2;
        if ((uintptr_t)at[half] <= (uintptr_t)p) at += half;
        n -= half;
    }
    return *at;
}

/* whether a page holds the place p; NULL holds none */
NO_ASAN static inline bool page_has(const dgxt_page_t *pg, const void *p)
{
    return pg && (uintptr_t)p - (uintptr_t)pg < page_bytes(pg);
}

/* a page into order[], which has room for it */
DGXT_STEP static void order_insert(dgxt_pages_t *s, dgxt_page_t *pg)
{
    uint32_t i = place_after(s, pg);
    memmove(&s->order[i + 1], &s->order[i], (s->count - i) * sizeof s->order[0]);
    s->order[i] = pg;
    s->count++;
}

DGXT_STEP static void order_remove(dgxt_pages_t *s, dgxt_page_t *pg)
{
    uint32_t i = place_after(s, pg) - 1;
    memmove(&s->order[i], &s->order[i + 1], (s->count - i - 1) * sizeof s->order[0]);
    s->count--;
}

NO_ASAN static void list_push(dgxt_page_t **head, dgxt_page_t *pg)
{
    pg->prev = NULL;
    pg->next = *head;
    if (*head) (*head)->prev = pg;
    *head = pg;
}

NO_ASAN static void list_drop(dgxt_page_t **head, dgxt_page_t *pg)
{
    if (pg->prev) pg->prev->next = pg->next;
    else *head = pg->next;
    if (pg->next) pg->next->prev = pg->prev;
}

/* the lowest free slot of the head of class c */
NO_ASAN static inline void *cut(dgxt_pages_t *s, dgxt_page_t *pg, unsigned c, size_t size)
{
    uint32_t map = pg->free;
    unsigned i   = (unsigned)__builtin_ctz(map);
    map &= map - 1;
    pg->free = map;
    if (!map) {
        /* full: out of the list */
        s->head[c] = pg->next;
        if (pg->next) pg->next->prev = NULL;
    }
    uint8_t *p = slots_of(pg) + i * classes[0][c].size;
    UNPOISON(p, size);
    return p;
}

/* a first page, or a pair by its first page, back to the program */
NO_ASAN static void give(dgxt_mem_t *m, dgxt_page_t *pg)
{
    size_t bytes = unit_bytes(pg);
    UNPOISON(pg, bytes);
    m->free(m->arg, pg, bytes);
}

/* the same, out of the table first */
NO_ASAN static void unit_release(dgxt_mem_t *m, dgxt_pages_t *s, dgxt_page_t *pg)
{
    order_remove(s, pg);
    if (!pg->first) order_remove(s, second_of(pg));
    give(m, pg);
}

/* the table moved to one with room for room pages, at least its count; false when the program has no memory for it */
static bool table_resize(dgxt_mem_t *m, uint32_t room)
{
    dgxt_pages_t *s = m->pages, *t = m->alloc(m->arg, table_bytes(room));
    if (!t) return false;
    if (s) {
        memcpy(t, s, table_bytes(s->count));
        m->free(m->arg, s, table_bytes(s->room));
    } else {
        memset(t, 0, sizeof *t);
    }
    t->room  = room;
    m->pages = t;
    return true;
}

/* gives back what is kept; whether there was something */
static bool spare_release(dgxt_mem_t *m)
{
    dgxt_pages_t *s = m->pages;
    if (!s || !s->kept) return false;
    unit_release(m, s, s->kept);
    s->kept = NULL;
    return true;
}

/*
 * A page that has emptied. One of a pair waits for the other; a first page,
 * or a pair both empty, leaves the counters and is kept unless something is
 * kept already. With the last that held a piece, all goes back.
 */
DGXT_STEP NO_ASAN static __attribute__((noinline)) void page_empty(dgxt_mem_t *m, dgxt_pages_t *s, dgxt_page_t *pg)
{
    list_drop(&s->head[pg->cls], pg);
    s->npages[pg->cls]--;
    if (!pg->first) {
        dgxt_page_t *pair = pair_of(pg);
        if (--pair->busy) {
            pg->cls = EMPTY;
            list_push(&s->idle, pg);
            return;
        }
        /* both empty: the other leaves the list of empty pages */
        list_drop(&s->idle, pg->at ? pair : second_of(pair));
        pg = pair;
    }
    m->used -= unit_bytes(pg);
    if (!--s->units) {
        give(m, pg);
        if (s->kept) give(m, s->kept);
        m->pages = NULL;
        m->free(m->arg, s, table_bytes(s->room));
        return;
    }
    if (!s->kept) {
        s->kept = pg;
        return;
    }
    unit_release(m, s, pg);
    /* a table far larger than its pages is made smaller, when the program has room for the smaller one */
    if (s->room > FIRST_ROOM && s->count <= s->room / 4) table_resize(m, s->room / 2);
}

/* a page for a piece of class c: an empty page of a pair, what is kept, or a new one; NULL when there is none */
NO_ASAN static dgxt_page_t *page_new(dgxt_mem_t *m, unsigned c)
{
    dgxt_pages_t *s = m->pages;
    dgxt_page_t  *pg;
    if (s && s->idle) {
        /* counted already with its pair */
        pg = s->idle;
        list_drop(&s->idle, pg);
        pair_of(pg)->busy++;
    } else {
        bool   first   = !s || !s->npages[c];
        size_t counted = s && s->kept ? unit_bytes(s->kept) : first ? FIRST : PAIR;
        if (m->limit && (m->used >= m->limit || counted > m->limit - m->used)) return NULL;
        if (s && s->kept) {
            pg      = s->kept;
            s->kept = NULL;
        } else {
            if ((!s || s->count + 2 > s->room) && !table_resize(m, s ? s->room * 2 : FIRST_ROOM)) return NULL;
            s  = m->pages;
            pg = m->alloc(m->arg, counted);
            if (!pg) {
                if (!s->count) {
                    /* the table was made for this page */
                    m->pages = NULL;
                    m->free(m->arg, s, table_bytes(s->room));
                }
                return NULL;
            }
            POISON(pg, counted);
            pg->first = first;
            pg->at    = 0;
            order_insert(s, pg);
            if (!first) {
                second_of(pg)->first = 0;
                second_of(pg)->at    = 1;
                order_insert(s, second_of(pg));
            }
        }
        if (!pg->first) {
            /* the other page of the pair waits */
            second_of(pg)->cls = EMPTY;
            list_push(&s->idle, second_of(pg));
            pg->busy = 1;
        }
        s->units++;
        m->used += counted;
        if (m->used > m->peak) m->peak = m->used;
    }
    s->npages[c]++;
    pg->cls  = (uint8_t)c;
    pg->free = all_free(pg, c);
    list_push(&s->head[c], pg);
    return pg;
}

/* a piece of class c when no page of the class has a free slot */
DGXT_STEP NO_ASAN static __attribute__((noinline)) void *piece_new(dgxt_mem_t *m, unsigned c, size_t size)
{
    dgxt_page_t *pg = page_new(m, c);
    return pg ? cut(m->pages, pg, c, size) : take(m, size);
}

DGXT_HOT DGXT_NEAR NO_ASAN void *dgxt_alloc(dgxt_mem_t *m, size_t size)
{
    if (size - 1 < DGXT_PIECE_MAX) {
        dgxt_pages_t *s = m->pages;
        unsigned      c = piece_class(size);
        if (s && s->head[c]) return cut(s, s->head[c], c, size);
        return piece_new(m, c, size);
    }
    return take(m, size);
}

DGXT_HOT DGXT_NEAR NO_ASAN void dgxt_free(dgxt_mem_t *m, void *ptr, size_t size)
{
    if (size - 1 < DGXT_PIECE_MAX) {
        dgxt_pages_t *s = m->pages;
        unsigned      c = piece_class(size);
        dgxt_page_t  *pg;
        /* most often the piece is in the head of its class */
        if (!s || (!page_has(pg = s->head[c], ptr) && !page_has(pg = page_below(s, ptr), ptr))) {
            /* taken on its own */
            m->free(m->arg, ptr, size);
            m->used -= size;
            return;
        }
        unsigned i   = (unsigned)(((uintptr_t)ptr - (uintptr_t)slots_of(pg)) * classes[0][c].inverse >> 16);
        uint32_t map = pg->free;
        POISON(ptr, classes[0][c].size);
        if (!map) list_push(&s->head[c], pg);
        map |= 1u << i;
        pg->free = map;
        if (map == all_free(pg, c)) page_empty(m, s, pg);
        return;
    }
    m->free(m->arg, ptr, size);
    m->used -= size;
}

NO_ASAN bool dgxt_pages_check(const dgxt_mem_t *m, dgxt_pages_info_t *info)
{
    dgxt_pages_info_t   got = {0};
    const dgxt_pages_t *s   = m->pages;
    if (info) *info = got;
    if (!s) return true;
    if (s->count > s->room || !s->units) return false;
    size_t listed = 0, idle = 0;
    for (unsigned c = 0; c < DGXT_CLASSES; c++) {
        const dgxt_page_t *prev = NULL;
        for (const dgxt_page_t *pg = s->head[c]; pg; pg = pg->next) {
            if (pg->prev != prev || pg->cls != c || !pg->free || ++listed > s->count) return false;
            prev = pg;
        }
    }
    const dgxt_page_t *prev = NULL;
    for (const dgxt_page_t *pg = s->idle; pg; pg = pg->next) {
        if (pg->prev != prev || pg->cls != EMPTY || pg->first || ++idle > s->count) return false;
        prev = pg;
    }
    if (s->kept && s->kept->at) return false;
    size_t with_room = 0, empty = 0, kept = 0, units = 0, npages[DGXT_CLASSES] = {0};
    for (uint32_t i = 0; i < s->count; i++) {
        const dgxt_page_t *pg = s->order[i];
        if (i && (uintptr_t)s->order[i - 1] + page_bytes(s->order[i - 1]) > (uintptr_t)pg) return false;
        /* a pair lies in two pages one after the other */
        if (pg->at > !pg->first || i < pg->at || (pg->at && s->order[i - 1] != (const dgxt_page_t *)((const uint8_t *)pg - PAGE))) return false;
        if (!pg->first && !pg->at && (i + 1 >= s->count || s->order[i + 1] != (const dgxt_page_t *)((const uint8_t *)pg + PAGE))) return false;
        if (s->kept && (pg == s->kept || (pg->at && s->order[i - 1] == s->kept))) {
            kept++;
            continue;
        }
        units += !pg->at;
        if (pg->cls == EMPTY) {
            empty++;
            got.bytes += PAGE;
            continue;
        }
        if (pg->cls >= DGXT_CLASSES || pg->free & ~all_free(pg, pg->cls) || pg->free == all_free(pg, pg->cls)) return false;
        npages[pg->cls]++;
        got.pieces[pg->cls] += classes[pg->first][pg->cls].slots - (size_t)__builtin_popcount(pg->free);
        got.pages++;
        got.bytes += page_bytes(pg);
        if (pg->free) {
            /* in the list of its class */
            const dgxt_page_t *q = s->head[pg->cls];
            while (q && q != pg)
                q = q->next;
            if (!q) return false;
            with_room++;
        }
    }
    for (unsigned c = 0; c < DGXT_CLASSES; c++)
        if (npages[c] != s->npages[c]) return false;
    if (with_room != listed || empty != idle || units != s->units || kept != (s->kept ? 2u - s->kept->first : 0u)) return false;
    got.spare = s->kept != NULL;
    if (info) *info = got;
    return true;
}

#else

DGXT_HOT DGXT_NEAR void *dgxt_alloc(dgxt_mem_t *m, size_t size)
{
    return take(m, size);
}

DGXT_HOT DGXT_NEAR void dgxt_free(dgxt_mem_t *m, void *ptr, size_t size)
{
    m->free(m->arg, ptr, size);
    m->used -= size;
}

bool dgxt_pages_check(const dgxt_mem_t *m, dgxt_pages_info_t *info)
{
    if (info) *info = (dgxt_pages_info_t){0};
    return m->pages == NULL;
}

static bool spare_release(dgxt_mem_t *m)
{
    (void)m;
    return false;
}

#endif

DGXT_STEP DGXT_NEAR_STEP static void *take(dgxt_mem_t *m, size_t size)
{
    if (m->limit && (m->used >= m->limit || size > m->limit - m->used)) return NULL;
    void *p;
    /* the empty page kept goes back before the program is found to have no memory */
    while (!(p = m->alloc(m->arg, size)))
        if (!spare_release(m)) return NULL;
    m->used += size;
    if (m->used > m->peak) m->peak = m->used;
    return p;
}

/* ---- The common heap ---------------------------------------------------- */

void *dgx_tcl_heap_alloc(void *arg, size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_malloc(size, arg ? *(const uint32_t *)arg : MALLOC_CAP_8BIT);
#else
    (void)arg;
    return malloc(size);
#endif
}

void dgx_tcl_heap_free(void *arg, void *ptr, size_t size)
{
    (void)arg;
    (void)size;
#ifdef ESP_PLATFORM
    heap_caps_free(ptr);
#else
    free(ptr);
#endif
}

/* ---- A block of fixed size ---------------------------------------------- */

/*
 * The block is divided into granules of 8 bytes, and a piece is a run of at
 * least two of them. A piece in use has no header: its size is passed back
 * when it is freed. The map has one bit per granule, set while the granule
 * is free, so a freed piece sees at once whether its neighbours are free.
 *
 * A free piece describes itself: its size in granules is in its first word
 * and in its last, and when it is two granules or longer, its second and
 * third words link it to the next and the previous piece of its list. A free
 * piece of a single granule is in no list; it stays until a neighbour is
 * freed and merged with it. Free pieces are never adjacent, since a freed
 * piece is merged with its free neighbours.
 *
 * There is a list for each size from 2 to 16 granules, then one for each
 * power of two, (16, 32], (32, 64], ..., the last one taking everything
 * above 2^20 granules. Bit c of `classes` is set while list c is not empty.
 */

#define GRANULE 8u
#define NIL     0xffffffffu
#define CLASSES 32
#define EXACT   15 /* lists of one size: 2 to 16 granules */

struct dgx_tcl_block_t
{
    uint8_t  *base;     /* granule 0 */
    uint32_t *map;      /* a bit for each granule, set when it is free */
    uint32_t  granules; /* granules in the block */
    uint32_t  classes;  /* bit c set when list c is not empty */
    uint32_t  head[CLASSES];
};

static uint32_t *word(const dgx_tcl_block_t *b, uint32_t g)
{
    return (uint32_t *)(void *)(b->base + (size_t)g * GRANULE);
}

/* the last word of the piece of n granules at g */
static uint32_t *foot(const dgx_tcl_block_t *b, uint32_t g, uint32_t n)
{
    return (uint32_t *)(void *)(b->base + (size_t)(g + n) * GRANULE - sizeof(uint32_t));
}

static bool is_free(const dgx_tcl_block_t *b, uint32_t g)
{
    return b->map[g >> 5] >> (g & 31) & 1;
}

DGXT_HOT static void mark(dgx_tcl_block_t *b, uint32_t g, uint32_t n, bool free)
{
    while (n) {
        uint32_t  bit  = g & 31;
        uint32_t  take = 32 - bit < n ? 32 - bit : n;
        uint32_t  mask = (take == 32 ? 0xffffffffu : ((1u << take) - 1)) << bit;
        uint32_t *w    = &b->map[g >> 5];
        *w             = free ? *w | mask : *w & ~mask;
        g += take;
        n -= take;
    }
}

static unsigned class_of(uint32_t n)
{
    if (n <= 16) return n - 2;
    unsigned c = EXACT + (unsigned)(31 - __builtin_clz(n - 1)) - 4;
    return c < CLASSES - 1 ? c : CLASSES - 1;
}

static void list_add(dgx_tcl_block_t *b, uint32_t g, uint32_t n)
{
    unsigned  c = class_of(n);
    uint32_t *w = word(b, g);
    w[1]        = b->head[c];
    w[2]        = NIL;
    if (b->head[c] != NIL) word(b, b->head[c])[2] = g;
    b->head[c] = g;
    b->classes |= 1u << c;
}

DGXT_HOT static void list_remove(dgx_tcl_block_t *b, uint32_t g, uint32_t n)
{
    unsigned  c    = class_of(n);
    uint32_t *w    = word(b, g);
    uint32_t  next = w[1], prev = w[2];
    if (prev != NIL) word(b, prev)[1] = next;
    else b->head[c] = next;
    if (next != NIL) word(b, next)[2] = prev;
    if (b->head[c] == NIL) b->classes &= ~(1u << c);
}

/* writes the description of the free piece of n granules at g, whose granules are marked free already */
DGXT_HOT static void put_free(dgx_tcl_block_t *b, uint32_t g, uint32_t n)
{
    word(b, g)[0]  = n;
    *foot(b, g, n) = n;
    if (n >= 2) list_add(b, g, n);
}

/* where granule 0 lies, for n granules whose map starts at map */
static uintptr_t granule_base(uintptr_t map, size_t n)
{
    return (map + (n + 31) / 32 * sizeof(uint32_t) + GRANULE - 1) & ~(uintptr_t)(GRANULE - 1);
}

dgx_tcl_block_t *dgx_tcl_block_init(void *memory, size_t size)
{
    uintptr_t start = (uintptr_t)memory, end = start + size;
    uintptr_t at = (start + GRANULE - 1) & ~(uintptr_t)(GRANULE - 1);
    if (end < start || end < at || end - at < sizeof(dgx_tcl_block_t)) return NULL;
    at += sizeof(dgx_tcl_block_t);
    /* each granule takes 8 bytes and a bit of the map; the granules start at a multiple of 8 */
    size_t room = end - at, n = room / 65 * 8 + room % 65 * 8 / 65;
    if (n > NIL - 1) n = NIL - 1;
    for (; n >= 2; n--)
        if (granule_base(at, n) <= end && (end - granule_base(at, n)) / GRANULE >= n) break;
    if (n < 2) return NULL;
    dgx_tcl_block_t *b = (dgx_tcl_block_t *)(at - sizeof(dgx_tcl_block_t));
    b->map             = (uint32_t *)at;
    b->base            = (uint8_t *)granule_base(at, n);
    b->granules        = (uint32_t)n;
    b->classes         = 0;
    for (int c = 0; c < CLASSES; c++)
        b->head[c] = NIL;
    memset(b->map, 0, (n + 31) / 32 * sizeof(uint32_t));
    mark(b, 0, b->granules, true);
    put_free(b, 0, b->granules);
    return b;
}

static uint32_t granules_of(size_t size)
{
    size_t n = size / GRANULE + (size % GRANULE != 0);
    return n < 2 ? 2 : n > NIL ? NIL : (uint32_t)n;
}

DGXT_HOT void *dgx_tcl_block_alloc(void *block, size_t size)
{
    dgx_tcl_block_t *b = block;
    uint32_t         n = granules_of(size);
    if (n > b->granules) return NULL;
    unsigned c = class_of(n);
    uint32_t g = NIL;
    if (b->classes >> c & 1) {
        if (c < EXACT) g = b->head[c];
        else
            for (uint32_t p = b->head[c]; p != NIL && g == NIL; p = word(b, p)[1])
                if (word(b, p)[0] >= n) g = p;
    }
    if (g == NIL) {
        /* any piece of a larger list is large enough */
        uint32_t larger = c + 1 < CLASSES ? b->classes >> (c + 1) << (c + 1) : 0;
        if (!larger) return NULL;
        g = b->head[__builtin_ctz(larger)];
    }
    uint32_t have = word(b, g)[0];
    list_remove(b, g, have);
    if (have > n) put_free(b, g + n, have - n);
    mark(b, g, n, false);
    return word(b, g);
}

DGXT_HOT void dgx_tcl_block_free(void *block, void *ptr, size_t size)
{
    dgx_tcl_block_t *b = block;
    uint32_t         g = (uint32_t)(((uint8_t *)ptr - b->base) / GRANULE), n = granules_of(size);
    uint32_t         start = g, total = n;
    if (g > 0 && is_free(b, g - 1)) {
        uint32_t left = *foot(b, 0, g); /* the last word before the piece */
        start -= left;
        total += left;
        if (left >= 2) list_remove(b, start, left);
    }
    if (g + n < b->granules && is_free(b, g + n)) {
        uint32_t right = word(b, g + n)[0];
        if (right >= 2) list_remove(b, g + n, right);
        total += right;
    }
    mark(b, g, n, true);
    put_free(b, start, total);
}

bool dgxt_block_check(const dgx_tcl_block_t *b, size_t *free_bytes, size_t *largest)
{
    size_t   free_total = 0, most = 0;
    uint32_t listed = 0;
    for (uint32_t g = 0; g < b->granules;) {
        if (!is_free(b, g)) {
            g++;
            continue;
        }
        uint32_t run = 0;
        while (g + run < b->granules && is_free(b, g + run))
            run++;
        /* a run of free granules is one free piece */
        if (word(b, g)[0] != run || *foot(b, g, run) != run) return false;
        if (run >= 2) listed++;
        free_total += (size_t)run * GRANULE;
        if ((size_t)run * GRANULE > most) most = (size_t)run * GRANULE;
        g += run;
    }
    uint32_t in_lists = 0;
    for (unsigned c = 0; c < CLASSES; c++) {
        if ((b->head[c] != NIL) != (b->classes >> c & 1)) return false;
        uint32_t prev = NIL;
        for (uint32_t p = b->head[c]; p != NIL; p = word(b, p)[1]) {
            if (p >= b->granules || !is_free(b, p) || (p > 0 && is_free(b, p - 1))) return false;
            uint32_t n = word(b, p)[0];
            if (n < 2 || class_of(n) != c || word(b, p)[2] != prev) return false;
            if (++in_lists > listed) return false;
            prev = p;
        }
    }
    if (in_lists != listed) return false;
    if (free_bytes) *free_bytes = free_total;
    if (largest) *largest = most;
    return true;
}

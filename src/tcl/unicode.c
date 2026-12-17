/*
 * unicode.c
 *
 *  What the string commands of the Tcl interpreter need to know about a
 *  character: its upper, lower and title case, and whether it is a letter,
 *  an upper or lower case letter, a decimal digit or white space. The
 *  tables, unicode_tab.h, cover the Latin, Greek, Cyrillic and Armenian
 *  letters, Latin Extended Additional and full-width Latin, which have
 *  case, and the letters of a few large scripts, which have none; any other
 *  character has no case and is no letter.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "dgx_tcl_priv.h"

/* the characters lo, lo + step, ... up to hi are shifted by delta */
typedef struct
{
    uint16_t lo, hi;
    uint8_t  step;
    int16_t  delta;
} uc_map_t;

/* the characters lo, lo + step, ... up to hi */
typedef struct
{
    uint16_t lo, hi;
    uint8_t  step;
} uc_set_t;

#include "unicode_tab.h"

#define COUNT(table) (sizeof(table) / sizeof((table)[0]))

/* the entry of a table of runs sorted by lo that holds cp, or NULL */
static const uc_map_t *map_find(const uc_map_t *table, size_t count, uint32_t cp)
{
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (cp < table[mid].lo) hi = mid;
        else if (cp > table[mid].hi) lo = mid + 1;
        else return (cp - table[mid].lo) % table[mid].step ? NULL : &table[mid];
    }
    return NULL;
}

static bool set_has(const uc_set_t *table, size_t count, uint32_t cp)
{
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (cp < table[mid].lo) hi = mid;
        else if (cp > table[mid].hi) lo = mid + 1;
        else return (cp - table[mid].lo) % table[mid].step == 0;
    }
    return false;
}

uint32_t dgxt_uc_lower(uint32_t cp)
{
    const uc_map_t *e = cp < 0x10000 ? map_find(uc_lower, COUNT(uc_lower), cp) : NULL;
    return e ? cp + (uint32_t)(int32_t)e->delta : cp;
}

uint32_t dgxt_uc_upper(uint32_t cp)
{
    const uc_map_t *e = cp < 0x10000 ? map_find(uc_upper, COUNT(uc_upper), cp) : NULL;
    return e ? cp + (uint32_t)(int32_t)e->delta : cp;
}

uint32_t dgxt_uc_title(uint32_t cp)
{
    const uc_map_t *e = cp < 0x10000 ? map_find(uc_title, COUNT(uc_title), cp) : NULL;
    return e ? cp + (uint32_t)(int32_t)e->delta : dgxt_uc_upper(cp);
}

bool dgxt_uc_space(uint32_t cp)
{
    return (cp >= 9 && cp <= 13) || cp == 32 || cp == 0x85 || cp == 0xa0 || cp == 0x1680 || cp == 0x180e || (cp >= 0x2000 && cp <= 0x200b) ||
           cp == 0x2028 || cp == 0x2029 || cp == 0x202f || cp == 0x205f || cp == 0x2060 || cp == 0x3000 || cp == 0xfeff;
}

bool dgxt_uc_digit(uint32_t cp)
{
    if (cp >= 0x10000) return false;
    for (size_t i = 0; i < COUNT(uc_digit); i++)
        if (cp >= uc_digit[i] && cp < uc_digit[i] + 10u) return true;
    return false;
}

bool dgxt_uc_is(dgxt_uc_class_t cls, uint32_t cp)
{
    if (cp >= 0x10000) return false;
    switch (cls) {
    case DGXT_UC_ALPHA:
        return set_has(uc_alpha, COUNT(uc_alpha), cp);
    case DGXT_UC_UPPER:
        return set_has(uc_upper_set, COUNT(uc_upper_set), cp);
    case DGXT_UC_LOWER:
        return set_has(uc_lower_set, COUNT(uc_lower_set), cp);
    case DGXT_UC_DIGIT:
        return dgxt_uc_digit(cp);
    case DGXT_UC_SPACE:
        return dgxt_uc_space(cp);
    }
    return false;
}

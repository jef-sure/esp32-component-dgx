/*
 * test_tcl_num.c
 *
 *  Numbers and text of the Tcl interpreter: integers and floats read and
 *  written, truth values, integer arithmetic, UTF-8 and backslash
 *  sequences. Floats are held against the C library, whose strtof() and
 *  printf() are exact on this system.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "dgx_tcl_priv.h"
#include "asan_cap.h"

static uint32_t bits_of(float f)
{
    uint32_t b;
    memcpy(&b, &f, sizeof b);
    return b;
}

static float float_of(uint32_t b)
{
    float f;
    memcpy(&f, &b, sizeof f);
    return f;
}

/* a small generator of its own, so that a failure repeats */
static uint64_t rng_state = 0x9e3779b97f4a7c15ull;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 16);
}

static dgxt_num_t parse(const char *s)
{
    dgxt_num_t n;
    dgxt_num_parse(s, strlen(s), &n);
    return n;
}

static void test_integers(void)
{
    static const struct
    {
        const char *text;
        int32_t     value;
    } ints[] = {
        {"0",                              0         },
        {"42",                             42        },
        {"-42",                            -42       },
        {"+42",                            42        },
        {"  42\t\n",                       42        },
        {"\v\f\r7",                        7         },
        {"08",                             8         },
        {"010",                            10        },
        {"00012",                          12        },
        {"-0",                             0         },
        {"0x1F",                           31        },
        {"0X1f",                           31        },
        {"0b101",                          5         },
        {"0B101",                          5         },
        {"0o17",                           15        },
        {"0O17",                           15        },
        {"-0x10",                          -16       },
        {"-0b101",                         -5        },
        {" 0x1F",                          31        },
        {"2147483647",                     2147483647},
        {"-2147483648",                    INT32_MIN },
        {"0x7fffffff",                     2147483647},
        {"-0x80000000",                    INT32_MIN },
        {"000000000000000000002147483647", 2147483647},
    };
    for (size_t i = 0; i < sizeof ints / sizeof ints[0]; i++) {
        dgxt_num_t n = parse(ints[i].text);
        if (n.kind != DGXT_NUM_INT || n.i != ints[i].value) fprintf(stderr, "int \"%s\": kind %d value %d\n", ints[i].text, n.kind, n.i);
        CHECK(n.kind == DGXT_NUM_INT && n.i == ints[i].value);
    }
    static const char *const overflows[] = {"2147483648",  "-2147483649",          "0x80000000",
                                            "-0x80000001", "99999999999999999999", "0b100000000000000000000000000000000"};
    for (size_t i = 0; i < sizeof overflows / sizeof overflows[0]; i++)
        CHECK(parse(overflows[i]).kind == DGXT_NUM_OVERFLOW);
    static const char *const nones[] = {"",
                                        " ",
                                        "+",
                                        "-",
                                        "0x",
                                        "0b",
                                        "0b2",
                                        "0o8",
                                        "1_000",
                                        "12abc",
                                        "- 12",
                                        "1 2",
                                        "1e",
                                        "1e+",
                                        ".",
                                        "infin",
                                        "0x-1",
                                        "0d12",
                                        "--1",
                                        "0x 1F",
                                        "1e 5",
                                        "1e5x",
                                        "0x1.8p1",
                                        "\xc2\xa0"
                                        "1",
                                        "abc",
                                        "1.5.5"};
    for (size_t i = 0; i < sizeof nones / sizeof nones[0]; i++) {
        dgxt_num_t n = parse(nones[i]);
        if (n.kind != DGXT_NUM_NONE) fprintf(stderr, "not a number \"%s\": kind %d\n", nones[i], n.kind);
        CHECK(n.kind == DGXT_NUM_NONE);
    }

    /* the scan of an operand: the longest number at the start, nothing skipped */
    static const struct
    {
        const char     *text;
        unsigned        flags;
        size_t          used;
        dgxt_num_kind_t kind;
    } scans[] = {
        {"12abc",        0,             2,  DGXT_NUM_INT     },
        {"0x",           0,             1,  DGXT_NUM_INT     },
        {"0b2",          0,             1,  DGXT_NUM_INT     },
        {"1e5x",         0,             3,  DGXT_NUM_FLOAT   },
        {"1e",           0,             1,  DGXT_NUM_INT     },
        {"1e+",          0,             1,  DGXT_NUM_INT     },
        {"1.5.5",        0,             3,  DGXT_NUM_FLOAT   },
        {"-5",           0,             0,  DGXT_NUM_NONE    },
        {"-5",           DGXT_NUM_SIGN, 2,  DGXT_NUM_INT     },
        {" 5",           0,             0,  DGXT_NUM_NONE    },
        {"Info",         0,             3,  DGXT_NUM_FLOAT   },
        {"Infinity+1",   0,             8,  DGXT_NUM_FLOAT   },
        {"nan(1f)x",     0,             7,  DGXT_NUM_FLOAT   },
        {"nan(1g)",      0,             3,  DGXT_NUM_FLOAT   },
        {"2147483648+1", 0,             10, DGXT_NUM_OVERFLOW},
        {"-2147483648)", DGXT_NUM_SIGN, 11, DGXT_NUM_INT     },
        {".e1",          0,             0,  DGXT_NUM_NONE    },
        {"08.5",         0,             4,  DGXT_NUM_FLOAT   },
    };
    for (size_t i = 0; i < sizeof scans / sizeof scans[0]; i++) {
        dgxt_num_t n;
        size_t     used = dgxt_num_scan(scans[i].text, strlen(scans[i].text), scans[i].flags, &n);
        if (used != scans[i].used || n.kind != scans[i].kind) fprintf(stderr, "scan \"%s\": used %zu kind %d\n", scans[i].text, used, n.kind);
        CHECK(used == scans[i].used && n.kind == scans[i].kind);
    }
    dgxt_num_t n;
    CHECK(dgxt_num_scan("-2147483648", 11, DGXT_NUM_SIGN, &n) == 11 && n.i == INT32_MIN);
    /* the text is read to its length, not to a NUL */
    CHECK(dgxt_num_scan("123", 2, 0, &n) == 2 && n.kind == DGXT_NUM_INT && n.i == 12);
    CHECK(dgxt_num_parse("12 3", 2, &n) == DGXT_NUM_INT && n.i == 12);

    /* an operand of <<< and >>>: 32 bits without a sign */
    static const struct
    {
        const char     *text;
        dgxt_num_kind_t kind;
        int32_t         value;
    } bits[] = {
        {"0xFFFFFFFF",                           DGXT_NUM_INT,      -1       },
        {"4294967295",                           DGXT_NUM_INT,      -1       },
        {"0x80000000",                           DGXT_NUM_INT,      INT32_MIN},
        {"2147483648",                           DGXT_NUM_INT,      INT32_MIN},
        {"-2147483648",                          DGXT_NUM_INT,      INT32_MIN},
        {" 0b11111111111111111111111111111111 ", DGXT_NUM_INT,      -1       },
        {"0o37777777777",                        DGXT_NUM_INT,      -1       },
        {"12",                                   DGXT_NUM_INT,      12       },
        {"-5",                                   DGXT_NUM_INT,      -5       },
        {"4294967296",                           DGXT_NUM_OVERFLOW, 0        },
        {"0x100000000",                          DGXT_NUM_OVERFLOW, 0        },
        {"-2147483649",                          DGXT_NUM_OVERFLOW, 0        },
        {"-0xFFFFFFFF",                          DGXT_NUM_OVERFLOW, 0        },
        {"1.5",                                  DGXT_NUM_FLOAT,    0        },
    };
    for (size_t i = 0; i < sizeof bits / sizeof bits[0]; i++) {
        dgxt_num_kind_t k  = dgxt_num_parse_u32(bits[i].text, strlen(bits[i].text), &n);
        bool            ok = k == bits[i].kind && (k != DGXT_NUM_INT || n.i == bits[i].value);
        if (!ok) fprintf(stderr, "u32 \"%s\": kind %d value %d\n", bits[i].text, k, n.i);
        CHECK(ok);
    }
    /* without the flag the same texts overflow, as in an ordinary expression */
    CHECK(parse("0xFFFFFFFF").kind == DGXT_NUM_OVERFLOW && parse("4294967295").kind == DGXT_NUM_OVERFLOW);

    char                 buf[DGXT_NUM_TEXT_MAX];
    static const int32_t values[] = {0, 1, -1, 9, 10, 42, -42, 1000000, 2147483647, INT32_MIN};
    for (size_t i = 0; i < sizeof values / sizeof values[0]; i++) {
        char want[32];
        snprintf(want, sizeof want, "%d", values[i]);
        size_t len = dgxt_num_int_text(values[i], buf);
        CHECK(len == strlen(want) && !strcmp(buf, want));
    }
}

static void test_float_parsing(void)
{
    static const struct
    {
        const char *text;
        float       value;
    } floats[] = {
        {"1.",                                        1.0f    },
        {".5",                                        0.5f    },
        {"1e3",                                       1000.0f },
        {"1E+3",                                      1000.0f },
        {"1.5e-3",                                    1.5e-3f },
        {"012e1",                                     120.0f  },
        {"08.5",                                      8.5f    },
        {"+.5",                                       0.5f    },
        {"-.5e-3",                                    -0.5e-3f},
        {"1.e5",                                      1e5f    },
        {"0.0",                                       0.0f    },
        {"0e0",                                       0.0f    },
        {" 1.5 ",                                     1.5f    },
        {"3.4028235e38",                              FLT_MAX },
        {"1.1754944e-38",                             FLT_MIN },
        {"1e-45",                                     1.4e-45f},
        {"7.1e-46",                                   1.4e-45f},
        {"0.1",                                       0.1f    },
        {"100000000000000000000000000000000000000.0", 1e38f   },
    };
    for (size_t i = 0; i < sizeof floats / sizeof floats[0]; i++) {
        dgxt_num_t n = parse(floats[i].text);
        if (n.kind != DGXT_NUM_FLOAT || bits_of(n.f) != bits_of(floats[i].value))
            fprintf(stderr, "float \"%s\": kind %d value %.9g\n", floats[i].text, n.kind, n.kind == DGXT_NUM_FLOAT ? n.f : 0.0);
        CHECK(n.kind == DGXT_NUM_FLOAT && bits_of(n.f) == bits_of(floats[i].value));
    }
    /* infinities, NaN, the ends of the range */
    CHECK(parse("inf").kind == DGXT_NUM_FLOAT && parse("inf").f == INFINITY);
    CHECK(parse("INF").f == INFINITY && parse("iNf").f == INFINITY && parse("Infinity").f == INFINITY);
    CHECK(parse("-Infinity").f == -INFINITY && parse("+inf").f == INFINITY && parse(" inf ").f == INFINITY);
    CHECK(isnan(parse("nan").f) && isnan(parse("NaN").f) && isnan(parse("-nan").f) && isnan(parse("nan(12)").f));
    CHECK(isnan(parse("NaN(0)").f) && isnan(parse("nan(0123456789abc)").f) && isnan(parse("-nan(5)").f));
    CHECK(parse("nan()").kind == DGXT_NUM_NONE && parse("nan(0123456789abcd)").kind == DGXT_NUM_NONE);
    CHECK(parse("nan(1").kind == DGXT_NUM_NONE && parse("nan(g)").kind == DGXT_NUM_NONE && parse("nan(x1)").kind == DGXT_NUM_NONE);
    CHECK(parse("1e39").f == INFINITY && parse("-1e39").f == -INFINITY && parse("1e400").f == INFINITY);
    CHECK(parse("3.40282357e38").f == INFINITY && parse("3.40282356e38").f == FLT_MAX);
    CHECK(bits_of(parse("1e-46").f) == 0 && bits_of(parse("-1e-46").f) == 0x80000000u && bits_of(parse("1e-400").f) == 0);
    CHECK(bits_of(parse("7e-46").f) == 0 && bits_of(parse("-0.0").f) == 0x80000000u);
    CHECK(parse("1e99999999999999999999").f == INFINITY && parse("1e-99999999999999999999").f == 0.0f);
    /* exactly half of the smallest subnormal goes to the even neighbour, zero; anything above it, up */
    CHECK(bits_of(parse("7.00649232162408535461864791644958065640130970938257885878534141944895541342930300743319094181060791015625e-46").f) == 0);
    CHECK(bits_of(parse("7.00649232162408535461864791644958065640130970938257885878534141944895541342930300743319094181060791015626e-46").f) == 1);
    CHECK(bits_of(parse("0."
                        "0000000000000000000000000000000000000000000007006492321624085354618647916449580656401309709382578858785341419448955413429303"
                        "00743319094181060791015625000000000000000000001")
                      .f) == 1);

    /* random decimal texts, short and long, against strtof() */
    char text[256];
    int  mismatches = 0;
    for (int i = 0; i < 100000; i++) {
        int    digits = i % 10 == 0 ? 1 + rng() % 150 : 1 + rng() % 12;
        size_t len    = 0;
        if (rng() & 1) text[len++] = '-';
        int point = (int)(rng() % (unsigned)(digits + 1));
        for (int d = 0; d < digits; d++) {
            if (d == point) text[len++] = '.';
            text[len++] = (char)('0' + rng() % 10);
        }
        if (point == digits) text[len++] = '.';
        len += (size_t)snprintf(text + len, sizeof text - len, "e%d", (int)(rng() % 100) - 60);
        dgxt_num_t n;
        dgxt_num_parse(text, len, &n);
        float want = strtof(text, NULL);
        if (n.kind != DGXT_NUM_FLOAT || bits_of(n.f) != bits_of(want)) {
            if (mismatches++ < 10) fprintf(stderr, "\"%s\": %a, strtof gives %a\n", text, n.f, want);
        }
    }
    CHECK(mismatches == 0);

    /* the midpoints between neighbouring floats, written out exactly, and a hair off them on each side */
    mismatches = 0;
    for (int i = 0; i < 20000; i++) {
        uint32_t b   = rng() % 0x7f7fffffu;
        double   mid = ((double)float_of(b) + (double)float_of(b + 1)) / 2;
        int      len = snprintf(text, sizeof text, "%.120e", mid);
        char    *e   = strchr(text, 'e');
        int      end = (int)(e - text); /* the last digit is text[end - 1] */
        for (int side = -1; side <= 1; side++) {
            char probe[256];
            if (side == 0) {
                memcpy(probe, text, (size_t)len + 1);
            } else if (side > 0) {
                /* one more digit, a 1, after the exact digits */
                snprintf(probe, sizeof probe, "%.*s1%s", end, text, e);
            } else {
                /* the exact digits less one unit far below them: ...999 */
                snprintf(probe, sizeof probe, "%.*s", end, text);
                int k = end - 1;
                while (probe[k] == '0')
                    probe[k--] = '9';
                if (probe[k] == '.') continue;
                probe[k]--;
                strcat(probe, "9999");
                strcat(probe, e);
            }
            dgxt_num_t n;
            dgxt_num_parse(probe, strlen(probe), &n);
            float want = strtof(probe, NULL);
            if (bits_of(n.f) != bits_of(want) && mismatches++ < 10) fprintf(stderr, "\"%s\": %a, strtof gives %a\n", probe, n.f, want);
        }
    }
    CHECK(mismatches == 0);
}

/*
 * The digits of a text of a float without sign, point, exponent and the
 * zeros at either end, and the power of ten of the first of them.
 */
static void digits_of(const char *text, char *digits, int *exp10)
{
    int  nd = 0, point = -1, lead = 0, seen = 0;
    long e = 0;
    for (const char *p = text; *p; p++) {
        if (*p == '-' || *p == '+') continue;
        if (*p == '.') {
            point = seen;
            continue;
        }
        if (*p == 'e' || *p == 'E') {
            e = strtol(p + 1, NULL, 10);
            break;
        }
        if (!nd && *p == '0') {
            lead++;
            seen++;
            continue;
        }
        digits[nd++] = *p;
        seen++;
    }
    if (point < 0) point = seen;
    while (nd > 1 && digits[nd - 1] == '0')
        nd--;
    digits[nd] = '\0';
    *exp10     = point - lead - 1 + (int)e;
}

/* whether text, with digits changed by delta in the last place, reads as v; writes the changed text */
static int candidate_reads_back(const char *digits, int exp10, int delta, float v, char *out)
{
    char d[64];
    int  nd = (int)strlen(digits);
    strcpy(d, digits);
    int k = nd - 1;
    if (delta > 0) {
        while (k >= 0 && d[k] == '9')
            d[k--] = '0';
        if (k < 0) return 0;
        d[k]++;
    } else if (delta < 0) {
        while (k >= 0 && d[k] == '0')
            d[k--] = '9';
        if (k < 0 || (k == 0 && d[0] == '1' && nd > 1)) return 0;
        d[k]--;
    }
    sprintf(out, "%c.%se%d", d[0], d + 1, exp10);
    return strtof(out, NULL) == v;
}

static int shortest_mismatches;

/* the text of v reads back as v, has the fewest digits that do, and of those is the nearest */
static void check_shortest(float v)
{
    char text[DGXT_NUM_TEXT_MAX], cand[96], digits[64], want[96];
    dgxt_num_float_text(v, text);
    dgxt_num_t n;
    if (dgxt_num_parse(text, strlen(text), &n) != DGXT_NUM_FLOAT || bits_of(n.f) != bits_of(v) || strtof(text, NULL) != v) {
        if (shortest_mismatches++ < 10) fprintf(stderr, "%a gives \"%s\", which does not read back\n", v, text);
        return;
    }
    int exp10;
    digits_of(text, digits, &exp10);
    int nd = (int)strlen(digits);
    /* no text of one digit less reads back: the nearest ones of nd - 1 digits */
    if (nd > 1) {
        snprintf(want, sizeof want, "%.*e", nd - 2, (double)fabsf(v));
        char d2[64];
        int  e2;
        digits_of(want, d2, &e2);
        while ((int)strlen(d2) < nd - 1)
            strcat(d2, "0");
        for (int delta = -1; delta <= 1; delta++)
            if (candidate_reads_back(d2, e2, delta, fabsf(v), cand)) {
                if (shortest_mismatches++ < 10) fprintf(stderr, "%a gives \"%s\", but \"%s\" is shorter\n", v, text, cand);
                return;
            }
    }
    /* the neighbours of as many digits that read back are no nearer */
    long double dist = fabsl(strtold(text, NULL) - (long double)v);
    for (int delta = -1; delta <= 1; delta += 2)
        if (candidate_reads_back(digits, exp10, delta, fabsf(v), cand)) {
            long double d = fabsl(strtold(cand, NULL) - (long double)fabsf(v));
            if (d < dist && shortest_mismatches++ < 10) fprintf(stderr, "%a gives \"%s\", but \"%s\" is nearer\n", v, text, cand);
        }
}

static void test_float_text(void)
{
    static const struct
    {
        float       value;
        const char *text;
    } texts[] = {
        {1.0f,                "1.0"                },
        {-1.0f,               "-1.0"               },
        {100.0f,              "100.0"              },
        {1e5f,                "100000.0"           },
        {1.5e3f,              "1500.0"             },
        {0.5f,                "0.5"                },
        {0.1f,                "0.1"                },
        {0.3f,                "0.3"                },
        {0.1f + 0.2f,         "0.3"                },
        {1.0f / 3.0f,         "0.33333334"         },
        {0.0001f,             "0.0001"             },
        {0.00012f,            "0.00012"            },
        {0.00001f,            "1e-5"               },
        {1.5e-5f,             "1.5e-5"             },
        {1e15f,               "1000000000000000.0" },
        {1e16f,               "10000000000000000.0"},
        {1e17f,               "1e+17"              },
        {1.5e17f,             "1.5e+17"            },
        {123456789.0f,        "123456790.0"        },
        {16777216.0f,         "16777216.0"         },
        {FLT_MAX,             "3.4028235e+38"      },
        {FLT_MIN,             "1.1754944e-38"      },
        {1.4e-45f,            "1e-45"              },
        {-0.0f,               "-0.0"               },
        {0.0f,                "0.0"                },
        {INFINITY,            "Inf"                },
        {-INFINITY,           "-Inf"               },
        {NAN,                 "NaN"                },
        {9.5367431640625e-7f, "9.536743e-7"        },
        {1.25f,               "1.25"               },
    };
    char buf[DGXT_NUM_TEXT_MAX];
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        size_t len = dgxt_num_float_text(texts[i].value, buf);
        if (strcmp(buf, texts[i].text)) fprintf(stderr, "%a: \"%s\", should be \"%s\"\n", texts[i].value, buf, texts[i].text);
        CHECK(!strcmp(buf, texts[i].text) && len == strlen(buf));
    }

    /* every power of two, the ends of each binade, the subnormals at the bottom, random ones */
    for (uint32_t e = 0; e < 255; e++) {
        check_shortest(float_of(e << 23));
        check_shortest(float_of(e << 23 | 1));
        check_shortest(float_of(e << 23 | 0x7fffff));
        check_shortest(float_of(e << 23 | 0x400000));
    }
    for (uint32_t b = 1; b < 5000; b++)
        check_shortest(float_of(b));
    for (int i = 0; i < 200000; i++) {
        uint32_t b = rng() & 0x7fffffffu;
        if ((b & 0x7f800000u) == 0x7f800000u) continue;
        check_shortest(float_of(b));
        if (i % 4 == 0) check_shortest(-float_of(b));
    }
    /* every float from 1 to 2 that is a whole number of 1/4096, and around 0.1 */
    for (uint32_t b = bits_of(1.0f); b <= bits_of(2.0f); b += 2048)
        check_shortest(float_of(b));
    for (uint32_t b = bits_of(0.1f) - 3000; b < bits_of(0.1f) + 3000; b++)
        check_shortest(float_of(b));
    CHECK(shortest_mismatches == 0);
}

static void test_booleans(void)
{
    static const struct
    {
        const char *text;
        dgxt_bool_t value;
    } bools[] = {
        {"true",        DGXT_BOOL_TRUE    },
        {"TRUE",        DGXT_BOOL_TRUE    },
        {"TrUe",        DGXT_BOOL_TRUE    },
        {"t",           DGXT_BOOL_TRUE    },
        {"tr",          DGXT_BOOL_TRUE    },
        {"false",       DGXT_BOOL_FALSE   },
        {"f",           DGXT_BOOL_FALSE   },
        {"fals",        DGXT_BOOL_FALSE   },
        {"yes",         DGXT_BOOL_TRUE    },
        {"y",           DGXT_BOOL_TRUE    },
        {"no",          DGXT_BOOL_FALSE   },
        {"n",           DGXT_BOOL_FALSE   },
        {"on",          DGXT_BOOL_TRUE    },
        {"off",         DGXT_BOOL_FALSE   },
        {"of",          DGXT_BOOL_FALSE   },
        {"OFF",         DGXT_BOOL_FALSE   },
        {"o",           DGXT_BOOL_NONE    },
        {"",            DGXT_BOOL_NONE    },
        {" true",       DGXT_BOOL_NONE    },
        {"true ",       DGXT_BOOL_NONE    },
        {"truex",       DGXT_BOOL_NONE    },
        {"abc",         DGXT_BOOL_NONE    },
        {"1",           DGXT_BOOL_TRUE    },
        {"0",           DGXT_BOOL_FALSE   },
        {" 1 ",         DGXT_BOOL_TRUE    },
        {"2",           DGXT_BOOL_TRUE    },
        {"-1",          DGXT_BOOL_TRUE    },
        {"1.5",         DGXT_BOOL_TRUE    },
        {"0.0",         DGXT_BOOL_FALSE   },
        {"0x0",         DGXT_BOOL_FALSE   },
        {"0x10",        DGXT_BOOL_TRUE    },
        {"nan",         DGXT_BOOL_NAN     },
        {"Inf",         DGXT_BOOL_TRUE    },
        {"-0.0",        DGXT_BOOL_FALSE   },
        {"99999999999", DGXT_BOOL_OVERFLOW},
    };
    for (size_t i = 0; i < sizeof bools / sizeof bools[0]; i++) {
        dgxt_bool_t b = dgxt_num_bool(bools[i].text, strlen(bools[i].text));
        if (b != bools[i].value) fprintf(stderr, "boolean \"%s\": %d, should be %d\n", bools[i].text, b, bools[i].value);
        CHECK(b == bools[i].value);
    }
}

static void test_arithmetic(void)
{
    typedef dgxt_num_status_t (*op_t)(int32_t, int32_t, int32_t *);
    static const struct
    {
        op_t              op;
        const char       *name;
        int32_t           a, b;
        dgxt_num_status_t status;
        int32_t           r;
    } ops[] = {
        {dgxt_int_add,  "+",   2147483647,  1,          DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_add,  "+",   -2147483647, -1,         DGXT_NUM_OK,           INT32_MIN  },
        {dgxt_int_add,  "+",   2,           3,          DGXT_NUM_OK,           5          },
        {dgxt_int_sub,  "-",   INT32_MIN,   1,          DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_sub,  "-",   0,           INT32_MIN,  DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_sub,  "-",   -1,          INT32_MIN,  DGXT_NUM_OK,           2147483647 },
        {dgxt_int_mul,  "*",   65536,       32768,      DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_mul,  "*",   -65536,      32768,      DGXT_NUM_OK,           INT32_MIN  },
        {dgxt_int_mul,  "*",   INT32_MIN,   -1,         DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_div,  "/",   -7,          2,          DGXT_NUM_OK,           -4         },
        {dgxt_int_div,  "/",   7,           -2,         DGXT_NUM_OK,           -4         },
        {dgxt_int_div,  "/",   -7,          -2,         DGXT_NUM_OK,           3          },
        {dgxt_int_div,  "/",   7,           2,          DGXT_NUM_OK,           3          },
        {dgxt_int_div,  "/",   -8,          2,          DGXT_NUM_OK,           -4         },
        {dgxt_int_div,  "/",   1,           0,          DGXT_NUM_ERR_DIVZERO,  0          },
        {dgxt_int_div,  "/",   INT32_MIN,   -1,         DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_div,  "/",   INT32_MIN,   1,          DGXT_NUM_OK,           INT32_MIN  },
        {dgxt_int_mod,  "%",   -7,          2,          DGXT_NUM_OK,           1          },
        {dgxt_int_mod,  "%",   7,           -2,         DGXT_NUM_OK,           -1         },
        {dgxt_int_mod,  "%",   -7,          -2,         DGXT_NUM_OK,           -1         },
        {dgxt_int_mod,  "%",   7,           2,          DGXT_NUM_OK,           1          },
        {dgxt_int_mod,  "%",   -8,          2,          DGXT_NUM_OK,           0          },
        {dgxt_int_mod,  "%",   INT32_MIN,   -1,         DGXT_NUM_OK,           0          },
        {dgxt_int_mod,  "%",   1,           0,          DGXT_NUM_ERR_DIVZERO,  0          },
        {dgxt_int_pow,  "**",  2,           10,         DGXT_NUM_OK,           1024       },
        {dgxt_int_pow,  "**",  2,           30,         DGXT_NUM_OK,           1073741824 },
        {dgxt_int_pow,  "**",  2,           31,         DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_pow,  "**",  -2,          31,         DGXT_NUM_OK,           INT32_MIN  },
        {dgxt_int_pow,  "**",  3,           19,         DGXT_NUM_OK,           1162261467 },
        {dgxt_int_pow,  "**",  3,           20,         DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_pow,  "**",  -3,          19,         DGXT_NUM_OK,           -1162261467},
        {dgxt_int_pow,  "**",  46341,       2,          DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_pow,  "**",  46340,       2,          DGXT_NUM_OK,           2147395600 },
        {dgxt_int_pow,  "**",  2,           -1,         DGXT_NUM_OK,           0          },
        {dgxt_int_pow,  "**",  1,           -5,         DGXT_NUM_OK,           1          },
        {dgxt_int_pow,  "**",  -1,          -3,         DGXT_NUM_OK,           -1         },
        {dgxt_int_pow,  "**",  -1,          -2,         DGXT_NUM_OK,           1          },
        {dgxt_int_pow,  "**",  0,           -1,         DGXT_NUM_ERR_ZEROPOW,  0          },
        {dgxt_int_pow,  "**",  0,           0,          DGXT_NUM_OK,           1          },
        {dgxt_int_pow,  "**",  7,           0,          DGXT_NUM_OK,           1          },
        {dgxt_int_pow,  "**",  1,           2147483647, DGXT_NUM_OK,           1          },
        {dgxt_int_pow,  "**",  -1,          2147483647, DGXT_NUM_OK,           -1         },
        {dgxt_int_shl,  "<<",  1,           30,         DGXT_NUM_OK,           1073741824 },
        {dgxt_int_shl,  "<<",  1,           31,         DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_shl,  "<<",  -1,          31,         DGXT_NUM_OK,           INT32_MIN  },
        {dgxt_int_shl,  "<<",  3,           32,         DGXT_NUM_ERR_OVERFLOW, 0          },
        {dgxt_int_shl,  "<<",  0,           100,        DGXT_NUM_OK,           0          },
        {dgxt_int_shl,  "<<",  1,           -1,         DGXT_NUM_ERR_NEGSHIFT, 0          },
        {dgxt_int_shr,  ">>",  -1,          64,         DGXT_NUM_OK,           -1         },
        {dgxt_int_shr,  ">>",  1,           64,         DGXT_NUM_OK,           0          },
        {dgxt_int_shr,  ">>",  -8,          1,          DGXT_NUM_OK,           -4         },
        {dgxt_int_shr,  ">>",  -7,          1,          DGXT_NUM_OK,           -4         },
        {dgxt_int_shr,  ">>",  INT32_MIN,   31,         DGXT_NUM_OK,           -1         },
        {dgxt_int_shr,  ">>",  7,           1,          DGXT_NUM_OK,           3          },
        {dgxt_int_shr,  ">>",  1,           -1,         DGXT_NUM_ERR_NEGSHIFT, 0          },
        {dgxt_bits_shl, "<<<", 1,           31,         DGXT_NUM_OK,           INT32_MIN  },
        {dgxt_bits_shl, "<<<", -1,          4,          DGXT_NUM_OK,           -16        },
        {dgxt_bits_shl, "<<<", 3,           31,         DGXT_NUM_OK,           INT32_MIN  },
        {dgxt_bits_shl, "<<<", 5,           32,         DGXT_NUM_OK,           0          },
        {dgxt_bits_shl, "<<<", 5,           0,          DGXT_NUM_OK,           5          },
        {dgxt_bits_shl, "<<<", 1,           -1,         DGXT_NUM_OK,           0          },
        {dgxt_bits_shr, ">>>", -1,          28,         DGXT_NUM_OK,           15         },
        {dgxt_bits_shr, ">>>", -1,          1,          DGXT_NUM_OK,           2147483647 },
        {dgxt_bits_shr, ">>>", INT32_MIN,   31,         DGXT_NUM_OK,           1          },
        {dgxt_bits_shr, ">>>", -8,          0,          DGXT_NUM_OK,           -8         },
        {dgxt_bits_shr, ">>>", -1,          32,         DGXT_NUM_OK,           0          },
        {dgxt_bits_shr, ">>>", 16,          2,          DGXT_NUM_OK,           4          },
        {dgxt_bits_shr, ">>>", 1,           -1,         DGXT_NUM_OK,           0          },
    };
    for (size_t i = 0; i < sizeof ops / sizeof ops[0]; i++) {
        int32_t           r  = 12345;
        dgxt_num_status_t s  = ops[i].op(ops[i].a, ops[i].b, &r);
        bool              ok = s == ops[i].status && (s == DGXT_NUM_OK ? r == ops[i].r : r == 12345);
        if (!ok) fprintf(stderr, "%d %s %d: status %d result %d\n", ops[i].a, ops[i].name, ops[i].b, s, r);
        CHECK(ok);
    }
    int32_t r = 0;
    CHECK(dgxt_int_neg(INT32_MIN, &r) == DGXT_NUM_ERR_OVERFLOW);
    CHECK(dgxt_int_neg(5, &r) == DGXT_NUM_OK && r == -5);
    CHECK(dgxt_int_abs(INT32_MIN, &r) == DGXT_NUM_ERR_OVERFLOW);
    CHECK(dgxt_int_abs(-2147483647, &r) == DGXT_NUM_OK && r == 2147483647);

    /* floor division and its remainder agree: a == (a / b) * b + a % b, for many pairs */
    for (int i = 0; i < 100000; i++) {
        int32_t a = (int32_t)rng(), b = (int32_t)(rng() % 2001) - 1000;
        if (i % 3 == 0) a %= 100;
        int32_t q, m;
        if (b == 0 || (a == INT32_MIN && b == -1)) continue;
        CHECK(dgxt_int_div(a, b, &q) == DGXT_NUM_OK && dgxt_int_mod(a, b, &m) == DGXT_NUM_OK);
        CHECK((int64_t)q * b + m == a && (m == 0 || (m < 0) == (b < 0)) && llabs(m) < llabs(b));
    }

    /* a * b / c rounds down as / does, and only its result has to fit */
    static const int32_t edges[] = {INT32_MIN, INT32_MIN + 1, -65536, -3, -2, -1, 0, 1, 2, 3, 65536, INT32_MAX - 1, INT32_MAX};
    const int            nedges  = sizeof edges / sizeof edges[0];
    for (int i = 0; i < 200000; i++) {
        const bool    edge = i < nedges * nedges * nedges;
        const int32_t a    = edge ? edges[i % nedges] : (int32_t)rng() >> (rng() % 32);
        const int32_t b    = edge ? edges[i / nedges % nedges] : (int32_t)rng() >> (rng() % 32);
        const int32_t c    = edge ? edges[i / nedges / nedges] : (int32_t)rng() >> (rng() % 32);
        int32_t       q    = 12345;
        const dgxt_num_status_t s = dgxt_int_muldiv(a, b, c, &q);
        if (s != DGXT_NUM_OK) CHECK(q == 12345);
        if (c == 0) {
            CHECK(s == DGXT_NUM_ERR_DIVZERO);
            continue;
        }
        const int64_t v = (int64_t)a * b, low = v % c, m = low && (low < 0) != (c < 0) ? low + c : low, want = (v - m) / c;
        CHECK(want < INT32_MIN || want > INT32_MAX ? s == DGXT_NUM_ERR_OVERFLOW : s == DGXT_NUM_OK && q == want);
    }

    static const struct
    {
        float             f;
        dgxt_num_status_t status;
        int32_t           r;
    } ints[] = {
        {3.7f,           DGXT_NUM_OK,           3         },
        {-3.7f,          DGXT_NUM_OK,           -3        },
        {-0.5f,          DGXT_NUM_OK,           0         },
        {2147483520.0f,  DGXT_NUM_OK,           2147483520},
        {2147483648.0f,  DGXT_NUM_ERR_OVERFLOW, 0         },
        {-2147483648.0f, DGXT_NUM_OK,           INT32_MIN },
        {-2147483904.0f, DGXT_NUM_ERR_OVERFLOW, 0         },
        {1e30f,          DGXT_NUM_ERR_OVERFLOW, 0         },
        {INFINITY,       DGXT_NUM_ERR_OVERFLOW, 0         },
        {-INFINITY,      DGXT_NUM_ERR_OVERFLOW, 0         },
        {NAN,            DGXT_NUM_ERR_NAN,      0         },
    };
    for (size_t i = 0; i < sizeof ints / sizeof ints[0]; i++) {
        r                   = 12345;
        dgxt_num_status_t s = dgxt_float_to_int(ints[i].f, &r);
        CHECK(s == ints[i].status && (s == DGXT_NUM_OK ? r == ints[i].r : r == 12345));
    }
    CHECK(!strcmp(dgxt_num_status_text(DGXT_NUM_ERR_OVERFLOW), "integer overflow"));
    CHECK(!strcmp(dgxt_num_status_text(DGXT_NUM_ERR_DIVZERO), "divide by zero"));
    CHECK(!strcmp(dgxt_num_status_text(DGXT_NUM_ERR_NEGSHIFT), "negative shift argument"));
    CHECK(!strcmp(dgxt_num_status_text(DGXT_NUM_ERR_ZEROPOW), "exponentiation of zero by negative power"));
    CHECK(!strcmp(dgxt_num_status_text(DGXT_NUM_ERR_NAN), "floating point value is Not a Number"));
}

static void test_utf8(void)
{
    char     out[DGXT_UTF8_MAX];
    uint32_t cp;
    static const struct
    {
        uint32_t    cp;
        const char *bytes;
    } chars[] = {
        {0x41,     "A"               },
        {0x7f,     "\x7f"            },
        {0x80,     "\xc2\x80"        },
        {0x416,    "\xd0\x96"        },
        {0x7ff,    "\xdf\xbf"        },
        {0x800,    "\xe0\xa0\x80"    },
        {0x4e2d,   "\xe4\xb8\xad"    },
        {0xd83d,   "\xed\xa0\xbd"    },
        {0xfffd,   "\xef\xbf\xbd"    },
        {0x1f600,  "\xf0\x9f\x98\x80"},
        {0x10ffff, "\xf4\x8f\xbf\xbf"},
    };
    for (size_t i = 0; i < sizeof chars / sizeof chars[0]; i++) {
        size_t n = dgxt_utf8_put(chars[i].cp, out);
        CHECK(n == strlen(chars[i].bytes) && !memcmp(out, chars[i].bytes, n));
        CHECK(dgxt_utf8_get(chars[i].bytes, strlen(chars[i].bytes), &cp) == n && cp == chars[i].cp);
    }
    CHECK(dgxt_utf8_put(0x110000, out) == 3 && !memcmp(out, "\xef\xbf\xbd", 3));
    CHECK(dgxt_utf8_put(0, out) == 1 && out[0] == 0);
    /* bytes that are not a well-formed sequence count one by one */
    static const struct
    {
        const char *bytes;
        size_t      len, count;
    } texts[] = {
        {"abc",                3, 3},
        {"\xd0\x96\xd0\x96",   4, 2},
        {"a\xf0\x9f\x98\x80z", 6, 3},
        {"\xff\xfe",           2, 2},
        {"\xc0\x80",           2, 2}, /* an overlong NUL */
        {"\xe0\x80\x80",       3, 3}, /* an overlong form */
        {"\xf4\x90\x80\x80",   4, 4}, /* above U+10FFFF */
        {"\xd0",               1, 1}, /* cut short */
        {"\xe4\xb8",           2, 2}, /* cut short */
        {"\xe4\xb8"
         "a",         3, 3},
        {"\x80\x80",           2, 2},
        {"a\0b",               3, 3},
    };
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        size_t count = dgxt_utf8_count(texts[i].bytes, texts[i].len);
        if (count != texts[i].count) fprintf(stderr, "text %zu: %zu characters, should be %zu\n", i, count, texts[i].count);
        CHECK(count == texts[i].count);
    }
    CHECK(dgxt_utf8_get("\xff", 1, &cp) == 1 && cp == 0xff);
    const char *mixed = "a\xd0\x96\xe4\xb8\xad\xf0\x9f\x98\x80z";
    size_t      len   = strlen(mixed);
    CHECK(dgxt_utf8_offset(mixed, len, 0) == 0);
    CHECK(dgxt_utf8_offset(mixed, len, 1) == 1);
    CHECK(dgxt_utf8_offset(mixed, len, 2) == 3);
    CHECK(dgxt_utf8_offset(mixed, len, 3) == 6);
    CHECK(dgxt_utf8_offset(mixed, len, 4) == 10);
    CHECK(dgxt_utf8_offset(mixed, len, 5) == 11);
    CHECK(dgxt_utf8_offset(mixed, len, 99) == 11);
}

static void test_backslash(void)
{
    static const struct
    {
        const char *text; /* from the backslash on */
        const char *bytes;
        size_t      nbytes, used;
    } seqs[] = {
        {"\\a",            "\a",               1, 2 },
        {"\\b",            "\b",               1, 2 },
        {"\\f",            "\f",               1, 2 },
        {"\\n",            "\n",               1, 2 },
        {"\\r",            "\r",               1, 2 },
        {"\\t",            "\t",               1, 2 },
        {"\\v",            "\v",               1, 2 },
        {"\\\\",           "\\",               1, 2 },
        {"\\q",            "q",                1, 2 },
        {"\\$",            "$",                1, 2 },
        {"\\{",            "{",                1, 2 },
        {"\\",             "\\",               1, 1 },
        {"\\0",            "",                 1, 2 },
        {"\\101",          "A",                1, 4 },
        {"\\1012",         "A",                1, 4 },
        {"\\477",          "'",                1, 3 },
        {"\\400",          " ",                1, 3 },
        {"\\777",          "?",                1, 3 },
        {"\\378",          "\x1f",             1, 3 },
        {"\\377",          "\xc3\xbf",         2, 4 },
        {"\\8",            "8",                1, 2 },
        {"\\x41",          "A",                1, 4 },
        {"\\x414",         "A",                1, 4 },
        {"\\x4",           "\x04",             1, 3 },
        {"\\xg",           "x",                1, 2 },
        {"\\x",            "x",                1, 2 },
        {"\\xff",          "\xc3\xbf",         2, 4 },
        {"\\u4e2d",        "\xe4\xb8\xad",     3, 6 },
        {"\\u12345",       "\xe1\x88\xb4",     3, 6 },
        {"\\u41",          "A",                1, 4 },
        {"\\u",            "u",                1, 2 },
        {"\\uz",           "u",                1, 2 },
        {"\\U1F600",       "\xf0\x9f\x98\x80", 4, 7 },
        {"\\U0010FFFF",    "\xf4\x8f\xbf\xbf", 4, 10},
        {"\\U00110000",    "\xf0\x91\x80\x80", 4, 9 },
        {"\\U110000",      "\xf0\x91\x80\x80", 4, 7 },
        {"\\U",            "U",                1, 2 },
        {"\\uD83D\\uDE00", "\xf0\x9f\x98\x80", 4, 12},
        {"\\uD83D",        "\xed\xa0\xbd",     3, 6 },
        {"\\uD83Dx",       "\xed\xa0\xbd",     3, 6 },
        {"\\uD83D\\u0041", "\xed\xa0\xbd",     3, 6 },
        {"\\uD83D\\uDE0",  "\xed\xa0\xbd",     3, 6 },
        {"\\\n",           " ",                1, 2 },
        {"\\\n  \t x",     " ",                1, 6 },
        {"\\\n\v",         " ",                1, 2 },
        {"\\\n\n",         " ",                1, 2 },
        {"\\\xd0\x96",     "\xd0\x96",         2, 3 },
    };
    for (size_t i = 0; i < sizeof seqs / sizeof seqs[0]; i++) {
        char   out[DGXT_UTF8_MAX];
        size_t used = 0, len = strlen(seqs[i].text);
        if (!strcmp(seqs[i].text, "\\0")) len = 2;
        size_t n  = dgxt_backslash(seqs[i].text, len, out, &used);
        bool   ok = n == seqs[i].nbytes && used == seqs[i].used && !memcmp(out, seqs[i].bytes, n);
        if (!ok) fprintf(stderr, "backslash %zu: %zu bytes, %zu used\n", i, n, used);
        CHECK(ok);
    }
    /* a sequence is read to the length given, not past it */
    char   out[DGXT_UTF8_MAX];
    size_t used;
    CHECK(dgxt_backslash("\\x41", 3, out, &used) == 1 && out[0] == 4 && used == 3);
    CHECK(dgxt_backslash("\\101", 2, out, &used) == 1 && out[0] == 1 && used == 2);
    CHECK(dgxt_backslash("\\uD83D\\uDE00", 11, out, &used) == 3 && used == 6);
}

/* integers of 64 bits: their texts read and made */
static void test_int64(void)
{
    static const struct
    {
        const char     *text;
        dgxt_num_kind_t kind;
        int64_t         i;
    } reads[] = {
        {"0",                      DGXT_NUM_INT,      0                 },
        {" -5 ",                   DGXT_NUM_INT,      -5                },
        {"+2147483648",            DGXT_NUM_INT,      2147483648        },
        {"9223372036854775807",    DGXT_NUM_INT,      INT64_MAX         },
        {"-9223372036854775808",   DGXT_NUM_INT,      INT64_MIN         },
        {"9223372036854775808",    DGXT_NUM_OVERFLOW, 0                 },
        {"-9223372036854775809",   DGXT_NUM_OVERFLOW, 0                 },
        {"99999999999999999999999", DGXT_NUM_OVERFLOW, 0                },
        {"0x7fffffffffffffff",     DGXT_NUM_INT,      INT64_MAX         },
        {"-0x8000000000000000",    DGXT_NUM_INT,      INT64_MIN         },
        {"0x8000000000000000",     DGXT_NUM_OVERFLOW, 0                 },
        {"0b111111111111111111111111111111111", DGXT_NUM_INT, 0x1ffffffff},
        {"0o777777777777",         DGXT_NUM_INT,      0777777777777     },
        {"12x",                    DGXT_NUM_NONE,     0                 },
        {"99999999999x",           DGXT_NUM_NONE,     0                 },
        {"1.5",                    DGXT_NUM_FLOAT,    0                 },
        {"99999999999.0",          DGXT_NUM_FLOAT,    0                 },
        {"",                       DGXT_NUM_NONE,     0                 },
    };
    for (size_t k = 0; k < sizeof reads / sizeof reads[0]; k++) {
        dgxt_num_t      num;
        int64_t         i    = 0;
        dgxt_num_kind_t kind = dgxt_num_parse_64(reads[k].text, strlen(reads[k].text), &i, &num);
        bool            ok   = kind == reads[k].kind && num.kind == kind && (kind != DGXT_NUM_INT || i == reads[k].i);
        if (!ok) fprintf(stderr, "int64 \"%s\": kind %d, %lld\n", reads[k].text, (int)kind, (long long)i);
        CHECK(ok);
    }
    static const int64_t values[] = {0,         1,         -1,        999999999,     1000000000,           -1000000000,         2147483648, 5000000000,
                                     INT64_MAX, INT64_MIN, 1LL << 55, -(1LL << 55),  1000000000000000000,  -999999999999999999, 1000000001000000000};
    for (size_t k = 0; k < sizeof values / sizeof values[0]; k++) {
        char       text[DGXT_NUM_TEXT_MAX], want[32];
        int64_t    i;
        dgxt_num_t num;
        size_t     n = dgxt_num_int64_text(values[k], text);
        snprintf(want, sizeof want, "%lld", (long long)values[k]);
        CHECK(n == strlen(want) && !memcmp(text, want, n));
        CHECK(dgxt_num_parse_64(text, n, &i, &num) == DGXT_NUM_INT && i == values[k]);
    }
}

int main(void)
{
    test_integers();
    test_int64();
    test_float_parsing();
    test_float_text();
    test_booleans();
    test_arithmetic();
    test_utf8();
    test_backslash();
    CHECK_DONE();
}

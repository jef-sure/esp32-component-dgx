/*
 * vector_steps.h
 *
 *  The steps of vector for and vector reduce, which vector_for.c makes and runs, vector_simd.c runs by the vector
 *  instructions of the chip, and vector_kept.c keeps from call to call.
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#ifndef _DGXT_VECTOR_STEPS_H_
#define _DGXT_VECTOR_STEPS_H_

#include <stdbool.h>
#include <stdint.h>

#include "vector_priv.h"

/* whether the chip has vector instructions: the ESP32-S3, and the RISC-V chips with PIE, as ESP32-P4 and ESP32-S31 */
#ifndef DGXT_SIMD
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_SOC_CPU_HAS_PIE)
#define DGXT_SIMD 1
#else
#define DGXT_SIMD 0
#endif
#endif

#if DGXT_SIMD
/*
 * A step on whole registers, vector_pie.S: d from a and b, n vectors of 16 bytes of them; more is a count of bits or the
 * register of a mask. b may be one number for all lanes.
 */
typedef void dgxt_kernel_t(void *d, const void *a, const void *b, int n, uintptr_t more);
#endif

#define LANES 64

/* a register: 64 numbers, all whole or all floats */
typedef union
{
    int32_t i[LANES];
    float   f[LANES];
} __attribute__((aligned(16))) reg_t;

/* the bytes of an element; 0 where several share one */
static inline uint32_t dgxt_element_size(uint32_t kind)
{
    static const uint8_t sizes[] = {[DGX_TCL_VECTOR_INT8] = 1,  [DGX_TCL_VECTOR_UINT8] = 1, [DGX_TCL_VECTOR_INT16] = 2,  [DGX_TCL_VECTOR_UINT16] = 2,
                                    [DGX_TCL_VECTOR_INT32] = 4, [DGX_TCL_VECTOR_FLOAT] = 4, [DGX_TCL_VECTOR_RGB565] = 2, [DGX_TCL_VECTOR_RGB888] = 3};
    return sizes[kind];
}

typedef enum
{
    /* values of no register: k in all, the first variable + k, the second one + k */
    S_SPLAT,
    S_X,
    S_Y,
    S_ACC, /* the accumulator: part_steps() takes it out for a register that holds it */
    /* elements: past the edge the number past, or register b */
    S_SAME,     /* the one at dx,dy, or at dx, in all */
    S_LOAD,     /* of a row, at the first variable + dx */
    S_ADD_LOAD, /* the same, added to d; 0 past the edge */
    S_PLACE,    /* where the elements of the indices a and b lie, or -1 */
    S_GATHER,   /* those at the places in d */
    /* whole numbers */
    S_ADD,
    S_SUB,
    S_MUL,
    S_DIV,
    S_MOD,
    S_POW,
    S_SHL,
    S_SHR,
    S_SHRU,
    S_AND,
    S_OR,
    S_XOR,
    S_MIN,
    S_MAX,
    S_LT,
    S_LE,
    S_EQ,
    S_NE,
    S_ADD_K,
    S_MUL_K,
    S_DIV_K,
    S_MOD_K,
    S_SHL_K,
    S_SHR_K,
    S_AND_K,
    S_OR_K,
    S_MIN_K,
    S_MAX_K,
    S_NEG,
    S_NOT,
    S_ABS,
    S_BITS,
    S_TRUTH, /* 1 where a is not 0; S_FALSE the other way about */
    S_FALSE,
    /* floats */
    S_FADD,
    S_FSUB,
    S_FMUL,
    S_FDIV,
    S_FMIN,
    S_FMAX,
    S_FLT,
    S_FLE,
    S_FEQ,
    S_FNE,
    S_FADD_K,
    S_FMUL_K,
    S_FNEG,
    S_FABS,
    S_FTRUTH,
    S_FFALSE,
    S_FN1,
    S_FN2,
    /* one to the other */
    S_FLOAT, /* a whole number as a float */
    S_INT,   /* a float without its fraction */
    S_ROUND,
    /* a where m, else b */
    S_SELECT,
} op_t;

#define NONE 255u

typedef struct
{
    uint8_t op, d, a, b, m; /* registers; m: S_SELECT, and of S_DIV and S_MOD where a divisor of 0 is an error, or NONE */
    uint8_t kind;           /* of the elements: dgx_tcl_vector_kind_t */
    bool    by_y : 1;       /* S_LOAD, S_SAME: the row is the second variable + dy, else dy */
    bool    x_by_y : 1;     /* S_SAME: the place in the row, or the only index, is the second variable + dx, else dx */
    uint8_t tag;            /* names the step for a dgxt_patch_t while the steps are made; 0: none */
    int32_t dx, dy;
    union
    {
        int32_t k;
        float   kf;
        float (*fn1)(float);
        float (*fn2)(float, float);
        const dgx_tcl_vector_t *v;
    };
    int32_t past; /* S_SAME, S_LOAD, S_GATHER: past the edge when b is NONE */
#if DGXT_SIMD
    dgxt_kernel_t *vec;    /* does the step by the vector instructions; NULL when the loops of C do it */
    int32_t        shift;  /* of vec: the bits its products lose */
    bool           joined; /* a product that the next step shifts */
    void          *to;     /* what vec takes, dgxt_simd_place() */
    const void    *x, *y;
    uintptr_t      more;
    const uint8_t *row;    /* a load: its element for the first variable 0 in the row at hand, dgxt_simd_row() */
    uint32_t       length; /* the elements of the row, 0 when all of it lies past the edge; of S_SAME 1, and k_row is its element */
    int32_t        k_row;
#endif
} step_t;

typedef struct
{
    int32_t x, y; /* the variables at the first element of the portion */
    int     n;    /* its elements */
} at_t;

/*
 * The elements of row s->v that a load takes for a portion: those of lanes *from to *to, the first of them at the place
 * given back, in elements from its data on; none, with *from = *to, when all lie past the edge.
 */
static inline size_t dgxt_load_from(const step_t *s, const at_t *at, int *from, int *to)
{
    const dgx_tcl_vector_t *v     = s->v;
    const uint32_t          width = v->height && s->m != NONE ? v->width : v->count, height = v->height && s->m != NONE ? v->height : 1;
    int32_t                 x, y;
    *from = 0, *to = at->n;
    if (__builtin_add_overflow(at->x, s->dx, &x) || __builtin_add_overflow(s->by_y ? at->y : 0, s->dy, &y) || (uint32_t)y >= height ||
        x >= (int32_t)width || x <= -*to) {
        *to = 0;
        return 0;
    }
    if (x < 0) *from = -x;
    if (*to > (int32_t)width - x) *to = (int32_t)width - x;
    return (uint32_t)y * v->stride + (uint32_t)(x + *from);
}

/* whether the element of S_SAME is there when the second variable is y, and what it is: of a float the bits */
bool dgxt_same_at(const step_t *s, int32_t y, int32_t *k);

/* n numbers to as many elements of any type but UINT1 and UINT4 from data on; a whole number loses its high bits, as in C */
void dgxt_vector_store(const reg_t *r, void *data, uint32_t kind, int n);

/* the sum of register 0 where the steps leave it out: that of the products of registers a and b, or of register a times k when b is NONE */
typedef struct
{
    uint8_t a, b;
    int32_t k;
} dgxt_sum_t;

/*
 * Where a number of the expression that changes from call to call lies in the steps, and how: its value, negated when
 * negative is set, plus add, and the sum as a float when flt is set. A float lies there as it is.
 */
typedef enum
{
    P_CONST, /* constant at */
    P_K,     /* k, dx or dy of step at */
    P_DX,
    P_DY,
    P_SUM, /* k of the sum, dgxt_ready_t */
} dgxt_where_t;

typedef struct
{
    uint16_t at;
    uint8_t  value; /* of the values of the expression */
    uint8_t  where : 3, negative : 1, flt : 1;
    int32_t  add;
} dgxt_patch_t;

/* steps ready to run, and what else there is to know of them */
typedef struct
{
    uint16_t   nsteps, first; /* first: of those done one element at a time, vector reduce */
    uint16_t   nregs;
    uint8_t    consts, nconsts; /* the registers of constants, the number of the first one */
    uint8_t    bits;            /* of a lane, where the steps go by the vector instructions; 0 for the loops of C alone */
    uint8_t    how;             /* vector for: how the elements are stored; vector reduce: the fold_t of register 0 */
    uint8_t    so_far, last;    /* the registers of the accumulator and of its new value, one element at a time */
    uint8_t    axes;
    bool       reduce, alone, flt; /* alone: one element at a time; flt: the accumulator is a float */
    dgxt_sum_t sum;
} dgxt_ready_t;

/* ---- Steps kept from call to call, vector_kept.c ------------------------- */

/* the bytes they may take in one interpreter */
#ifndef DGXT_KEPT_MOST
#define DGXT_KEPT_MOST 4096u
#endif

/* the least and the greatest of some whole numbers */
typedef struct
{
    int32_t lo, hi;
} dgxt_ends_t;

typedef struct dgxt_kept_t
{
    struct dgxt_kept_t     *next;
    const char             *text; /* where the code of the expression lies */
    const dgx_tcl_vector_t *to;
    uint32_t                length;    /* of the code */
    uint32_t                size;      /* of the entry */
    uint32_t                used, gap; /* the call that used it last, and how many calls after the one before */
    uint8_t                 ngiven, nvectors;
    bool                    flt : 1;     /* of vector reduce: the accumulator starts as a float */
    bool                    again : 1;   /* this call has the values of the one before, or is the first */
    bool                    follows : 1; /* it has them but for numbers, whose places in the steps are to be told */
    bool                    fixed : 1;   /* the steps are not to follow its numbers, but made for them as they are */
    bool                    gone : 1;    /* a vector it was made for is no more, and none has come for it since */
    bool                    slow : 1;    /* the steps kept follow numbers, and those for the numbers as they are would be faster */
    uint8_t                 still;       /* the calls in a row with the values of the one before, while slow is set */
    uint8_t                 npatches;
    /* the steps, once they are kept: NULL until then */
    step_t       *steps;
    int32_t      *consts;
    dgxt_patch_t *patches; /* where the numbers that change lie in them */
    const void   *placed;  /* the registers the steps were placed for, dgxt_simd_place() */
    dgxt_ready_t  ready;
} dgxt_kept_t;

/* whether the elements of two vectors lie in the same memory somewhere */
bool dgxt_vector_overlap(const dgx_tcl_vector_t *a, const dgx_tcl_vector_t *b);

/*
 * The entry of a call, whose steps are ready when it has any. to is the vector written or gone through, given the values
 * of the expression, flt whether the accumulator starts as a float. NULL when nothing is kept of the call.
 */
dgxt_kept_t *dgxt_kept_find(dgx_tcl_call_t *call, const dgx_tcl_vector_t *to, const dgx_tcl_str_t *code, dgx_tcl_list_t given, bool flt);

/* whether value i of the expression is a number that was another one at an earlier call */
bool dgxt_kept_varies(const dgxt_kept_t *kept, uint32_t i);

/*
 * What value i of the expression may be while the steps with vector instructions stay as they are: from 0 to all it has
 * been so far, and on to the next power of 2.
 */
dgxt_ends_t dgxt_kept_ends(const dgxt_kept_t *kept, uint32_t i);

/*
 * Gives the entry of a call the steps made for it, npatches places in them that follow a number, and slow as the entry has
 * it; the entry, which may have moved, or NULL when they are not kept.
 */
dgxt_kept_t *dgxt_kept_put(dgx_tcl_t *tcl, dgxt_kept_t *kept, const dgxt_ready_t *ready, const step_t *steps, const int32_t *consts,
                           const dgxt_patch_t *patches, int npatches, bool slow);

#if DGXT_SIMD

/* what the steps are worked out for */
typedef struct
{
    step_t        *steps;
    int            nsteps;
    const int32_t *consts; /* the numbers of the constant registers, nconsts of them from first_const on */
    int            nconsts, first_const;
    /* the numbers the steps follow, and the ends of each as it lies there: step_t.tag - 1 is that of k of a step */
    const dgxt_patch_t *patches;
    const dgxt_ends_t  *patch_ends;
    int                 npatches;
    int64_t             x_last, y_last; /* the greatest the variables get */
    int                 store;          /* the kind of the elements register 0 goes to; -1 for an accumulator */
    bool                sum;            /* register 0 is only added up */
    dgxt_ends_t        *ranges;         /* room for nranges registers */
    int                 nranges, nregs;
    dgxt_sum_t          sum_of; /* the answer, where the sum was asked for */
} dgxt_simd_t;

/*
 * Measured on an ESP32-S3 and an ESP32-S31, whose code has to be read from the flash: the choice of the instructions takes
 * about as long as the loops of C need for 3000 steps of one element. In a row of a few elements a step gains nothing.
 */
#ifndef DGXT_SIMD_FROM
#define DGXT_SIMD_FROM 3000
#endif
#define DGXT_SIMD_ROW 32

/* the steps of whole numbers that have no instructions, a bit for each of op_t from S_ADD on */
#define DGXT_BIT(op) (1u << ((op) - S_ADD))
#define DGXT_NO_SIMD                                                                                                                  \
    (DGXT_BIT(S_DIV) | DGXT_BIT(S_MOD) | DGXT_BIT(S_POW) | DGXT_BIT(S_SHL) | DGXT_BIT(S_SHR) | DGXT_BIT(S_SHRU) | DGXT_BIT(S_MOD_K) | \
     DGXT_BIT(S_BITS))

/*
 * Gives the steps their vector instructions, and joins those that one instruction does. The bits of a lane: 16 when no
 * number of the expression needs more, and every step is done so; else 32, as the loops of C have them, and some of the
 * steps may be left to these, or all of them.
 */
int dgxt_simd_plan(dgxt_simd_t *p);

/* tells the steps where their registers lie */
void dgxt_simd_place(step_t *s, const step_t *end, reg_t *regs);

/* makes the loads ready for the row y of the second variable */
void dgxt_simd_row(step_t *s, const step_t *end, int32_t y);

/* the steps from s on that have their instructions, for lanes of that many bits; the first one that has none, or end */
const step_t *dgxt_simd_steps(const step_t *s, const step_t *end, const at_t *at, int bits);

/* register r to n elements of a kind, whole numbers all; false when the loops of C have to do it */
bool dgxt_simd_store(const reg_t *r, void *data, uint32_t kind, int n, int bits);

/* fills register r for lanes of 16 bits */
void dgxt_simd_constant(reg_t *r, int32_t k);

/* of n lanes of 16 bits: the sum as dgxt_simd_plan() left it, the least and the greatest; and all of them as 32 bits */
int32_t dgxt_simd_sum(const dgxt_sum_t *p, const reg_t *regs, int n);
int32_t dgxt_simd_edge(const reg_t *r, int n, bool greatest);
void    dgxt_simd_widen(reg_t *to, const reg_t *r);

#endif

#endif /* _DGXT_VECTOR_STEPS_H_ */

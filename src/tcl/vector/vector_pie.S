/*
 * vector_pie.S: the steps of vector for and vector reduce by the vector
 * instructions (PIE) of the ESP32-S3, and of the RISC-V chips that have
 * them, as ESP32-P4 and ESP32-S31.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 * void name(void *d, const void *a, const void *b, int n, uintptr_t more)
 *
 * d, a and b lie on 16 bytes, but for the source of the loads; n, 1 at the
 * least, counts the vectors of 16 bytes of the registers, of the loads those
 * of the source, of the stores those of the destination. A name ends with
 * the bits of a lane, 16 or 32; with _k b is one number for all lanes.
 *
 * Both families do the same with registers q0..q7 of 16 bytes, under other
 * names. An addition or a subtraction stops at the ends of the type where C
 * wraps around, so vector_simd.c takes them for numbers whose sum fits. A
 * product shifted right by SAR loses its high bits on the ESP32-S3 and stops
 * at the ends on the others: it must fit as well. The shift left of 32 bits
 * spoils negative numbers on the RISC-V chips. A comparison gives a lane of
 * ones, of which the steps make 1: 0 - (-1). q7 is 0 throughout.
 */

#ifdef __XTENSA__

#define O a2
#define X a3
#define Y a4
#define N a5
#define M a6
#define T a7

.macro F name
    .align  4
    .global \name
    .type   \name, @function
\name:
    entry   a1, 32
    ee.zero.q q7
.endm
.macro END name
    retw.n
    .size   \name, . - \name
.endm
/* the lines between LOOP and AGAIN, N times */
.macro LOOP
    loopnez N, 1f
.endm
.macro AGAIN
1:
.endm
.macro ODD t, p         /* where p lies past a boundary of 16 bytes */
    extui   \t, \p, 0, 4
.endm

.macro LD q, p
    ee.vld.128.ip \q, \p, 16
.endm
.macro LD0 q, p
    ee.vld.128.ip \q, \p, 0
.endm
.macro ST q, p
    ee.vst.128.ip \q, \p, 16
.endm
.macro BC w, q, p
    ee.vldbc.\w\().ip \q, \p, 0
.endm
.macro USAR q, p
    ee.ld.128.usar.ip \q, \p, 16
.endm
.macro SRC d, a, b
    ee.src.q \d, \a, \b
.endm
.macro ADD w, d, a, b
    ee.vadds.s\w \d, \a, \b
.endm
.macro SUB w, d, a, b
    ee.vsubs.s\w \d, \a, \b
.endm
.macro MAX w, d, a, b
    ee.vmax.s\w \d, \a, \b
.endm
.macro MIN w, d, a, b
    ee.vmin.s\w \d, \a, \b
.endm
.macro LT w, d, a, b
    ee.vcmp.lt.s\w \d, \a, \b
.endm
.macro GT w, d, a, b
    ee.vcmp.gt.s\w \d, \a, \b
.endm
.macro EQ w, d, a, b
    ee.vcmp.eq.s\w \d, \a, \b
.endm
.macro AND w, d, a, b
    ee.andq \d, \a, \b
.endm
.macro OR w, d, a, b
    ee.orq  \d, \a, \b
.endm
.macro XOR w, d, a, b
    ee.xorq \d, \a, \b
.endm
.macro NOT d, a
    ee.notq \d, \a
.endm
.macro ZERO q
    ee.zero.q \q
.endm
.macro SAR r
    wsr.sar \r
.endm
.macro MUL w, d, a, b
    ee.vmul.s\w \d, \a, \b
.endm
.macro SHR d, a
    ee.vsr.32 \d, \a
.endm
.macro SHL d, a
    ee.vsl.32 \d, \a
.endm
.macro ZIP w, a, b
    ee.vzip.\w \a, \b
.endm
.macro UNZIP w, a, b
    ee.vunzip.\w \a, \b
.endm
/* the products of 8 lanes, 32 bits each: the first four in d, the others in e; WHOLE before the first of them */
.macro WHOLE
.endm
.macro WIDE d, e, a, b
    ssai    0
    ee.vmul.s16 \d, \a, \b
    ssai    16
    ee.vmul.s16 \e, \a, \b
    ee.vzip.16  \d, \e
.endm
.macro ZERO_SUM
    ee.zero.accx
.endm
.macro ADD_PRODUCTS a, b
    ee.vmulas.s16.accx \a, \b
.endm
.macro SUM r
    rur.accx_0 \r
.endm
.macro WORD r, p
    s32i    \r, \p, 0
.endm

#else

#define O a0
#define X a1
#define Y a2
#define N a3
#define M a4
#define T a5

.macro F name
    .align  4
    .global \name
    .type   \name, @function
\name:
    esp.zero.q q7
.endm
.macro END name
    ret
    .size   \name, . - \name
.endm
.macro LOOP
1:
.endm
.macro AGAIN
    addi    N, N, -1
    bnez    N, 1b
.endm
.macro ODD t, p
    andi    \t, \p, 15
.endm

.macro LD q, p
    esp.vld.128.ip \q, \p, 16
.endm
.macro LD0 q, p
    esp.vld.128.ip \q, \p, 0
.endm
.macro ST q, p
    esp.vst.128.ip \q, \p, 16
.endm
.macro BC w, q, p
    esp.vldbc.\w\().ip \q, \p, 0
.endm
.macro USAR q, p
    esp.ld.128.usar.ip \q, \p, 16
.endm
.macro SRC d, a, b
    esp.src.q \d, \a, \b
.endm
.macro ADD w, d, a, b
    esp.vadd.s\w \d, \a, \b
.endm
.macro SUB w, d, a, b
    esp.vsub.s\w \d, \a, \b
.endm
.macro MAX w, d, a, b
    esp.vmax.s\w \d, \a, \b
.endm
.macro MIN w, d, a, b
    esp.vmin.s\w \d, \a, \b
.endm
.macro LT w, d, a, b
    esp.vcmp.lt.s\w \d, \a, \b
.endm
.macro GT w, d, a, b
    esp.vcmp.gt.s\w \d, \a, \b
.endm
.macro EQ w, d, a, b
    esp.vcmp.eq.s\w \d, \a, \b
.endm
.macro AND w, d, a, b
    esp.andq \d, \a, \b
.endm
.macro OR w, d, a, b
    esp.orq  \d, \a, \b
.endm
.macro XOR w, d, a, b
    esp.xorq \d, \a, \b
.endm
.macro NOT d, a
    esp.notq \d, \a
.endm
.macro ZERO q
    esp.zero.q \q
.endm
.macro SAR r
    esp.movx.w.sar \r
.endm
.macro MUL w, d, a, b
    esp.vmul.s\w \d, \a, \b
.endm
.macro SHR d, a
    esp.vsr.s32 \d, \a
.endm
.macro SHL d, a
    esp.vsl.32 \d, \a
.endm
.macro ZIP w, a, b
    esp.vzip.\w \a, \b
.endm
.macro UNZIP w, a, b
    esp.vunzip.\w \a, \b
.endm
.macro WHOLE            /* this product is shifted, too */
    li      T, 0
    SAR     T
.endm
.macro WIDE d, e, a, b
    esp.vmul.s32.s16xs16 \d, \e, \a, \b
.endm
.macro ZERO_SUM
    esp.zero.xacc
.endm
.macro ADD_PRODUCTS a, b
    esp.vmulas.s16.xacc \a, \b
.endm
.macro SUM r
    esp.movx.r.xacc.l \r
.endm
.macro WORD r, p
    sw      \r, 0(\p)
.endm

#endif

    .text

/* ---- What a step does with two vectors, and leaves in q2 ---- */

.macro LESS w, d, a, b
    LT      \w, \d, \a, \b
    SUB     \w, \d, q7, \d
.endm
.macro LESS_EQUAL w, d, a, b
    GT      \w, \d, \a, \b
    EQ      \w, \d, \d, q7
    SUB     \w, \d, q7, \d
.endm
.macro EQUAL w, d, a, b
    EQ      \w, \d, \a, \b
    SUB     \w, \d, q7, \d
.endm
.macro NOT_EQUAL w, d, a, b
    EQ      \w, \d, \a, \b
    EQ      \w, \d, \d, q7
    SUB     \w, \d, q7, \d
.endm

/* two vectors a turn, for a loaded one is not ready at once; when n is odd, one more vector of the register is written */
.macro HALF_AS_MANY
    addi    N, N, 1
    srli    N, N, 1
.endm

.macro TWO name, w, do
F \name
    HALF_AS_MANY
    LOOP
    LD      q0, X
    LD      q1, X
    LD      q2, Y
    LD      q3, Y
    \do     \w, q4, q0, q2
    \do     \w, q5, q1, q3
    ST      q4, O
    ST      q5, O
    AGAIN
END \name
.endm

.macro NUMBER name, w, do
F \name
    HALF_AS_MANY
    BC      \w, q2, Y
    LOOP
    LD      q0, X
    LD      q1, X
    \do     \w, q4, q0, q2
    \do     \w, q5, q1, q2
    ST      q4, O
    ST      q5, O
    AGAIN
END \name
.endm

/* of one register alone; q7 is 0 */
.macro ONE name, w, do
F \name
    HALF_AS_MANY
    LOOP
    LD      q0, X
    LD      q1, X
    \do     \w, q4, q0
    \do     \w, q5, q1
    ST      q4, O
    ST      q5, O
    AGAIN
END \name
.endm

.macro NEGATIVE w, d, a
    SUB     \w, \d, q7, \a
.endm
.macro SIZE w, d, a
    SUB     \w, \d, q7, \a
    MAX     \w, \d, \d, \a
.endm
.macro TRUTH w, d, a
    NOT_EQUAL \w, \d, \a, q7
.endm
.macro FALSE w, d, a
    EQUAL   \w, \d, \a, q7
.endm
.macro INVERSE w, d, a
    NOT     \d, \a
.endm
    TWO     dgxt_v_and, 32, AND
    TWO     dgxt_v_or, 32, OR
    TWO     dgxt_v_xor, 32, XOR

.irp w, 16, 32
    TWO     dgxt_v_add\w, \w, ADD
    TWO     dgxt_v_sub\w, \w, SUB
    TWO     dgxt_v_min\w, \w, MIN
    TWO     dgxt_v_max\w, \w, MAX
    TWO     dgxt_v_lt\w, \w, LESS
    TWO     dgxt_v_le\w, \w, LESS_EQUAL
    TWO     dgxt_v_eq\w, \w, EQUAL
    TWO     dgxt_v_ne\w, \w, NOT_EQUAL
    NUMBER  dgxt_v_add\w\()_k, \w, ADD
    NUMBER  dgxt_v_min\w\()_k, \w, MIN
    NUMBER  dgxt_v_max\w\()_k, \w, MAX
    NUMBER  dgxt_v_and\w\()_k, \w, AND
    NUMBER  dgxt_v_or\w\()_k, \w, OR

    ONE     dgxt_v_neg\w, \w, NEGATIVE
    ONE     dgxt_v_abs\w, \w, SIZE
    ONE     dgxt_v_truth\w, \w, TRUTH
    ONE     dgxt_v_false\w, \w, FALSE

/* a where the mask more is not 0, else b */
F dgxt_v_select\w
    HALF_AS_MANY
    LOOP
    LD      q4, M
    LD      q5, M
    LD      q0, X
    LD      q1, X
    LD      q2, Y
    LD      q3, Y
    EQ      \w, q4, q4, q7
    EQ      \w, q5, q5, q7
    XOR     \w, q2, q2, q0
    XOR     \w, q3, q3, q1
    AND     \w, q2, q2, q4
    AND     \w, q3, q3, q5
    XOR     \w, q2, q2, q0
    XOR     \w, q3, q3, q1
    ST      q2, O
    ST      q3, O
    AGAIN
END dgxt_v_select\w

F dgxt_v_splat\w
    BC      \w, q0, Y
    LOOP
    ST      q0, O
    AGAIN
END dgxt_v_splat\w
.endr

    ONE     dgxt_v_not, 32, INVERSE

/* ---- Products and shifts ---- */

/* a * b >> more */
F dgxt_v_mul16
    SAR     M
    HALF_AS_MANY
    LOOP
    LD      q0, X
    LD      q1, X
    LD      q2, Y
    LD      q3, Y
    MUL     16, q4, q0, q2
    MUL     16, q5, q1, q3
    ST      q4, O
    ST      q5, O
    AGAIN
END dgxt_v_mul16

F dgxt_v_mul16_k
    SAR     M
    HALF_AS_MANY
    BC      16, q2, Y
    LOOP
    LD      q0, X
    LD      q1, X
    MUL     16, q4, q0, q2
    MUL     16, q5, q1, q2
    ST      q4, O
    ST      q5, O
    AGAIN
END dgxt_v_mul16_k

/* numbers of 32 bits that fit in 16: their low halves are multiplied, 8 at a time */
F dgxt_v_mul32
    HALF_AS_MANY
    WHOLE
    LOOP
    LD      q0, X
    LD      q1, X
    LD      q2, Y
    LD      q3, Y
    UNZIP   16, q0, q1
    UNZIP   16, q2, q3
    WIDE    q4, q5, q0, q2
    ST      q4, O
    ST      q5, O
    AGAIN
END dgxt_v_mul32

F dgxt_v_mul32_k
    HALF_AS_MANY
    WHOLE
    BC      16, q2, Y
    LOOP
    LD      q0, X
    LD      q1, X
    UNZIP   16, q0, q1
    WIDE    q4, q5, q0, q2
    ST      q4, O
    ST      q5, O
    AGAIN
END dgxt_v_mul32_k

F dgxt_v_shr32_k
    SAR     M
    HALF_AS_MANY
    LOOP
    LD      q0, X
    LD      q1, X
    SHR     q4, q0
    SHR     q5, q1
    ST      q4, O
    ST      q5, O
    AGAIN
END dgxt_v_shr32_k

F dgxt_v_shl32_k
    SAR     M
    HALF_AS_MANY
    LOOP
    LD      q0, X
    LD      q1, X
    SHL     q4, q0
    SHL     q5, q1
    ST      q4, O
    ST      q5, O
    AGAIN
END dgxt_v_shl32_k

/* ---- Loads: a is any address, n counts the vectors of 16 bytes there ---- */

/* the next vector of the source to q2, whether it lies on 16 bytes or not: no block without a byte of it is read */
.macro SOURCES name, do:vararg
F \name
    ODD     T, X
    beqz    T, 2f
    USAR    q0, X
    LOOP
    LD      q1, X
    SRC     q2, q0, q1
    OR      32, q0, q1, q1
    \do
    AGAIN
END \name
2:
    LOOP
    LD      q2, X
    \do
    AGAIN
END \name
.endm

/* a vector of the destination: q, or q added to what is there */
.macro PUT add, w, q
.if \add
    LD0     q6, O
    ADD     \w, \q, \q, q6
.endif
    ST      \q, O
.endm

/* q2 of 8 bits in q2 and q3 of 16; q3 of 16 bits likewise in \q and \r of 32 */
.macro FROM_U8
    ZERO    q3
    ZIP     8, q2, q3
.endm
.macro FROM_S8
    LT      8, q3, q2, q7
    ZIP     8, q2, q3
.endm
.macro FROM_16 q, r
    LT      16, \r, \q, q7
    ZIP     16, \q, \r
.endm

.macro U8_16 add
    FROM_U8
    PUT     \add, 16, q2
    PUT     \add, 16, q3
.endm
.macro S8_16 add
    FROM_S8
    PUT     \add, 16, q2
    PUT     \add, 16, q3
.endm
.macro S16_16 add
    PUT     \add, 16, q2
.endm
.macro S16_32 add
    FROM_16 q2, q4
    PUT     \add, 32, q2
    PUT     \add, 32, q4
.endm
.macro BYTES_32 add
    FROM_16 q2, q4
    FROM_16 q3, q5
    PUT     \add, 32, q2
    PUT     \add, 32, q4
    PUT     \add, 32, q3
    PUT     \add, 32, q5
.endm
.macro U8_32 add
    FROM_U8
    BYTES_32 \add
.endm
.macro S8_32 add
    FROM_S8
    BYTES_32 \add
.endm

    SOURCES dgxt_v_load16_u8, U8_16 0
    SOURCES dgxt_v_load16_s8, S8_16 0
    SOURCES dgxt_v_load32_u8, U8_32 0
    SOURCES dgxt_v_load32_s8, S8_32 0
    SOURCES dgxt_v_load32_s16, S16_32 0
    SOURCES dgxt_v_copy, S16_16 0
    SOURCES dgxt_v_add_load16_u8, U8_16 1
    SOURCES dgxt_v_add_load16_s8, S8_16 1
    SOURCES dgxt_v_add_load32_u8, U8_32 1
    SOURCES dgxt_v_add_load32_s8, S8_32 1
    SOURCES dgxt_v_add_load32_s16, S16_32 1

/* ---- Stores: the low bits of the lanes, n counts the vectors made ---- */

F dgxt_v_store16_8
    LOOP
    LD      q0, X
    LD      q1, X
    UNZIP   8, q0, q1
    ST      q0, O
    AGAIN
END dgxt_v_store16_8

F dgxt_v_store32_16
    LOOP
    LD      q0, X
    LD      q1, X
    UNZIP   16, q0, q1
    ST      q0, O
    AGAIN
END dgxt_v_store32_16

F dgxt_v_store32_8
    LOOP
    LD      q0, X
    LD      q1, X
    LD      q2, X
    LD      q3, X
    UNZIP   16, q0, q1
    UNZIP   16, q2, q3
    UNZIP   8, q0, q2
    ST      q0, O
    AGAIN
END dgxt_v_store32_8

/* ---- All lanes in one number ---- */

/* the sum of the products of a and b to the 32 bits at d */
F dgxt_v_dot16
    ZERO_SUM
    LOOP
    LD      q0, X
    LD      q1, Y
    ADD_PRODUCTS q0, q1
    AGAIN
    SUM     T
    WORD    T, O
END dgxt_v_dot16

/* the sum of a, b the number 1 */
F dgxt_v_sum16
    ZERO_SUM
    BC      16, q1, Y
    LOOP
    LD      q0, X
    ADD_PRODUCTS q0, q1
    AGAIN
    SUM     T
    WORD    T, O
END dgxt_v_sum16

/* the least and the greatest of each 8th lane, 8 numbers to d */
F dgxt_v_least16
    LD0     q2, X
    LOOP
    LD      q0, X
    MIN     16, q2, q2, q0
    AGAIN
    ST      q2, O
END dgxt_v_least16

F dgxt_v_greatest16
    LD0     q2, X
    LOOP
    LD      q0, X
    MAX     16, q2, q2, q0
    AGAIN
    ST      q2, O
END dgxt_v_greatest16

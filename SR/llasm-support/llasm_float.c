// part of static recompiler -- do not edit

/**
 *
 *  Copyright (C) 2019-2026 Roman Pauer
 *
 *  Permission is hereby granted, free of charge, to any person obtaining a copy of
 *  this software and associated documentation files (the "Software"), to deal in
 *  the Software without restriction, including without limitation the rights to
 *  use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 *  of the Software, and to permit persons to whom the Software is furnished to do
 *  so, subject to the following conditions:
 *
 *  The above copyright notice and this permission notice shall be included in all
 *  copies or substantial portions of the Software.
 *
 *  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 *  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 *  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 *  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 *  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 *  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 *  SOFTWARE.
 *
 */

#include "llasm_cpu.h"
#if !defined(__USE_ISOC99)
    #define __USE_ISOC99
#endif
#if !defined(_USE_MATH_DEFINES)
    #define _USE_MATH_DEFINES
#endif
#include <math.h>

#if defined(__SSE2__)
    #include <emmintrin.h>
#endif

#if defined(_MSC_VER)

#undef BIG_ENDIAN_FLOAT_WORD_ORDER
#undef BIG_ENDIAN_BYTE_ORDER

#elif defined(__BYTE_ORDER__)

#if (defined(__FLOAT_WORD_ORDER__) && (__FLOAT_WORD_ORDER__ == __ORDER_BIG_ENDIAN__)) || (!defined(__FLOAT_WORD_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__))
#define BIG_ENDIAN_FLOAT_WORD_ORDER
#else
#undef BIG_ENDIAN_FLOAT_WORD_ORDER
#endif

#if (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define BIG_ENDIAN_BYTE_ORDER
#else
#undef BIG_ENDIAN_BYTE_ORDER
#endif

#else

#include <endian.h>
#if (__FLOAT_WORD_ORDER == __BIG_ENDIAN)
#define BIG_ENDIAN_FLOAT_WORD_ORDER
#else
#undef BIG_ENDIAN_FLOAT_WORD_ORDER
#endif

#if (__BYTE_ORDER == __BIG_ENDIAN)
#define BIG_ENDIAN_BYTE_ORDER
#else
#undef BIG_ENDIAN_BYTE_ORDER
#endif

#endif

typedef union {
    float f;
    int32_t i;
} float_int;

typedef union {
    double d;
    struct {
#ifdef BIG_ENDIAN_FLOAT_WORD_ORDER
        uint32_t high;
        uint32_t low;
#else
        uint32_t low;
        uint32_t high;
#endif
    };
} double_int;

typedef union {
    int64_t i;
    struct {
#ifdef BIG_ENDIAN_BYTE_ORDER
        uint32_t high;
        uint32_t low;
#else
        uint32_t low;
        uint32_t high;
#endif
    };
} int_int;

typedef struct {
    uint32_t low;
    uint32_t high;
} le_int;


const static double const_0_0 = 0.0;
const static double const_1_0 = 1.0;
const static double const_lg2 = 0.30102999566398119521; // log10l(2.0l)
const static double const_ln2 = M_LN2;
const static double const_l2e = M_LOG2E;
const static double const_l2t = 3.32192809488736234787; // log2(10)
const static double const_pi = M_PI;

#define st cpu->_st
#define st_result cpu->_st_result

#define st_top cpu->_st_top
#define st_sw_cond cpu->_st_sw_cond
#define st_cw cpu->_st_cw

#define X87_CF 0x0100
#define X87_ZF 0x4000

#define X87_C0 0x0100
#define X87_C1 0x0200
#define X87_C2 0x0400
#define X87_C3 0x4000

#define X87_CX 0x4700

#define X87_RC_SHIFT 10

#define CLEAR_X87_FLAG(x) { st_sw_cond &= (~(x)) & X87_CX; }

#define CLEAR_X87_FLAGS { st_sw_cond = 0; }

/* Loads, stores, exchanges and arithmetic change only C1 (C0, C2 and C3 are
   "undefined" in the SDM; the hardware leaves them as they are). Compiled code
   relies on that: MSVC schedules such instructions between a compare and the
   fnstsw that reads its result ("fcom; fsub; fnstsw ax"). Only FPREM/FPREM1
   (quotient bits, C2) and the trigonometric instructions (C2) report more. */

#define X87_CMP(x, y)  { \
    if ( (x) < (y) ) { \
        st_sw_cond = X87_CF; \
    } else if ( (x) == (y) ) { \
        st_sw_cond = X87_ZF; \
    } else if ( (x) > (y) ) { \
        st_sw_cond = 0; \
    } else { \
        /* unordered (a NaN): C3, C2 and C0 are all set */ \
        st_sw_cond = X87_C3 | X87_C2 | X87_C0; \
    } \
}

#define ST(i) st[(st_top+i) & 7]
#define ST0 st[st_top]
#define ST1 ST(1)


#define PUSH_REGS { { CLEAR_X87_FLAG(X87_C1); st_top = (st_top + 7) & 7; } }
#define POP_REGS { st_top = (st_top + 1) & 7; CLEAR_X87_FLAG(X87_C1); }
#define POP2_REGS { st_top = (st_top + 2) & 7; CLEAR_X87_FLAG(X87_C1); }


// fpu instructions

EXTERNC void CCALL x87_fabs_void(CPU)
{
    ST0 = fabs(ST0);
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fadd_float(CPU, float_int num)
{
    ST0 += num.f;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fadd_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    num.low = num_low;
    num.high = num_high;
    ST0 += num.d;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fadd_st(CPU, int num)
{
    ST0 += ST(num);
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fadd_to_st(CPU, int num)
{
    ST(num) += ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_faddp_st(CPU, int num)
{
    ST(num) += ST0;
    POP_REGS;
}

EXTERNC void CCALL x87_fchs_void(CPU)
{
    ST0 = -ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fcom_float(CPU, float_int num)
{
    X87_CMP(ST0, num.f)
}

EXTERNC void CCALL x87_fcom_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    num.low = num_low;
    num.high = num_high;
    X87_CMP(ST0, num.d)
}

EXTERNC void CCALL x87_fcomp_float(CPU, float_int num)
{
    X87_CMP(ST0, num.f)
    POP_REGS;
}

EXTERNC void CCALL x87_fcomp_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    num.low = num_low;
    num.high = num_high;
    X87_CMP(ST0, num.d)
    POP_REGS;
}

/* FICOM, FICOMP: compare st0 with an integer (of 16 bits sign-extended, or 32 bits). */
EXTERNC void CCALL x87_ficom_int32(CPU, int32_t num)
{
    X87_CMP(ST0, (double)num)
}

EXTERNC void CCALL x87_ficomp_int32(CPU, int32_t num)
{
    X87_CMP(ST0, (double)num)
    POP_REGS;
}

EXTERNC void CCALL x87_fcos_void(CPU)
{
    ST0 = cos(ST0);
    CLEAR_X87_FLAG(X87_C1 | X87_C2);
}

EXTERNC void CCALL x87_fdiv_float(CPU, float_int num)
{
    ST0 /= num.f;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fdiv_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    num.low = num_low;
    num.high = num_high;
    ST0 /= num.d;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fdiv_st(CPU, int num)
{
    ST0 /= ST(num);
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fdiv_to_st(CPU, int num)
{
    ST(num) /= ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fdivp_st(CPU, int num)
{
    ST(num) /= ST0;
    POP_REGS;
}

EXTERNC void CCALL x87_fdivr_float(CPU, float_int num)
{
    ST0 = num.f / ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fdivr_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    num.low = num_low;
    num.high = num_high;
    ST0 = num.d / ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fdivr_st(CPU, int num)
{
    ST0 = ST(num) / ST0;
}

EXTERNC void CCALL x87_fdivr_to_st(CPU, int num)
{
    ST(num) = ST0 / ST(num);
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fdivrp_st(CPU, int num)
{
    ST(num) = ST0 / ST(num);
    POP_REGS;
}

EXTERNC void CCALL x87_fiadd_int32(CPU, int32_t num)
{
    ST0 += num;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fidiv_int32(CPU, int32_t num)
{
    ST0 /= num;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fidivr_int32(CPU, int32_t num)
{
    ST0 = num / ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fimul_int32(CPU, int32_t num)
{
    ST0 *= num;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fild_int32(CPU, int32_t num)
{
    PUSH_REGS;
    ST0 = num;
}

EXTERNC void CCALL x87_fild_int64(CPU, uint32_t num_low, uint32_t num_high)
{
    int_int num;

    num.low = num_low;
    num.high = num_high;
    PUSH_REGS;
    ST0 = (double)num.i;
    /* a double cannot hold every 64-bit integer, and FILD/FISTP of qwords is a copy idiom:
     * keep the integer too, so FISTP gives it back unchanged while the register is untouched */
    cpu->_st_i64[st_top] = num.i;
    cpu->_st_i64_valid |= 1u << st_top;
}

EXTERNC void CCALL x87_fninit_void(CPU)
{
    st_top = 0;
    st_sw_cond = 0;
    st_cw = 0x037f;
    cpu->_st_i64_valid = 0;
}

EXTERNC int32_t CCALL x87_fist_int32(CPU)
{
    double dval, orig;
    int32_t ival;

    switch ((st_cw >> X87_RC_SHIFT) & 3)
    {
    case 0: // Round to nearest (even)
        orig = ST0;
        dval = floor(orig);
        if (orig - dval > 0.5)
        {
            dval += 1.0;
        }
        else if (!(orig - dval < 0.5))
        {
            CLEAR_X87_FLAG(X87_C1);
            if ((dval < 2147483648.0) && (dval > -2147483648.0))
            {
                ival = (int32_t) dval;
                ival += ival & 1;
            }
            else
            {
                ival = (int32_t) 0x80000000;
            }
            return ival;
        }
        break;
    case 1: // Round down (toward -infinity)
        dval = floor(ST0);
        break;
    case 2: // Round up (toward +infinity)
        dval = ceil(ST0);
        break;
    case 3: // Round toward zero (Truncate)
        dval = trunc(ST0);
        break;
    }
    CLEAR_X87_FLAG(X87_C1);
    return ((dval < 2147483648.0) && (dval > -2147483648.0))?((int32_t) dval):((int32_t) 0x80000000);
}

EXTERNC int16_t CCALL x87_fist_int16(CPU)
{
    double dval, orig;
    int16_t ival;

    switch ((st_cw >> X87_RC_SHIFT) & 3)
    {
    case 0: // Round to nearest (even)
        orig = ST0;
        dval = floor(orig);
        if (orig - dval > 0.5)
        {
            dval += 1.0;
        }
        else if (!(orig - dval < 0.5))
        {
            CLEAR_X87_FLAG(X87_C1);
            if ((dval < 32768.0) && (dval > -32768.0))
            {
                ival = (int16_t) dval;
                ival += ival & 1;
            }
            else
            {
                ival = (int16_t) 0x8000;
            }
            return ival;
        }
        break;
    case 1: // Round down (toward -infinity)
        dval = floor(ST0);
        break;
    case 2: // Round up (toward +infinity)
        dval = ceil(ST0);
        break;
    case 3: // Round toward zero (Truncate)
        dval = trunc(ST0);
        break;
    }
    CLEAR_X87_FLAG(X87_C1);
    return ((dval < 32768.0) && (dval > -32768.0))?((int16_t) dval):((int16_t) 0x8000);
}

EXTERNC int16_t CCALL x87_fistp_int16(CPU)
{
    double dval, orig;
    int16_t ival;

    switch ((st_cw >> X87_RC_SHIFT) & 3)
    {
    case 0: // Round to nearest (even)
        orig = ST0;
        dval = floor(orig);
        if (orig - dval > 0.5)
        {
            dval += 1.0;
        }
        else if (!(orig - dval < 0.5))
        {
            POP_REGS;
            if ((dval < 32768.0) && (dval > -32768.0))
            {
                ival = (int16_t) dval;
                ival += ival & 1;
            }
            else
            {
                ival = (int16_t) 0x8000;
            }
            return ival;
        }
        break;
    case 1: // Round down (toward -infinity)
        dval = floor(ST0);
        break;
    case 2: // Round up (toward +infinity)
        dval = ceil(ST0);
        break;
    case 3: // Round toward zero (Truncate)
        dval = trunc(ST0);
        break;
    }
    POP_REGS;
    return ((dval < 32768.0) && (dval > -32768.0))?((int16_t) dval):((int16_t) 0x8000);
}

EXTERNC int32_t CCALL x87_fistp_int32(CPU)
{
    double dval, orig;
    int32_t ival;

    switch ((st_cw >> X87_RC_SHIFT) & 3)
    {
    case 0: // Round to nearest (even)
        orig = ST0;
        dval = floor(orig);
        if (orig - dval > 0.5)
        {
            dval += 1.0;
        }
        else if (!(orig - dval < 0.5))
        {
            POP_REGS;
            if ((dval < 2147483648.0) && (dval > -2147483648.0))
            {
                ival = (int32_t) dval;
                ival += ival & 1;
            }
            else
            {
                ival = (int32_t) 0x80000000;
            }
            return ival;
        }
        break;
    case 1: // Round down (toward -infinity)
        dval = floor(ST0);
        break;
    case 2: // Round up (toward +infinity)
        dval = ceil(ST0);
        break;
    case 3: // Round toward zero (Truncate)
        dval = trunc(ST0);
        break;
    }
    POP_REGS;
    return ((dval < 2147483648.0) && (dval > -2147483648.0))?((int32_t) dval):((int32_t) 0x80000000);
}

EXTERNC uint32_t CCALL x87_fistp_int64(CPU)
{
    double orig, dval;
    int64_t exact;
    int exact_valid;
#ifdef BIG_ENDIAN_BYTE_ORDER
    int_int uval;
    le_int *presult;
    #define ival uval.i
#else
    int64_t ival;
#endif

    orig = ST0;
    exact_valid = ((cpu->_st_i64_valid >> st_top) & 1) && ((double)cpu->_st_i64[st_top] == orig);
    exact = cpu->_st_i64[st_top];
    POP_REGS;

    if (exact_valid)
    {
#ifdef BIG_ENDIAN_BYTE_ORDER
        uval.i = exact;

        presult = (le_int *)&(st_result);

        presult->low = uval.low;
        presult->high = uval.high;

        return PTR2REG(presult);
#else
        st_result = exact;
        return PTR2REG(&(st_result));
#endif
    }

    if ((orig >= 9223372036854775808.0) || (orig <= -9223372036854775808.0))
    {
#ifdef BIG_ENDIAN_BYTE_ORDER
        uval.i = INT64_C(0x8000000000000000);

        presult = (le_int *)&(st_result);

        presult->low = uval.low;
        presult->high = uval.high;

        return PTR2REG(presult);
#else
        st_result = INT64_C(0x8000000000000000);
        return PTR2REG(&(st_result));
#endif
    }

    switch ((st_cw >> X87_RC_SHIFT) & 3)
    {
    case 0: // Round to nearest (even)
        dval = floor(orig);
        ival = (int64_t) dval;
        if (orig - dval > 0.5)
        {
            ival++;
        }
        else if (!(orig - dval < 0.5))
        {
            ival += ival & 1;
        }
        break;
    case 1: // Round down (toward -infinity)
        ival = (int64_t) floor(orig);
        break;
    case 2: // Round up (toward +infinity)
        ival = (int64_t) ceil(orig);
        break;
    case 3: // Round toward zero (Truncate)
        ival = (int64_t) trunc(orig);
        break;
    }

#ifdef BIG_ENDIAN_BYTE_ORDER
    #undef ival

    presult = (le_int *)&(st_result);

    presult->low = uval.low;
    presult->high = uval.high;

    return PTR2REG(presult);
#else
    st_result = ival;
    return PTR2REG(&(st_result));
#endif
}

EXTERNC void CCALL x87_fisub_int32(CPU, int32_t num)
{
    ST0 -= num;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fisubr_int32(CPU, int32_t num)
{
    ST0 = num - ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fld_float(CPU, float_int num)
{
    PUSH_REGS;
    ST0 = num.f;
}

EXTERNC void CCALL x87_fld_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int *pst0;

    PUSH_REGS;
    pst0 = (double_int *) &(ST0);
    pst0->low = num_low;
    pst0->high = num_high;
}

/* 80-bit extended precision (tword) load/store.
   The emulated x87 register file is made of 64-bit doubles, so the 80-bit format
   is converted on the way in and out -- the extra 11 mantissa bits and the wider
   exponent range are lost, exactly as they are for every other value this
   emulation keeps in a double. Memory is accessed byte by byte: tword operands
   have a 10-byte stride and are therefore routinely unaligned. */

EXTERNC void CCALL x87_fld_ldouble(CPU, const uint8_t *state)
{
    double_int *pst0;
    uint64_t mantissa, dbits;
    uint32_t sign;
    int32_t exponent;

    mantissa = ((uint64_t)state[0])
             | (((uint64_t)state[1]) << 8)
             | (((uint64_t)state[2]) << 16)
             | (((uint64_t)state[3]) << 24)
             | (((uint64_t)state[4]) << 32)
             | (((uint64_t)state[5]) << 40)
             | (((uint64_t)state[6]) << 48)
             | (((uint64_t)state[7]) << 56);
    exponent = ((int32_t)state[8]) | (((int32_t)state[9]) << 8);

    sign = (exponent & 0x8000) ? UINT32_C(0x80000000) : 0;
    exponent &= 0x7fff;

    if (exponent == 0x7fff)
    {
        /* infinity or NaN -- keep the payload, use the double's maximum exponent */
        dbits = ((uint64_t)(UINT32_C(0x7ff) | (sign >> 20)) << 52)
              | ((mantissa >> 11) & UINT64_C(0x000fffffffffffff));
    }
    else if (mantissa == 0)
    {
        dbits = ((uint64_t)sign) << 32;
    }
    else
    {
        /* a zero exponent with a non-zero mantissa is an 80-bit subnormal; its
           true exponent is the one that a stored exponent of 1 encodes */
        if (exponent == 0) exponent = 1;

        exponent += 1023 - 16383;

        if (exponent >= 0x7ff)
        {
            /* too large for a double -- infinity */
            dbits = (uint64_t)(UINT32_C(0x7ff) | (sign >> 20)) << 52;
        }
        else if (exponent <= 0)
        {
            /* subnormal in double precision, or underflow to zero */
            int shift = 12 - exponent;

            dbits = ((uint64_t)sign) << 32;
            if (shift < 64) dbits |= mantissa >> shift;
        }
        else
        {
            dbits = ((uint64_t)(((uint32_t)exponent) | (sign >> 20)) << 52)
                  | ((mantissa >> 11) & UINT64_C(0x000fffffffffffff));
        }
    }

    PUSH_REGS;
    pst0 = (double_int *) &(ST0);
    pst0->low = (uint32_t)dbits;
    pst0->high = (uint32_t)(dbits >> 32);
}

EXTERNC void CCALL x87_fld_st(CPU, int num)
{
    double newval;

    newval = ST(num);
    PUSH_REGS;
    ST0 = newval;
}

/* F2XM1: ST(0) = 2^ST(0) - 1 (the instruction is defined for |ST(0)|<=1). */
EXTERNC void CCALL x87_f2xm1_void(CPU)
{
    ST0 = exp2(ST0) - 1.0;
    CLEAR_X87_FLAG(X87_C1);
}

/* FLDL2E: push log2(e). */
EXTERNC void CCALL x87_fldl2e_void(CPU)
{
    PUSH_REGS;
    ST0 = const_l2e;
}

/* FLDL2T: push log2(10). */
EXTERNC void CCALL x87_fldl2t_void(CPU)
{
    PUSH_REGS;
    ST0 = const_l2t;
}

/* FINCSTP, FDECSTP: rotate the stack top (no register is freed or tagged). */
EXTERNC void CCALL x87_fincstp_void(CPU)
{
    st_top = (st_top + 1) & 7;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fdecstp_void(CPU)
{
    st_top = (st_top + 7) & 7;
    CLEAR_X87_FLAG(X87_C1);
}

/* FLDPI: push pi. */
EXTERNC void CCALL x87_fldpi_void(CPU)
{
    PUSH_REGS;
    ST0 = const_pi;
}

/* The condition codes of a completed FPREM/FPREM1: C0, C3 and C1 are the
   three low bits of the quotient's magnitude (Q2, Q1, Q0), C2 = 0. With a
   NaN result the hardware clears C2 and C1 and leaves C0 and C3. */
static inline void x87_set_quotient_flags(CPU, double result, unsigned int quotient)
{
    if (isnan(result))
    {
        CLEAR_X87_FLAG(X87_C1 | X87_C2);
    }
    else
    {
        st_sw_cond = ((quotient & 1) ? X87_C1 : 0) | ((quotient & 2) ? X87_C3 : 0) | ((quotient & 4) ? X87_C0 : 0);
    }
}

/* FPREM: ST(0) = ST(0) - ST(1)*trunc(ST(0)/ST(1)).  The real instruction
   may stop early and report that in C2; this always completes, so C2 ends up
   cleared, which is what the "reduction complete" case looks like. remquo
   gives the low bits of the quotient rounded to nearest; when that rounding
   went away from zero, the truncated quotient is one less. */
EXTERNC void CCALL x87_fprem_void(CPU)
{
    double result, nearest;
    int quotient;

    result = fmod(ST0, ST1);
    nearest = remquo(ST0, ST1, &quotient);
    quotient = (quotient < 0) ? -quotient : quotient;
    if (nearest != result) quotient--;
    ST0 = result;
    x87_set_quotient_flags(cpu, result, (unsigned int)quotient);
}

/* FPREM1: IEEE remainder, ST(0) = ST(0) rem ST(1), stack unchanged.  Like
   FPREM above this always completes, so C2 ends up cleared. */
EXTERNC void CCALL x87_fprem1_void(CPU)
{
    double result;
    int quotient;

    result = remquo(ST0, ST1, &quotient);
    quotient = (quotient < 0) ? -quotient : quotient;
    ST0 = result;
    x87_set_quotient_flags(cpu, result, (unsigned int)quotient);
}

/* FSCALE: ST(0) = ST(0) * 2^trunc(ST(1)). */
EXTERNC void CCALL x87_fscale_void(CPU)
{
    double n;

    n = ST1;
    n = (n < 0.0) ? ceil(n) : floor(n);
    ST0 = ldexp(ST0, (int) n);
    CLEAR_X87_FLAG(X87_C1);
}

/* FTST: compare ST(0) with 0.0. */
EXTERNC void CCALL x87_ftst_void(CPU)
{
    X87_CMP(ST0, const_0_0)
}

/* FXAM: C3/C2/C0 = class of ST(0) and C1 = its sign (Intel SDM table 3-42).
   The register tag is not modelled, so "empty" is never reported. */
EXTERNC void CCALL x87_fxam_void(CPU)
{
    double value;
    uint32_t cond;

    value = ST0;

    if (isnan(value))          cond = X87_C0;                  /* NaN */
    else if (isinf(value))     cond = X87_C0 | X87_C2;         /* infinity */
    else if (value == 0.0)     cond = X87_C3;                  /* zero */
    else if (!isnormal(value)) cond = X87_C3 | X87_C2;         /* denormal */
    else                       cond = X87_C2;                  /* normal */

    if (signbit(value)) cond |= X87_C1;

    st_sw_cond = cond;
}

EXTERNC void CCALL x87_fld1_void(CPU)
{
    PUSH_REGS;
    ST0 = const_1_0;
}

EXTERNC void CCALL x87_fldlg2_void(CPU)
{
    PUSH_REGS;
    ST0 = const_lg2;
}

EXTERNC void CCALL x87_fldln2_void(CPU)
{
    PUSH_REGS;
    ST0 = const_ln2;
}

EXTERNC void CCALL x87_fldz_void(CPU)
{
    PUSH_REGS;
    ST0 = const_0_0;
}

EXTERNC void CCALL x87_fldcw_uint16(CPU, uint32_t new_cw)
{
    st_cw = new_cw & 0xffff;
}

EXTERNC void CCALL x87_fmul_float(CPU, float_int num)
{
    ST0 *= num.f;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fmul_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    num.low = num_low;
    num.high = num_high;
    ST0 *= num.d;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fmul_st(CPU, int num)
{
    ST0 *= ST(num);
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fmul_to_st(CPU, int num)
{
    ST(num) *= ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fmulp_st(CPU, int num)
{
    ST(num) *= ST0;
    POP_REGS;
}

EXTERNC void CCALL x87_fptan_void(CPU)
{
    ST0 = tan(ST0);
    PUSH_REGS;
    ST0 = const_1_0;
    CLEAR_X87_FLAG(X87_C1 | X87_C2);
}

/* FSINCOS: ST(0) <- sin(x), then push cos(x), so ST(0)=cos, ST(1)=sin. */
EXTERNC void CCALL x87_fsincos_void(CPU)
{
    double x = ST0;
    ST0 = sin(x);
    PUSH_REGS;
    ST0 = cos(x);
    CLEAR_X87_FLAG(X87_C1 | X87_C2);
}

EXTERNC void CCALL x87_frstor_void(CPU, const uint8_t *state)
{
    uint32_t sw;
    int index;
    double_int value;
    int_int mantissa;
    int32_t exponent;
    uint32_t sign;

    st_cw = *(uint32_t *)(state) & 0xffff;
    sw = *(uint32_t *)(state + 4);
    st_top = (sw >> 11) & 7;
    st_sw_cond = sw & X87_CX;

    for (index = 0; index <= 7; index++)
    {
        mantissa.low = *(uint32_t *)(state + 28 + index * 10);
        mantissa.high = *(uint32_t *)(state + 32 + index * 10);
        exponent = *(uint16_t *)(state + 36 + index * 10);

        mantissa.i = (mantissa.i >> 11) & UINT64_C(0x000fffffffffffff);
        sign = (uint32_t)(exponent & 0x8000) << 16;
        exponent = (int32_t)(exponent & 0x7fff) + 1023 - 16383; // adjust bias
        if (exponent >= 2048) exponent = 2047;
        else if (exponent < 0) exponent = 0;

        value.low = mantissa.low;
        value.high = mantissa.high | (exponent << 20) | sign;

        ST(index) = value.d;
    }
}

EXTERNC void CCALL x87_fnsave_void(CPU, uint8_t *state)
{
    int index;
    double_int value;
    int_int mantissa;
    uint32_t exponent, sign;

    *(uint32_t *)(state) = st_cw;
    *(uint32_t *)(state + 4) = st_sw_cond | (st_top << 11);
    *(uint32_t *)(state + 8) = 0;

    for (index = 0; index <= 7; index++)
    {
        value.d = ST(index);

        mantissa.low = value.low;
        mantissa.high = value.high;

        mantissa.i = (mantissa.i & UINT64_C(0x000fffffffffffff)) << 11;
        exponent = (value.high >> 20) & 0x07ff;
        sign = (value.high >> 16) & 0x8000;

        if (value.d != 0)
        {
            mantissa.i |= UINT64_C(0x8000000000000000);
            exponent = exponent + 16383 - 1023; // adjust bias
        }

        *(uint32_t *)(state + 28 + index * 10) = mantissa.low;
        *(uint32_t *)(state + 32 + index * 10) = mantissa.high;
        *(uint16_t *)(state + 36 + index * 10) = exponent | sign;
    }

    st_top = 0;
    st_sw_cond = 0;
    st_cw = 0x037f;
}

EXTERNC void CCALL x87_fldenv_void(CPU, const uint8_t *state)
{
    uint32_t sw;

    st_cw = *(uint32_t *)(state) & 0xffff;
    sw = *(uint32_t *)(state + 4);
    st_top = (sw >> 11) & 7;
    st_sw_cond = sw & X87_CX;
}

EXTERNC void CCALL x87_fnstenv_void(CPU, uint8_t *state)
{
    *(uint32_t *)(state) = st_cw;
    *(uint32_t *)(state + 4) = st_sw_cond | (st_top << 11);
    *(uint32_t *)(state + 8) = 0;

    // fnstenv masks all exceptions after storing the environment
    st_cw |= 0x3f;
}

EXTERNC void CCALL x87_fsin_void(CPU)
{
    ST0 = sin(ST0);
    CLEAR_X87_FLAG(X87_C1 | X87_C2);
}

EXTERNC void CCALL x87_fsqrt_void(CPU)
{
    ST0 = sqrt(ST0);
}

EXTERNC int32_t CCALL x87_fst_float(CPU)
{
    float_int ret;

    CLEAR_X87_FLAG(X87_C1);
    ret.f = (float)ST0;

    return ret.i;
}

EXTERNC uint32_t CCALL x87_fst_double(CPU)
{
#ifdef BIG_ENDIAN_FLOAT_WORD_ORDER
    double_int *pst0;
    le_int *presult;

    CLEAR_X87_FLAG(X87_C1);
    pst0 = (double_int *)&(ST0);
    presult = (le_int *)&(st_result);

    presult->low = pst0->low;
    presult->high = pst0->high;

    return PTR2REG(presult);
#else
    void *presult;

    CLEAR_X87_FLAG(X87_C1);
    presult = &(ST0);

    return PTR2REG(presult);
#endif
}

EXTERNC void CCALL x87_fst_st(CPU, int num)
{
    CLEAR_X87_FLAG(X87_C1);
    ST(num) = ST0;
}

EXTERNC int32_t CCALL x87_fstp_float(CPU)
{
    float_int ret;

    ret.f = (float)ST0;
    POP_REGS;
    return ret.i;
}

EXTERNC uint32_t CCALL x87_fstp_double(CPU)
{
#ifdef BIG_ENDIAN_FLOAT_WORD_ORDER
    double_int *pst0;
    le_int *presult;

    pst0 = (double_int *)&(ST0);
    presult = (le_int *)&(st_result);

    presult->low = pst0->low;
    presult->high = pst0->high;

    POP_REGS;
    return PTR2REG(presult);
#else
    void *presult;

    presult = &(ST0);
    POP_REGS;
    return PTR2REG(presult);
#endif
}

EXTERNC void CCALL x87_fstp_ldouble(CPU, uint8_t *state)
{
    const double_int *pst0;
    uint64_t mantissa, dbits;
    uint32_t exponent, sign;

    pst0 = (const double_int *) &(ST0);
    dbits = (((uint64_t)pst0->high) << 32) | pst0->low;

    sign = (uint32_t)(dbits >> 48) & 0x8000;
    exponent = (uint32_t)(dbits >> 52) & 0x7ff;
    mantissa = dbits & UINT64_C(0x000fffffffffffff);

    if (exponent == 0x7ff)
    {
        /* infinity or NaN -- the 80-bit format stores the integer bit explicitly */
        mantissa = (mantissa << 11) | UINT64_C(0x8000000000000000);
        exponent = 0x7fff;
    }
    else if (exponent == 0)
    {
        if (mantissa != 0)
        {
            /* subnormal double -- the 80-bit exponent range is wide enough to
               hold it as a normal number, so normalize it */
            uint32_t shift;

            for (shift = 0; (mantissa & UINT64_C(0x8000000000000000)) == 0; shift++)
            {
                mantissa <<= 1;
            }
            exponent = 15372 - shift;
        }
        /* else: +-0, stored as a zero exponent and a zero mantissa */
    }
    else
    {
        mantissa = (mantissa << 11) | UINT64_C(0x8000000000000000);
        exponent = exponent + 16383 - 1023;
    }

    exponent |= sign;

    state[0] = (uint8_t)mantissa;
    state[1] = (uint8_t)(mantissa >> 8);
    state[2] = (uint8_t)(mantissa >> 16);
    state[3] = (uint8_t)(mantissa >> 24);
    state[4] = (uint8_t)(mantissa >> 32);
    state[5] = (uint8_t)(mantissa >> 40);
    state[6] = (uint8_t)(mantissa >> 48);
    state[7] = (uint8_t)(mantissa >> 56);
    state[8] = (uint8_t)exponent;
    state[9] = (uint8_t)(exponent >> 8);

    POP_REGS;
}

/* FISTTP (SSE3): FISTP that truncates, whatever the rounding control */
EXTERNC int16_t CCALL x87_fisttp_int16(CPU)
{
    uint32_t cw;
    int16_t ival;

    cw = st_cw;
    st_cw |= 3 << X87_RC_SHIFT;
    ival = x87_fistp_int16(cpu);
    st_cw = cw;
    return ival;
}

EXTERNC int32_t CCALL x87_fisttp_int32(CPU)
{
    uint32_t cw;
    int32_t ival;

    cw = st_cw;
    st_cw |= 3 << X87_RC_SHIFT;
    ival = x87_fistp_int32(cpu);
    st_cw = cw;
    return ival;
}

EXTERNC uint32_t CCALL x87_fisttp_int64(CPU)
{
    uint32_t cw, res;

    cw = st_cw;
    st_cw |= 3 << X87_RC_SHIFT;
    res = x87_fistp_int64(cpu);
    st_cw = cw;
    return res;
}

/* FBLD: pushes the 18-digit packed BCD number at state (bytes 0-8: two digits each, the low
 * digit in the low nibble, byte 0 the least significant; byte 9: the sign in bit 7) */
EXTERNC void CCALL x87_fbld_bcd(CPU, const uint8_t *state)
{
    int64_t ival;
    int index;

    ival = 0;
    for (index = 8; index >= 0; index--)
    {
        ival = ival * 100 + (state[index] >> 4) * 10 + (state[index] & 0x0f);
    }

    PUSH_REGS;
    if (state[9] & 0x80)
    {
        ival = -ival;
        ST0 = (ival == 0) ? -0.0 : (double)ival;
    }
    else
    {
        ST0 = (double)ival;
    }
    /* as FILD of a qword: keep the integer too */
    cpu->_st_i64[st_top] = ival;
    cpu->_st_i64_valid |= 1u << st_top;
}

/* FBSTP: stores ST0 rounded by the rounding control as an 18-digit packed BCD number at
 * state and pops; a NaN or a number out of range is stored as the packed BCD indefinite */
EXTERNC void CCALL x87_fbstp_bcd(CPU, uint8_t *state)
{
    double orig, dval;
    uint64_t uval;
    int index, negative;

    orig = ST0;
    negative = signbit(orig) ? 1 : 0;

    if (((cpu->_st_i64_valid >> st_top) & 1) && ((double)cpu->_st_i64[st_top] == orig))
    {
        dval = (double)cpu->_st_i64[st_top];
        uval = (cpu->_st_i64[st_top] < 0) ? -(uint64_t)cpu->_st_i64[st_top] : (uint64_t)cpu->_st_i64[st_top];
    }
    else
    {
        switch ((st_cw >> X87_RC_SHIFT) & 3)
        {
        case 0: // Round to nearest (even)
            dval = floor(orig);
            if ((orig - dval > 0.5) || ((orig - dval == 0.5) && (fmod(dval, 2.0) != 0.0)))
            {
                dval += 1.0;
            }
            break;
        case 1: // Round down (toward -infinity)
            dval = floor(orig);
            break;
        case 2: // Round up (toward +infinity)
            dval = ceil(orig);
            break;
        default: // Round toward zero (Truncate)
            dval = trunc(orig);
            break;
        }
        uval = ((dval < 1e18) && (dval > -1e18)) ? (uint64_t)fabs(dval) : 0;
    }
    POP_REGS;

    if (!((dval < 1e18) && (dval > -1e18)) || (uval > UINT64_C(999999999999999999)))
    {
        for (index = 0; index < 7; index++)
        {
            state[index] = 0;
        }
        state[7] = 0xc0;
        state[8] = 0xff;
        state[9] = 0xff;
        return;
    }

    for (index = 0; index < 9; index++)
    {
        state[index] = (uint8_t)((uval % 10) | (((uval / 10) % 10) << 4));
        uval /= 100;
    }
    state[9] = negative ? 0x80 : 0;
}

EXTERNC void CCALL x87_fstp_st(CPU, int num)
{
    ST(num) = ST0;
    POP_REGS;
}

EXTERNC uint32_t CCALL x87_fnstcw_void(CPU)
{
    return st_cw;
}

EXTERNC uint32_t CCALL x87_fnstsw_void(CPU)
{
    return st_sw_cond | (st_top << 11);
}

EXTERNC void CCALL x87_fsub_float(CPU, float_int num)
{
    ST0 -= num.f;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fsub_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    num.low = num_low;
    num.high = num_high;
    ST0 -= num.d;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fsub_st(CPU, int num)
{
    ST0 -= ST(num);
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fsub_to_st(CPU, int num)
{
    ST(num) -= ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fsubp_st(CPU, int num)
{
    ST(num) -= ST0;
    POP_REGS;
}

EXTERNC void CCALL x87_fsubr_float(CPU, float_int num)
{
    ST0 = num.f - ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fsubr_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    num.low = num_low;
    num.high = num_high;
    ST0 = num.d - ST0;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fsubr_st(CPU, int num)
{
    ST0 = ST(num) - ST0;
}

EXTERNC void CCALL x87_fsubr_to_st(CPU, int num)
{
    ST(num) = ST0 - ST(num);
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fsubrp_st(CPU, int num)
{
    ST(num) = ST0 - ST(num);
    POP_REGS;
}

EXTERNC void CCALL x87_fucom_st(CPU, int num)
{
    X87_CMP(ST0, ST(num))
}

EXTERNC void CCALL x87_fucomp_st(CPU, int num)
{
    X87_CMP(ST0, ST(num))
    POP_REGS;
}

EXTERNC void CCALL x87_fucompp_void(CPU)
{
    X87_CMP(ST0, ST1)
    POP2_REGS;
}

EXTERNC void CCALL x87_fxch_st(CPU, int num)
{
    double tmpst;
    int64_t tmpi64;
    uint32_t bit0 = 1u << st_top, bit1 = 1u << ((st_top + num) & 7);
    uint32_t valid0 = cpu->_st_i64_valid & bit0, valid1 = cpu->_st_i64_valid & bit1;

    tmpst = ST0;
    ST0 = ST(num);
    ST(num) = tmpst;
    tmpi64 = cpu->_st_i64[st_top];
    cpu->_st_i64[st_top] = cpu->_st_i64[(st_top + num) & 7];
    cpu->_st_i64[(st_top + num) & 7] = tmpi64;
    cpu->_st_i64_valid = (cpu->_st_i64_valid & ~(bit0 | bit1)) | (valid1 ? bit0 : 0) | (valid0 ? bit1 : 0);
    CLEAR_X87_FLAG(X87_C1);
}

/* FCMOVcc: ST(0) = ST(num) when cond (the condition of EFLAGS, which SR
 * computes) is nonzero; C0, C2 and C3 stay. */
EXTERNC void CCALL x87_fcmov_st(CPU, int cond, int num)
{
    uint32_t bit0 = 1u << st_top, bit1 = 1u << ((st_top + num) & 7);

    CLEAR_X87_FLAG(X87_C1);
    if (!cond) return;
    ST0 = ST(num);
    cpu->_st_i64[st_top] = cpu->_st_i64[(st_top + num) & 7];
    cpu->_st_i64_valid = (cpu->_st_i64_valid & ~bit0) | ((cpu->_st_i64_valid & bit1) ? bit0 : 0);
}

/* FPATAN: ST(1) = atan2(ST(1), ST(0)), then pop. */
EXTERNC void CCALL x87_fpatan_void(CPU)
{
    ST1 = atan2(ST1, ST0);
    POP_REGS;
    CLEAR_X87_FLAG(X87_C1);
}

EXTERNC void CCALL x87_fyl2x_void(CPU)
{
    ST1 *= log2(ST0);
    POP_REGS;
}

/* FYL2XP1: st1 = st1 * log2(st0 + 1), pop (log1p keeps the precision of a small st0). */
EXTERNC void CCALL x87_fyl2xp1_void(CPU)
{
    ST1 *= log1p(ST0) * M_LOG2E;
    POP_REGS;
}


// math functions

// double acos(double x);
// x = ST0
// return value = ST0
EXTERNC void CCALL x87_facos_void(CPU)
{
    ST0 = acos(ST0);
}

// double asin(double x);
// x = ST0
// return value = ST0
EXTERNC void CCALL x87_fasin_void(CPU)
{
    ST0 = asin(ST0);
}

// double atan2(double y, double x);
//  - arc tangent of y/x
// y = ST0
// x = ST1
// return value = ST0
EXTERNC void CCALL x87_fatan2_void(CPU)
{
    ST1 = atan2(ST0, ST1);
    POP_REGS;
}

// double atan2(double y, double x);
//  - arc tangent of y/x
// y = ST1
// x = ST0
// return value = ST0
EXTERNC void CCALL x87_fatan2r_void(CPU)
{
    ST1 = atan2(ST1, ST0);
    POP_REGS;
}

// double log(double x);
// x = ST0
// return value = ST0
EXTERNC void CCALL x87_flog_void(CPU)
{
    ST0 = log(ST0);
}

// double log10(double x);
// x = ST0
// return value = ST0
EXTERNC void CCALL x87_flog10_void(CPU)
{
    ST0 = log10(ST0);
}

// double floor(double x);
// x = stack
// return value = ST0
EXTERNC void CCALL x87_floor_double(CPU, uint32_t num_low, uint32_t num_high)
{
    double_int num;

    PUSH_REGS;
    num.low = num_low;
    num.high = num_high;
    ST0 = floor(num.d);
}

// double fmod(double x, double y);
//  - the  floating-point remainder of dividing x by y
// x = ST0
// y = ST1
// return value = ST0
EXTERNC void CCALL x87_fmod_void(CPU)
{
    ST1 = fmod(ST0, ST1);
    POP_REGS;
}

// double fmod(double x, double y);
//  - the  floating-point remainder of dividing x by y
// x = ST1
// y = ST0
// return value = ST0
EXTERNC void CCALL x87_fmodr_void(CPU)
{
    ST1 = fmod(ST1, ST0);
    POP_REGS;
}

// double pow(double x, double y);
//  - the value of x raised to the power of y
// x = ST0
// y = ST1
// return value = ST0
EXTERNC void CCALL x87_fpow_void(CPU)
{
    ST1 = pow(ST0, ST1);
    POP_REGS;
}

// double pow(double x, double y);
//  - the value of x raised to the power of y
// x = ST1
// y = ST0
// return value = ST0
EXTERNC void CCALL x87_fpowr_void(CPU)
{
    ST1 = pow(ST1, ST0);
    POP_REGS;
}

/* FRNDINT: round ST(0) to an integer using the control word's RC field. */
EXTERNC void CCALL x87_frndint_void(CPU)
{
    double orig, dval;

    orig = ST0;
    switch ((st_cw >> X87_RC_SHIFT) & 3)
    {
    case 0: // Round to nearest (even)
        dval = floor(orig);
        if (orig - dval > 0.5)
        {
            dval += 1.0;
        }
        else if (!(orig - dval < 0.5))
        {
            if (fmod(dval, 2.0) != 0.0) dval += 1.0;
        }
        break;
    case 1: // Round down (toward -infinity)
        dval = floor(orig);
        break;
    case 2: // Round up (toward +infinity)
        dval = ceil(orig);
        break;
    default: // Round toward zero (truncate)
        dval = (orig < 0.0) ? ceil(orig) : floor(orig);
        break;
    }
    if (dval == 0.0) dval = copysign(0.0, orig);    // a zero keeps the sign of the operand
    ST0 = dval;
    CLEAR_X87_FLAG(X87_C1);
}

// double round(double x);
// x = ST0
// return value = ST0
EXTERNC void CCALL x87_fround_void(CPU)
{
    ST0 = round(ST0);
}

// double tan(double x);
// x = ST0
// return value = ST0
EXTERNC void CCALL x87_ftan_void(CPU)
{
    ST0 = tan(ST0);
}

// truncate toward zero
EXTERNC int32_t CCALL x87_ftol_int32(CPU)
{
#if defined(__SSE2__)
    int32_t result;

    result = _mm_cvttsd_si32(_mm_load1_pd(&(ST0)));
    POP_REGS;
    return result;
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    int32_t result;

    result = (int32_t)trunc(ST0);
    POP_REGS;
    return result;
#else
    const static double doublemagic = 6755399441055744.0; // 2^52 * 1.5

    double_int result;
    double num1, num2;

    num1 = ST0;
    POP_REGS;

    if (num1 < 0)
    {
        if (num1 <= -2147483648.0) return (int32_t) 0x80000000;

        result.d = num1 + doublemagic;  // fast conversion to int,
        num2 = (double)(int32_t)result.low; // result.low contains the result (rounded up or down)

        if (num2 < num1) // compare result with original value and if the result was rounded toward negative infinity, then increase result (truncate toward 0)
        {
            result.low++;
        }

        return (int32_t)result.low;
    }
    else
    {
        if (num1 >= 2147483648.0) return (int32_t) 0x80000000;

        result.d = num1 + doublemagic;  // fast conversion to int,
        if (0 > (int32_t)result.low) return (int32_t) 0x7fffffff;
        num2 = (double)(int32_t)result.low; // result.low contains the result (rounded up or down)

        if (num2 > num1) // compare result with original value and if the result was rounded toward positive infinity, then decrease result (truncate toward 0)
        {
            result.low--;
        }

        return (int32_t)result.low;
    }
#endif
}

// truncate toward zero
EXTERNC uint32_t CCALL x87_ftol_int64(CPU)
{
    double orig;

    orig = ST0;
    POP_REGS;

#ifdef BIG_ENDIAN_BYTE_ORDER
    int_int ret;
    le_int *presult;

    ret.i = ((orig < 9223372036854775808.0) && (orig > -9223372036854775808.0))?((int64_t) trunc(orig)):INT64_C(0x8000000000000000);

    presult = (le_int *)&(st_result);

    presult->low = ret.low;
    presult->high = ret.high;

    return PTR2REG(presult);
#else
    st_result = ((orig < 9223372036854775808.0) && (orig > -9223372036854775808.0))?((int64_t) trunc(orig)):INT64_C(0x8000000000000000);
    return PTR2REG(&(st_result));
#endif
}


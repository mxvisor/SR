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

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include "SR_defs.h"
#include "SR_vars.h"
#include "udis86_dep.h"

#undef DISPLAY_DISASSEMBLY



static const char *ll_regs_str[] = {
    "error",
    "eax",
    "ecx",
    "edx",
    "ebx",
    "esp",
    "ebp",
    "esi",
    "edi",
    "eflags",
    "tmpadr",
    "tmp0",
    "tmp1",
    "tmp2",
    "tmp3",
    "tmp4",
    "tmp5",
    "tmp6",
    "tmp7",
    "0"
};

enum ll_regs {
    LR_NONE,
    LR_EAX,
    LR_ECX,
    LR_EDX,
    LR_EBX,
    LR_ESP,
    LR_EBP,
    LR_ESI,
    LR_EDI,
    LR_EFLAGS,
    LR_TMPADR,
    LR_TMP0,
    LR_TMP1,
    LR_TMP2,
    LR_TMP3,
    LR_TMP4,
    LR_TMP5,
    LR_TMP6,
    LR_TMP7,
    LR_ZERO
};

static const enum ll_regs ll_regs_table[] = {
        LR_EAX,
        LR_ECX,
        LR_EDX,
        LR_EBX,
        LR_ESP,
        LR_EBP,
        LR_ESI,
        LR_EDI
};

static char *pOutput;
static uint_fast32_t Tflags_to_write;

// self_modifying_code (SR.cfg): the operands of the current instruction that the program writes
static fixup_data smc_fixup[3];         // a fixup to the operand's bytes in the instruction (named smc_<address>[n])
static int smc_disp[3];                 // the operand is a displacement: the address adds the value of the copy


/*
#define X86REGSTR(x) SR_ud_reg_name(x)
#define X87REGNUM(x) ((x) - UD_R_ST0)
#define LLREGSTR(x) ll_regs_str[(x)]

#define X86322LLREG(x) ll_regs_table[(x) - UD_R_EAX]
#define X86162LLREG(x) ll_regs_table[(x) - UD_R_AX]
#define X868L2LLREG(x) ll_regs_table[(x) - UD_R_AL]
#define X868H2LLREG(x) ll_regs_table[(x) - UD_R_AH]

#define X862LLREG(x) ( \
    ((x) >= UD_R_EAX && (x) <= UD_R_EDI)?(X86322LLREG(x)):( \
    ((x) >= UD_R_AX && (x) <= UD_R_DI)?(X86162LLREG(x)):( \
    ((x) >= UD_R_AL && (x) <= UD_R_BL)?(X868L2LLREG(x)):( \
    ((x) >= UD_R_AH && (x) <= UD_R_BH)?(X868H2LLREG(x)):( \
    LR_NONE \
    )))) \
)

#define X862LLSTR(x) LLREGSTR(X862LLREG(x))
*/


static INLINE const char *x86regstr(enum ud_type reg) PURE_FUNCTION;
static INLINE int x87regnum(enum ud_type reg) CONST_FUNCTION;
static INLINE const char *llregstr(enum ll_regs reg) PURE_FUNCTION;

static INLINE enum ll_regs x86322llreg(enum ud_type reg) PURE_FUNCTION;
static INLINE enum ll_regs x86162llreg(enum ud_type reg) PURE_FUNCTION;
static INLINE enum ll_regs x868l2llreg(enum ud_type reg) PURE_FUNCTION;
static INLINE enum ll_regs x868h2llreg(enum ud_type reg) PURE_FUNCTION;

static INLINE enum ll_regs x862llreg(enum ud_type reg) PURE_FUNCTION;
static INLINE const char *x862llstr(enum ud_type reg) PURE_FUNCTION;

static INLINE int lltempreg(enum ll_regs reg) CONST_FUNCTION;

static INLINE const char *x86regstr(enum ud_type reg) { return SR_ud_reg_name(reg); }
static INLINE int x87regnum(enum ud_type reg) { return reg - UD_R_ST0; }
static INLINE const char *llregstr(enum ll_regs reg) { return ll_regs_str[reg]; }

static INLINE enum ll_regs x86322llreg(enum ud_type reg) { return ll_regs_table[reg - UD_R_EAX]; }
static INLINE enum ll_regs x86162llreg(enum ud_type reg) { return ll_regs_table[reg - UD_R_AX]; }
static INLINE enum ll_regs x868l2llreg(enum ud_type reg) { return ll_regs_table[reg - UD_R_AL]; }
static INLINE enum ll_regs x868h2llreg(enum ud_type reg) { return ll_regs_table[reg - UD_R_AH]; }

static INLINE enum ll_regs x862llreg(enum ud_type reg)
{
    return (reg >= UD_R_EAX && reg <= UD_R_EDI)?( ll_regs_table[reg - UD_R_EAX] ):(
           (reg >= UD_R_AX && reg <= UD_R_DI)?( ll_regs_table[reg - UD_R_AX] ):(
           (reg >= UD_R_AL && reg <= UD_R_BL)?( ll_regs_table[reg - UD_R_AL] ):(
           (reg >= UD_R_AH && reg <= UD_R_BH)?( ll_regs_table[reg - UD_R_AH] ):(
           LR_NONE
           ))));
}
static INLINE const char *x862llstr(enum ud_type reg) { return ll_regs_str[x862llreg(reg)]; }

static INLINE int lltempreg(enum ll_regs reg) { return 0x0001fc00 & (1 << ( (unsigned int) reg) ); }

#define X86REGSTR(x) x86regstr(x)
#define X87REGNUM(x) x87regnum(x)
#define LLREGSTR(x) llregstr(x)

#define X86322LLREG(x) x86322llreg(x)
#define X86162LLREG(x) x86162llreg(x)
#define X868L2LLREG(x) x868l2llreg(x)
#define X868H2LLREG(x) x868h2llreg(x)

#define X862LLREG(x) x862llreg(x)
#define X862LLSTR(x) x862llstr(x)

#define LLTEMPREG(x) lltempreg(x)

#define LR_MASK(x) (1u << (x))

/* A helper given a register it trashes (// trashes ...), as its destination
 * or a source, would give wrong code without a word: the result of cmps* in
 * tmp3, which the add helpers trash (stage 80.M.3). It says so on stderr and
 * sets llasm_register_error instead, and the instruction fails (error 8). */
static int llasm_register_error;

static void SR_llasm_check_trashed(const char *helper, unsigned int trashed, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2)
{
    static const char *const what[3] = { "destination", "first source", "second source" };
    enum ll_regs regs[3];
    int index;

    regs[0] = dst;
    regs[1] = src1;
    regs[2] = src2;

    for (index = 0; index < 3; index++)
    {
        if ((regs[index] != LR_NONE) && (trashed & LR_MASK(regs[index])))
        {
            fprintf(stderr, "Error: %s: the %s is %s, which it trashes\n", helper, what[index], LLREGSTR(regs[index]));
            llasm_register_error = 1;
        }
    }
}

enum madr_address_mode {
    MADR_REG      = 0,
    MADR_WRITE    = 1,
    MADR_READ     = 2,
    MADR_RW       = 3
};

enum extend_mode {
    ZERO_EXTEND = 0,
    SIGN_EXTEND = 1
};

enum halfword_read_mode {
    READ16TO16     = 0,
    READ16TO32SIGN = 1,
    READ16TO32ZERO = 2
};

enum byte_read_mode {
    READ8TO8LOW   = 0,
    READ8TO8HIGH  = 1,
    READ8TO16SIGN = 2,
    READ8TO16ZERO = 3,
    READ8TO32SIGN = 4,
    READ8TO32ZERO = 5
};

enum byte_write_mode {
    WRITE8LOW  = 0,
    WRITE8HIGH = 1
};

struct madr_result {
    char madr[64];
    int align;
    enum ll_regs memreg;
};

static void SR_get_fixup_label(char *cResult, const fixup_data *fixup, const extrn_data *extrn)
{
    char cLabel[32];
    int *label_value;
    output_data *output;
    uint_fast32_t sec, ofs;

    if (extrn != NULL)
    {
        strcpy(cResult, extrn->proc);
        return;
    }

    if (smc_count != 0 && fixup->tofs > 0)
    {
        const smc_data *smc;

        smc = SR_smc_find(fixup->tsec, (uint_fast32_t) fixup->tofs);
        if (smc != NULL && smc->ofs != (uint_fast32_t) fixup->tofs)
        {
            sprintf(cResult, "smc_%X[%i]", (unsigned int)(section[smc->sec].start + smc->ofs), (int)(fixup->tofs - smc->ofs));
            return;
        }
    }

    // locate label
    label_value = section_label_list_FindEntryEqual(fixup->tsec, fixup->tofs);

    sec = fixup->tsec;
    if (label_value != NULL)
    {
        if (SR_get_section_reladr(section[fixup->tsec].start + fixup->tofs + *label_value, &sec, &ofs))
        {
            output = section_output_list_FindEntryEqualOrLower(sec, ofs);
        }
        else output = NULL;
    }
    else if (fixup->tofs >= 0)
    {
        output = section_output_list_FindEntryEqualOrLower(fixup->tsec, fixup->tofs);
    }
    else
    {
        output = section_output_list_FindEntryEqualOrHigher(fixup->tsec, 0);
    }

    // set label to target address
    if (output != NULL)
    {
        output->has_label = 1;
        ofs = output->ofs;
    }
    else
    {
        sec = fixup->tsec;
        ofs = fixup->tofs;
    }

    // print label to string
    SR_get_label(cLabel, section[sec].start + ofs);

    if (fixup->type == FT_NORMAL && section[fixup->tsec].type == ST_CODE &&
        SR_is_guest_address_base((uint32_t)(section[fixup->tsec].start + fixup->tofs)))
    {
        // a number of the original program, not a code pointer
        sprintf(cResult, "0x%x", (unsigned int)(section[fixup->tsec].start + fixup->tofs));
    }
    else if ((sec == fixup->tsec) && (ofs == fixup->tofs))
    {
        strcpy(cResult, cLabel);
    }
    else
    {
        sprintf(cResult, "%s[%i]", cLabel, (int)((section[fixup->tsec].start + fixup->tofs) - (section[sec].start + ofs)));
    }

}

static void SR_add_label(unsigned int Entry, uint_fast32_t offset)
{
    output_data *output;

    output = section_output_list_FindEntryEqual(Entry, offset);
    if (output != NULL)
    {
        output->has_label = 1;
    }
}

static void SR_disassemble_find_distance(unsigned int Entry, const output_data *base_output, int_fast32_t *distance, int *distalign)
{
    const output_data *output, *output2;
    int cont;

    output = base_output;
    output2 = base_output;

    if (output != NULL)
    {
        if (output->align || output->type == OT_INSTRUCTION)
        {
            cont = 0;
        }
        else
        {
            cont = 1;
        }
    }
    else
    {
        cont = 0;
    }

    while (cont)
    {
        output2 = output;
        output = section_output_list_FindEntryLower(Entry, output2->ofs);

        if (output != NULL)
        {
            if (output->align || output->type == OT_INSTRUCTION)
            {
                cont = 0;
            }
            else
            {
                cont = 1;
            }
        }
        else
        {
            cont = 0;
        }
    }

    if (output == NULL) output = output2;

    if (output->type == OT_INSTRUCTION)
    {
        *distance = (base_output->ofs - (output->ofs + output->len + 1));
        *distalign = 4;
    }
    else
    {
        *distance = (base_output->ofs - output->ofs);
        *distalign = (output->align)?(output->align):1;
    }
}

static void r16_address(char *r16_out, const char *dst, const ud_operand_t *op);

// trashes LR_TMPADR, LR_TMP5
static void SR_disassemble_get_memory_address(char *ostr, enum ll_regs madrreg, const ud_operand_t *op, const fixup_data *fixup, const extrn_data *extrn, enum ud_type reg, enum madr_address_mode mode, struct madr_result *result)
{
    /*
        mode:
            0 = MADR_REG   - always put memory address into madrreg register
            1 = MADR_WRITE - instruction is writing to memory
            2 = MADR_READ  - instruction is reading from memory
            3 = MADR_RW    - instruction is reading from memory and writing to memory - in case of register overwrite, put memory address into madrreg register

        result->align:
             1 - address is divisible by 1 (address modulo 4 is 0 or 1 or 2 or 3)
             2 - address is divisible by 2 (address modulo 4 is 0 or 2)
             4 - address is divisible by 4 (address modulo 4 is 0)
            -1 - address modulo 4 is 1
            -2 - address modulo 4 is 2
            -3 - address modulo 4 is 3
    */

    char cFixupLabel[64];
    char *address_str;
    int *label_value;
    output_data *output;
    int use_madrreg, first, lshift, numop, regalign, distalign, reg1_dword_align, reg2_dword_align;
    int_fast32_t distance;
    int32_t displacement;
    uint_fast32_t sec, ofs;
    int smc_operand, smc_load;

    // self_modifying_code: the fixup names the copy of a written operand; a written displacement is loaded from it
    smc_operand = 0;
    smc_load = 0;
    if (fixup != NULL && extrn == NULL && smc_count != 0 && fixup->tofs > 0)
    {
        const smc_data *smc;

        smc = SR_smc_find(fixup->tsec, (uint_fast32_t) fixup->tofs);
        if (smc != NULL && smc->ofs != (uint_fast32_t) fixup->tofs)
        {
            smc_operand = 1;
            if (fixup >= &(smc_fixup[0]) && fixup <= &(smc_fixup[2]) && smc_disp[fixup - &(smc_fixup[0])]) smc_load = 1;
        }
    }

    if (esp_dword_aligned)
    {
        reg1_dword_align = (int) UD_R_ESP;
        reg2_dword_align = (ebp_dword_aligned)?((int) UD_R_EBP):-1;
    }
    else
    {
        reg1_dword_align = (ebp_dword_aligned)?((int) UD_R_EBP):-1;
        reg2_dword_align = -1;
    }

#define DWORD_ALIGN(x) ( (((int) (x)) == reg1_dword_align) || (((int) (x)) == reg2_dword_align) )

    ostr += strlen(ostr);

#define ADD_OSTR(x, ...) { sprintf(address_str, x, __VA_ARGS__); address_str += strlen(address_str); }
#define ADD_OSTR0(x) { strcpy(address_str, x); address_str += strlen(address_str); }


    result->madr[0] = 0;
    result->align = 1;
    result->memreg = LR_NONE;

    if (mode != MADR_REG && op->size != 8 && op->size != 16 && op->size != 32 && op->size != 64)
    {
        fprintf(stderr, "Error: address size error: %i\n", op->size);
        return;
    }

    // 16-bit code (a real-mode input): the base of the segment plus the 16-bit offset
    if (real_mode)
    {
        r16_address(ostr, LLREGSTR(madrreg), op);
        sprintf(result->madr, "%s", LLREGSTR(madrreg));
        result->memreg = madrreg;
        result->align = 1;
        return;
    }

    // read displacement
    if (fixup == NULL)
    {
        if (op->offset == 8)
        {
            displacement = (int32_t) op->lval.sbyte;
        }
        else if (op->offset == 32)
        {
            displacement = (int32_t) op->lval.udword;
        }
        else if (op->offset == 0)
        {
            displacement = 0;
        }
        else
        {
            fprintf(stderr, "Error: address displacement error: %i\n", op->offset);
            return;
        }
    }
    else displacement = 0;

    if (op->scale == 0 || op->scale == 1) lshift = 0;
    else if (op->scale == 2) lshift = 1;
    else if (op->scale == 4) lshift = 2;
    else if (op->scale == 8) lshift = 3;
    else
    {
        fprintf(stderr, "Error: address scale error: %i\n", op->scale);
        return;
    }

    // check dst register
    if (mode == MADR_RW)
    {
        if (reg >= UD_R_AX && reg <= UD_R_DI)
        {
            reg = (enum ud_type) (reg + UD_R_EAX - UD_R_AX);
        }
        else if (reg >= UD_R_AL && reg <= UD_R_BL)
        {
            reg = (enum ud_type) (reg + UD_R_EAX - UD_R_AL);
        }
        else if (reg >= UD_R_AH && reg <= UD_R_BH)
        {
            reg = (enum ud_type) (reg + UD_R_EAX - UD_R_AH);
        }

        if ( (op->base && op->base == reg) ||
             (op->index && op->index == reg) )
        {
            mode = MADR_REG;
        }
    }

    use_madrreg = 1;

    // try direct access
    if (mode != MADR_REG)
    {
        if (op->base)
        {
            if (op->index == UD_NONE && fixup == NULL && displacement == 0)
            {
                result->align = (DWORD_ALIGN(op->base))?4:1;
                result->memreg = X862LLREG(op->base);
                sprintf(result->madr, "%s", X86REGSTR(op->base));
                return;
            }
        }
        else if (op->index)
        {
            if (lshift == 0 && fixup == NULL && displacement == 0)
            {
                result->align = (DWORD_ALIGN(op->index))?4:1;
                result->memreg = X862LLREG(op->index);
                sprintf(result->madr, "%s", X86REGSTR(op->index));
                return;
            }
        }
        else if (fixup != NULL && !smc_load)
        {
            if ((op->size == 8) || (op->size == 16) || (op->size == 32))
            {
                use_madrreg = 0;
            }
        }
    }

    if (use_madrreg)
    {
        sprintf(result->madr, "%s", LLREGSTR(madrreg));
        result->memreg = madrreg;

        address_str = ostr;
    }
    else
    {
        address_str = &(result->madr[0]);
    }



    numop = ( (op->base)?1:0 ) + ( (op->index)?1:0 );
    first = 1;

    // calculate register alignment
    if (numop == 2)
    {
        if (lshift == 0)
        {
            regalign = (DWORD_ALIGN(op->base) && DWORD_ALIGN(op->index))?4:( (op->base == op->index)?2:1 );
        }
        else
        {
            regalign = (DWORD_ALIGN(op->base))?( ( DWORD_ALIGN(op->index) || (lshift > 1) )?4:2 ):1;
        }
    }
    else if (op->base)
    {
        regalign = (DWORD_ALIGN(op->base))?4:1;
    }
    else if (op->index)
    {
        if (lshift == 0)
        {
            regalign = (DWORD_ALIGN(op->index))?4:1;
        }
        else
        {
            regalign = ( DWORD_ALIGN(op->index) || (lshift > 1) )?4:2;
        }
    }
    else
    {
        regalign = 4;
    }

    if (fixup != NULL)
    {
        if (smc_operand)
        {
            // the copy of an instruction's bytes: no alignment known
            result->align = 1;
        }
        else if (extrn == NULL)
        {
            if (section[fixup->tsec].type == ST_CODE)
            {
                // locate label
                label_value = section_label_list_FindEntryEqual(fixup->tsec, fixup->tofs);

                sec = fixup->tsec;
                if (label_value != NULL)
                {
                    if (SR_get_section_reladr(section[fixup->tsec].start + fixup->tofs + *label_value, &sec, &ofs))
                    {
                        output = section_output_list_FindEntryEqualOrLower(sec, ofs);
                    }
                    else output = NULL;
                }
                else
                {
                    output = section_output_list_FindEntryEqualOrLower(fixup->tsec, fixup->tofs);
                }

                if (output != NULL)
                {
                    if (output->type == OT_INSTRUCTION)
                    {
                        if ((fixup->tsec == sec) && (fixup->tofs == output->ofs))
                        {
                            distance = 0;
                            distalign = 4;

                            fprintf(stderr, "Warning: reading instruction - %i - %i - %i (0x%x)\n", (unsigned int)fixup->sofs, (unsigned int)fixup->tsec, (unsigned int)fixup->tofs, (unsigned int)(section[fixup->tsec].start + fixup->tofs));
                        }
                        else
                        {
                            distance = (int)((section[fixup->tsec].start + fixup->tofs) - (section[sec].start + output->ofs));
                            distalign = 1;

                            fprintf(stderr, "Error: reading inside of instruction - %i - %i - %i (0x%x)\n", (unsigned int)fixup->sofs, (unsigned int)fixup->tsec, (unsigned int)fixup->tofs, (unsigned int)(section[fixup->tsec].start + fixup->tofs));
                        }
                    }
                    else
                    {
                        SR_disassemble_find_distance(fixup->tsec, output, &distance, &distalign);

                        distance += (int)((section[fixup->tsec].start + fixup->tofs) - (section[sec].start + output->ofs));
                    }

                    if (label_value != NULL)
                    {
                        distance += *label_value;
                    }

                    if (distalign >= 4)
                    {
                        if (distalign % 4 == 0)
                        {
                            result->align = (distance & 3)?( -(distance & 3) ):4;
                        }
                        else
                        {
                            result->align = 1;
                            fprintf(stderr, "Warning: suspicious alignment: %i - %i - %i - %i (0x%x)\n", distalign, (unsigned int)fixup->sofs, (unsigned int)fixup->tsec, (unsigned int)fixup->tofs, (unsigned int)(section[fixup->tsec].start + fixup->tofs));
                        }
                    }
                    else if (distalign == 2)
                    {
                        result->align = (distance % 2)?1:2;
                    }
                    else
                    {
                        result->align = 1;
                    }

                }
                else
                {
                    result->align = 1;
                    fprintf(stderr, "Warning: output not found - %i - %i (0x%x)\n", (unsigned int)fixup->tsec, (unsigned int)fixup->tofs, (unsigned int)(section[fixup->tsec].start + fixup->tofs));
                }

            }
            else
            {
                result->align = (fixup->tofs & 3)?( -(fixup->tofs & 3) ):4;
            }
        }
        else result->align = 4;

        SR_get_fixup_label(cFixupLabel, fixup, extrn);

        first = 0;
        if (smc_load)
        {
            ADD_OSTR("load %s, %s, 1\n", (numop)?LLREGSTR(LR_TMPADR):LLREGSTR(madrreg), cFixupLabel)
        }
        else if (use_madrreg)
        {
            ADD_OSTR("mov %s, %s\n", (numop)?LLREGSTR(LR_TMPADR):LLREGSTR(madrreg), cFixupLabel)
        }
        else
        {
            ADD_OSTR("%s", cFixupLabel)
        }
    }
    else
    {
        result->align = (displacement & 3)?( -(displacement & 3) ):4;

        if (displacement != 0)
        {
            first = 0;
            numop = 0;

            if (op->base && op->index)
            {
                if (lshift == 0)
                {
                    ADD_OSTR("add tmpadr, %s, %s\n", X86REGSTR(op->base), X86REGSTR(op->index))
                }
                else
                {
                    ADD_OSTR("shl tmpadr, %s, %i\n", X86REGSTR(op->index), lshift)
                    ADD_OSTR("add tmpadr, tmpadr, %s\n", X86REGSTR(op->base))
                }
                ADD_OSTR("add %s, tmpadr, %i\n", LLREGSTR(madrreg), displacement)
            }
            else if (op->base)
            {
                ADD_OSTR("add %s, %s, %i\n", LLREGSTR(madrreg), X86REGSTR(op->base), displacement)
            }
            else if (op->index)
            {
                if (lshift == 0)
                {
                    ADD_OSTR("add %s, %s, %i\n", LLREGSTR(madrreg), X86REGSTR(op->index), displacement)
                }
                else
                {
                    ADD_OSTR("shl tmpadr, %s, %i\n", X86REGSTR(op->index), lshift)
                    ADD_OSTR("add %s, tmpadr, %i\n", LLREGSTR(madrreg), displacement)
                }
            }
            else
            {
                ADD_OSTR("mov %s, %i\n", LLREGSTR(madrreg), displacement)
            }
        }
    }

    // calculate final alignment
    if (regalign == 1)
    {
        result->align = 1;
    }
    else if (regalign == 2)
    {
        if (result->align == 4) result->align = 2;
        else if (result->align == -2) result->align = 2;
        else if (result->align < 0) result->align = 1;
    }


    if (numop)
    {
        if (first && op->base && op->index)
        {
            first = 0;
            numop = 0;

            if (lshift == 0)
            {
                ADD_OSTR("add %s, %s, %s\n", LLREGSTR(madrreg), X86REGSTR(op->base), X86REGSTR(op->index))
            }
            else
            {
                ADD_OSTR("shl tmpadr, %s, %i\n", X86REGSTR(op->index), lshift)
                ADD_OSTR("add %s, tmpadr, %s\n", LLREGSTR(madrreg), X86REGSTR(op->base))
            }
        }
        else
        {
            if (op->base)
            {
                numop--;

                if (first)
                {
                    first = 0;
                    ADD_OSTR("mov %s, %s\n", (numop)?LLREGSTR(LR_TMPADR):LLREGSTR(madrreg), X86REGSTR(op->base))
                }
                else
                {
                    ADD_OSTR("add %s, tmpadr, %s\n", (numop)?LLREGSTR(LR_TMPADR):LLREGSTR(madrreg), X86REGSTR(op->base))
                }
            }

            if (op->index)
            {
                numop--;

                if (lshift == 0)
                {
                    if (first)
                    {
                        first = 0;
                        ADD_OSTR("mov %s, %s\n", (numop)?LLREGSTR(LR_TMPADR):LLREGSTR(madrreg), X86REGSTR(op->index))
                    }
                    else
                    {
                        ADD_OSTR("add %s, tmpadr, %s\n", (numop)?LLREGSTR(LR_TMPADR):LLREGSTR(madrreg), X86REGSTR(op->index))
                    }
                }
                else
                {
                    if (first)
                    {
                        first = 0;
                        ADD_OSTR("shl %s, %s, %i\n", (numop)?LLREGSTR(LR_TMPADR):LLREGSTR(madrreg), X86REGSTR(op->index), lshift)
                    }
                    else
                    {
                        ADD_OSTR("shl tmp5, %s, %i\n", X86REGSTR(op->index), lshift)
                        ADD_OSTR("add %s, tmpadr, tmp5\n", (numop)?LLREGSTR(LR_TMPADR):LLREGSTR(madrreg))
                    }
                }
            }
        }
    }

    if (first)
    {
        ADD_OSTR("mov %s, 0\n", LLREGSTR(madrreg))
    }

#undef ADD_OSTR0
#undef ADD_OSTR
#undef DWORD_ALIGN
}

// todo: odstranit parameter mode2 ?
#define SR_disassemble_get_madr(ostr, op, fixup, extrn, reg, mode, mode2, result) SR_disassemble_get_memory_address((ostr), LR_TMPADR, (op), (fixup), (extrn), (reg), (mode), (result))

// reads LR_TMP2:LR_TMP1 from memory
// trashes LR_TMP3
// real_mode_vga (SR.cfg): an access of 16-bit code to the VGA window (A0000h-AFFFFh) goes to the
// runtime.  The address is checked into tmp18 (0: in the window); a read there is made by
// x86_vga16_read into x86_vga16_value and the load reads that, a write is made by
// x86_vga16_write and the store goes to x86_vga16_value.  Returns the register of the address
// for the load or store (tmp19), or the operand's own without the key.
static const char *r16_vga_access(char *cResult, const struct madr_result *res, const char *src, unsigned int size)
{
    if (!real_mode || !real_mode_vga || res->memreg == LR_NONE) return res->madr;

    cResult += strlen(cResult);
    sprintf(cResult, "sub tmp18, %s, 0xa0000\n"
                     "lshr tmp18, tmp18, 16\n"
                     "ifz tmp18\n", res->madr);
    cResult += strlen(cResult);
    if (src == NULL) sprintf(cResult, "call x86_vga16_read $, %s, %u\n", res->madr, size);
    else sprintf(cResult, "call x86_vga16_write $, %s, %s, %u\n", res->madr, src, size);
    cResult += strlen(cResult);
    sprintf(cResult, "endif\n"
                     "mov tmp19, x86_vga16_value\n"
                     "cmovz tmp18, tmp19, tmp19, %s\n", res->madr);
    return "tmp19";
}

static void SR_disassemble_read_mem_doubleword(char *cResult, const struct madr_result *res)
{
    size_t len;

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, x, __VA_ARGS__); len = strlen(cResult); cResult += len;

    ADDRESULT("load tmp1, %s, %i\n", res->madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
    ADDRESULT("add tmp3, %s, 4\n", res->madr)
    ADDRESULT("load tmp2, tmp3, %i\n", (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))

#undef ADDRESULT
}

static void SR_disassemble_read_mem_word(char *cResult, const struct madr_result *res, enum ll_regs dst)
{
/*
    dst != LR_TMPADR
*/
    size_t len;
    const char *madr;

    if (dst == LR_TMPADR)
    {
        fprintf(stderr, "Error: memory read register error: %s\n", LLREGSTR(dst));
        return;
    }

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, x, __VA_ARGS__); len = strlen(cResult); cResult += len;

    madr = r16_vga_access(cResult, res, NULL, 4); cResult += strlen(cResult);
    ADDRESULT("load %s, %s, %i\n", LLREGSTR(dst), madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))

#undef ADDRESULT
}

// trashes LR_TMP0
static void SR_disassemble_read_mem_halfword(char *cResult, const struct madr_result *res, enum ll_regs dst, enum halfword_read_mode mode)
{
    /*
        mode:
            0 = READ16TO16     - target is 16-bit
            1 = READ16TO32SIGN - target is 32-bit sign-extended
            2 = READ16TO32ZERO - target is 32-bit zero-extended

        dst != LR_TMPADR
        dst != LR_TMP0
    */
    size_t len;
    const char *madr;

    if ((dst == LR_TMPADR) || (dst == LR_TMP0))
    {
        fprintf(stderr, "Error: memory read register error: %s\n", LLREGSTR(dst));
        return;
    }

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, x, __VA_ARGS__); len = strlen(cResult); cResult += len;

    if (mode == READ16TO32ZERO)
    {
        madr = r16_vga_access(cResult, res, NULL, 2); cResult += strlen(cResult);
        ADDRESULT("load16z %s, %s, %i\n", LLREGSTR(dst), madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
    }
    else if (mode == READ16TO32SIGN)
    {
        madr = r16_vga_access(cResult, res, NULL, 2); cResult += strlen(cResult);
        ADDRESULT("load16s %s, %s, %i\n", LLREGSTR(dst), madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
    }
    else
    {
        madr = r16_vga_access(cResult, res, NULL, 2); cResult += strlen(cResult);
        ADDRESULT("load16z tmp0, %s, %i\n", madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
        ADDRESULT("and %s, %s, 0xffff0000\n", LLREGSTR(dst), LLREGSTR(dst))
        ADDRESULT("or %s, %s, tmp0\n", LLREGSTR(dst), LLREGSTR(dst))
    }

#undef ADDRESULT
}

// trashes LR_TMP0
static void SR_disassemble_read_mem_byte(char *cResult, const struct madr_result *res, enum ll_regs dst, enum byte_read_mode mode)
{
    /*
        mode:
            0 = READ8TO8LOW   - target is 8-bit
            1 = READ8TO8HIGH  - target is 8-bit (high)
            2 = READ8TO16SIGN - target is 16-bit sign-extended
            3 = READ8TO16ZERO - target is 16-bit zero-extended
            4 = READ8TO32SIGN - target is 32-bit sign-extended
            5 = READ8TO32ZERO - target is 32-bit zero-extended

        dst != LR_TMPADR
        dst != LR_TMP0
    */
    size_t len;
    const char *madr;

    if ((dst == LR_TMPADR) || (dst == LR_TMP0))
    {
        fprintf(stderr, "Error: memory read register error: %s\n", LLREGSTR(dst));
        return;
    }

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, x, __VA_ARGS__); len = strlen(cResult); cResult += len;
#define ADDRESULT0(x) strcpy(cResult, x); len = strlen(cResult); cResult += len;

    if (mode == READ8TO32ZERO)
    {
        madr = r16_vga_access(cResult, res, NULL, 1); cResult += strlen(cResult);
        ADDRESULT("load8z %s, %s, %i\n", LLREGSTR(dst), madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
    }
    else if (mode == READ8TO32SIGN)
    {
        madr = r16_vga_access(cResult, res, NULL, 1); cResult += strlen(cResult);
        ADDRESULT("load8s %s, %s, %i\n", LLREGSTR(dst), madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
    }
    else if (mode == READ8TO16ZERO)
    {
        madr = r16_vga_access(cResult, res, NULL, 1); cResult += strlen(cResult);
        ADDRESULT("load8z tmp0, %s, %i\n", madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
        ADDRESULT("and %s, %s, 0xffff0000\n", LLREGSTR(dst), LLREGSTR(dst))
        ADDRESULT("or %s, %s, tmp0\n", LLREGSTR(dst), LLREGSTR(dst))
    }
    else if (mode == READ8TO16SIGN)
    {
        madr = r16_vga_access(cResult, res, NULL, 1); cResult += strlen(cResult);
        ADDRESULT("load8s tmp0, %s, %i\n", madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
        ADDRESULT("ins16 %s, %s, tmp0\n", LLREGSTR(dst), LLREGSTR(dst))
    }
    else if (mode == READ8TO8HIGH)
    {
        madr = r16_vga_access(cResult, res, NULL, 1); cResult += strlen(cResult);
        ADDRESULT("load8z tmp0, %s, %i\n", madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
        ADDRESULT("and %s, %s, 0xffff00ff\n", LLREGSTR(dst), LLREGSTR(dst))
        ADDRESULT0("shl tmp0, tmp0, 8\n")
        ADDRESULT("or %s, %s, tmp0\n", LLREGSTR(dst), LLREGSTR(dst))
    }
    else
    {
        madr = r16_vga_access(cResult, res, NULL, 1); cResult += strlen(cResult);
        ADDRESULT("load8z tmp0, %s, %i\n", madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
        ADDRESULT("and %s, %s, 0xffffff00\n", LLREGSTR(dst), LLREGSTR(dst))
        ADDRESULT("or %s, %s, tmp0\n", LLREGSTR(dst), LLREGSTR(dst))
    }

#undef ADDRESULT0
#undef ADDRESULT
}

// writes LR_TMP2:LR_TMP1 into memory
// trashes LR_TMP3
static void SR_disassemble_write_mem_doubleword(char *cResult, const struct madr_result *res)
{
    size_t len;

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, (x), __VA_ARGS__); len = strlen(cResult); cResult += len;

    ADDRESULT("store tmp1, %s, %i\n", res->madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
    ADDRESULT("add tmp3, %s, 4\n", res->madr)
    ADDRESULT("store tmp2, tmp3, %i\n", (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))

#undef ADDRESULT
}

static void SR_disassemble_write_mem_word(char *cResult, const struct madr_result *res, enum ll_regs src)
{
    /*
        src != LR_TMPADR
    */
    size_t len;
    const char *madr;

    if (src == LR_TMPADR)
    {
        fprintf(stderr, "Error: memory write register error: %s\n", LLREGSTR(src));
        return;
    }

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, (x), __VA_ARGS__); len = strlen(cResult); cResult += len;

    madr = r16_vga_access(cResult, res, LLREGSTR(src), 4); cResult += strlen(cResult);
    ADDRESULT("store %s, %s, %i\n", LLREGSTR(src), madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))

#undef ADDRESULT
}

static void SR_disassemble_write_mem_halfword(char *cResult, const struct madr_result *res, enum ll_regs src)
{
    /*
        src != LR_TMPADR
    */
    size_t len;
    const char *madr;

    if (src == LR_TMPADR)
    {
        fprintf(stderr, "Error: memory write register error: %s\n", LLREGSTR(src));
        return;
    }

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, (x), __VA_ARGS__); len = strlen(cResult); cResult += len;

    madr = r16_vga_access(cResult, res, LLREGSTR(src), 2); cResult += strlen(cResult);
    ADDRESULT("store16 %s, %s, %i\n", LLREGSTR(src), madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))

#undef ADDRESULT
}

// trashes LR_TMP0
static void SR_disassemble_write_mem_byte(char *cResult, const struct madr_result *res, enum ll_regs src, enum byte_write_mode mode)
{
    /*
        mode:
            0 = WRITE8LOW  - source is 8-bit (low)
            1 = WRITE8HIGH - source is 8-bit (high)

        src != LR_TMPADR
        src != LR_TMP0
    */
    size_t len;
    const char *madr;

    if ((src == LR_TMPADR) || (src == LR_TMP0))
    {
        fprintf(stderr, "Error: memory write register error: %s\n", LLREGSTR(src));
        return;
    }

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, (x), __VA_ARGS__); len = strlen(cResult); cResult += len;

    if (mode == WRITE8HIGH)
    {
        ADDRESULT("lshr tmp0, %s, 8\n", LLREGSTR(src))
        madr = r16_vga_access(cResult, res, "tmp0", 1); cResult += strlen(cResult);
        ADDRESULT("store8 tmp0, %s, %i\n", madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
    }
    else
    {
        madr = r16_vga_access(cResult, res, LLREGSTR(src), 1); cResult += strlen(cResult);
        ADDRESULT("store8 %s, %s, %i\n", LLREGSTR(src), madr, (res->align == 4)?4:( ((res->align == 2) || (res->align == -2))?2:1 ))
    }

#undef ADDRESULT
}

static uint32_t SR_disassemble_get_value(const ud_operand_t *op, enum extend_mode mode)
{
    /*
        mode:
            0 = ZERO_EXTEND - zero or no extend
            1 = SIGN_EXTEND - sign extend
    */
    if (mode == SIGN_EXTEND)
    {
        if (op->size == 8)
        {
            return (uint32_t) ( (int32_t) op->lval.sbyte );
        }
        else if (op->size == 16)
        {
            return (uint32_t) ( (int32_t) op->lval.sword );
        }
        else if (op->size == 32)
        {
            return op->lval.udword;
        }
        else
        {
            fprintf(stderr, "Error: value size error: %i\n", op->size);
            return 0;
        }
    }
    else
    {
        if (op->size == 8)
        {
            return (uint32_t) op->lval.ubyte;
        }
        else if (op->size == 16)
        {
            return (uint32_t) op->lval.uword;
        }
        else if (op->size == 32)
        {
            return op->lval.udword;
        }
        else
        {
            fprintf(stderr, "Error: value size error: %i\n", op->size);
            return 0;
        }
    }
}

static void SR_disassemble_change_flags(char *cResult, uint_fast32_t toclear, uint_fast32_t toset, uint_fast32_t toinvert)
{
    uint_fast32_t flags[3];
    int numops, numflags, numflags2, counter;
    size_t len;

    flags[0] = toclear  & (FL_CARRY | FL_ZERO | FL_SIGN | FL_OVERFLOW | FL_PARITY | FL_ADJUST);
    flags[1] = toset    & (FL_CARRY | FL_ZERO | FL_SIGN | FL_OVERFLOW | FL_PARITY | FL_ADJUST);
    flags[2] = toinvert & (FL_CARRY | FL_ZERO | FL_SIGN | FL_OVERFLOW | FL_PARITY | FL_ADJUST);

    numops = 0;
    if (flags[0]) numops++;
    if (flags[1]) numops++;
    if (flags[2]) numops++;

    if (numops == 0) return;

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, x, __VA_ARGS__); len = strlen(cResult); cResult += len;
#define ADDRESULT0(x) strcpy(cResult, x); len = strlen(cResult); cResult += len;

    for (counter = 0; counter <= 2; counter++)
    {
        if (flags[counter] == 0) continue;

        if (counter == 0)
        {
            ADDRESULT0("and")
        }
        else if (counter == 1)
        {
            ADDRESULT0("or")
        }
        else
        {
            ADDRESULT0("xor")
        }

        ADDRESULT0(" eflags, eflags, ")

        if (counter == 0)
        {
            ADDRESULT0("~")
        }

        // flags
        numflags = 0;
        if (flags[counter] & FL_CARRY) numflags++;
        if (flags[counter] & FL_ZERO) numflags++;
        if (flags[counter] & FL_SIGN) numflags++;
        if (flags[counter] & FL_OVERFLOW) numflags++;
        if (flags[counter] & FL_PARITY) numflags++;
        if (flags[counter] & FL_ADJUST) numflags++;

        numflags2 = numflags;

        if (numflags2 > 1)
        {
            ADDRESULT0("(")
        }

        if (flags[counter] & FL_CARRY)
        {
            ADDRESULT0("CF")
            numflags--;
            if (numflags)
            {
                ADDRESULT0("|")
            }
        }

        if (flags[counter] & FL_ZERO)
        {
            ADDRESULT0("ZF")
            numflags--;
            if (numflags)
            {
                ADDRESULT0("|")
            }
        }

        if (flags[counter] & FL_SIGN)
        {
            ADDRESULT0("SF")
            numflags--;
            if (numflags)
            {
                ADDRESULT0("|")
            }
        }

        if (flags[counter] & FL_OVERFLOW)
        {
            ADDRESULT0("OF")
            numflags--;
            if (numflags)
            {
                ADDRESULT0("|")
            }
        }

        if (flags[counter] & FL_PARITY)
        {
            ADDRESULT0("PF")
            numflags--;
            if (numflags)
            {
                ADDRESULT0("|")
            }
        }

        if (flags[counter] & FL_ADJUST)
        {
            ADDRESULT0("AF")
            numflags--;
            if (numflags)
            {
                ADDRESULT0("|")
            }
        }


        if (numflags2 > 1)
        {
            ADDRESULT0(")")
        }

        ADDRESULT0("\n")
    }

#undef ADDRESULT0
#undef ADDRESULT
}

// trashes opertmp, LR_TMP0
static void SR_disassemble_set_flags_AZSP(char *cResult, enum ll_regs res, enum ll_regs opertmp, uint_fast32_t opersize, uint_fast32_t opershift, enum ud_mnemonic_code mnemonic, uint_fast32_t tocalculate)
{
    /*
        res != opertmp
        res != LR_TMP0
        opertmp != LR_TMP0
    */
    size_t len;

    if ((tocalculate & (FL_ADJUST | FL_ZERO | FL_SIGN | FL_PARITY )) == 0) return;

    if ((res == opertmp) || (res == LR_TMP0) || (opertmp == LR_TMP0))
    {
        fprintf(stderr, "Error: calculate adjust/zero/sign/parity flag register error: %s, %s\n", LLREGSTR(res), LLREGSTR(opertmp));
        llasm_register_error = 1;
        return;
    }

    if (((opersize != 8) && (opersize != 16) && (opersize != 32)) || ((opershift != 0) && (opershift != 8)) || ((opershift != 0) && (opersize != 8)))
    {
        fprintf(stderr, "Error: calculate adjust/zero/sign/parity flag opersize/opershift error: %i, %i\n", (unsigned int)opersize, (unsigned int)opershift);
        llasm_register_error = 1;
        return;
    }

    len = strlen(cResult);
    cResult += len;

#define ADDRESULT(x, ...) sprintf(cResult, x, __VA_ARGS__); len = strlen(cResult); cResult += len;
#define ADDRESULT0(x) strcpy(cResult, x); len = strlen(cResult); cResult += len;

    if ( tocalculate & FL_ADJUST )
    {
        if ((mnemonic == UD_Iinc) || (mnemonic == UD_Idec) || (mnemonic == UD_Iadd) || (mnemonic == UD_Isub) || (mnemonic == UD_Icmp) || (mnemonic == UD_Ineg) || (mnemonic == UD_Iadc) || (mnemonic == UD_Isbb))
        {
            ADDRESULT("xor tmp0, %s, %s\n", LLREGSTR(opertmp), LLREGSTR(res))
            if (opershift)
            {
                ADDRESULT("lshr tmp0, tmp0, %i\n", (unsigned int)opershift)
            }
            ADDRESULT0("and tmp0, tmp0, AF\n")
            ADDRESULT0("or eflags, eflags, tmp0\n")
        }
        else
        {
            fprintf(stderr, "Error: calculate adjust/zero/sign/parity flag mnemonic error: %i - %i\n", (int)mnemonic, (unsigned int)opersize);
            return;
        }
    }

    if ( tocalculate & FL_ZERO )
    {
        if (opersize == 32)
        {
            ADDRESULT("cmovz %s, tmp0, ZF, 0\n", LLREGSTR(res))
        }
        else if (opersize == 16)
        {
            ADDRESULT("and tmp0, %s, 0xffff\n", LLREGSTR(res))
            ADDRESULT0("cmovz tmp0, tmp0, ZF, 0\n")
        }
        else //if (opersize == 8)
        {
            ADDRESULT("and tmp0, %s, 0x%x\n", LLREGSTR(res), 0xff << opershift)
            ADDRESULT0("cmovz tmp0, tmp0, ZF, 0\n")
        }
        ADDRESULT0("or eflags, eflags, tmp0\n")
    }

    if ( tocalculate & FL_SIGN )
    {
        ADDRESULT("and tmp0, %s, 0x%x\n", LLREGSTR(res), ((uint32_t)0x80000000) >> (32 - (opersize + opershift)))
        ADDRESULT0("cmovz tmp0, tmp0, 0, SF\n")
        ADDRESULT0("or eflags, eflags, tmp0\n")
    }

    if ( tocalculate & FL_PARITY )
    {
/*
unsigned int v;  // word value to compute the parity of
v ^= v >> 16;
v ^= v >> 8;
v ^= v >> 4;
v &= 0xf;
return (0x6996 >> v) & 1;

0110 1001 1001 0110 (0x6996 in hex)
1001 0110 0110 1001  0x9669
*/

        ADDRESULT("lshr tmp0, %s, 4\n", LLREGSTR(res));
        ADDRESULT("xor tmp0, %s, tmp0\n", LLREGSTR(res));

        if (opershift)
        {
            ADDRESULT("lshr tmp0, tmp0, %i\n", (unsigned int)opershift)
        }

        ADDRESULT0("and tmp0, tmp0, 0xf\n");
        ADDRESULT("mov %s, 0x9669 << PF_SHIFT\n", LLREGSTR(opertmp));
        ADDRESULT("lshr tmp0, %s, tmp0\n", LLREGSTR(opertmp));

        ADDRESULT0("and tmp0, tmp0, PF\n")
        ADDRESULT0("or eflags, eflags, tmp0\n")
    }

#undef ADDRESULT0
#undef ADDRESULT
}

static int SR_check_extended_value(unsigned int Entry, uint_fast32_t ofs, int signed_extension)
{
    output_data *prev_output;
    ud_t ud_prev;
    ud_operand_t ud_op_prev;
    int prev_inst_ok;

    prev_output = section_output_list_FindEntryEqualOrLower(Entry, ofs - 1);
    if (prev_output == NULL) return 0;

    SR_ud_init(&ud_prev, SR_UD_MODE);

    SR_ud_set_input(&ud_prev, &(section[Entry].adr[prev_output->ofs]), prev_output->len + 1, section[Entry].start + prev_output->ofs);

    prev_inst_ok = 0;
    if ((prev_output->len + 1) == SR_ud_decode(&ud_prev))
    {
        prev_inst_ok = 1;
    }

    while (prev_inst_ok)
    {
        switch(signed_extension)
        {
            case 0:
                if (((ud_prev.mnemonic == UD_Ixor) ||
                     (ud_prev.mnemonic == UD_Isub)
                    ) &&
                    (ud_prev.operand[0].type == UD_OP_REG) &&
                    (ud_prev.operand[1].type == UD_OP_REG) &&
                    (ud_prev.operand[0].base == UD_R_EDX) &&
                    (ud_prev.operand[1].base == UD_R_EDX)
                   )
                {
                    // xor edx, edx -> edx is zero extended from eax
                    return 1;
                }
                break;
            case 1:
                if (ud_prev.mnemonic == UD_Icdq)
                {
                    // cdq -> edx is sign extended from eax
                    return 1;
                }
                if ((ud_prev.mnemonic == UD_Isar) &&
                    (ud_prev.operand[0].type == UD_OP_REG) &&
                    (ud_prev.operand[0].base == UD_R_EDX) &&
                    (ud_prev.operand[1].type == UD_OP_IMM) &&
                    ((SR_disassemble_get_value(&(ud_prev.operand[1]), ZERO_EXTEND) & 0x1f) == 31)
                   )
                {
                    // sar edx, 31 -> edx is possibly sign extended from eax
                    signed_extension = 2;
                }
                break;
            case 2:
                signed_extension = 3;
                // fallthrough
            case 3:
                if ((ud_prev.mnemonic == UD_Imov) &&
                    (ud_prev.operand[0].type == UD_OP_REG) &&
                    (ud_prev.operand[1].type == UD_OP_REG) &&
                    (((ud_prev.operand[0].base == UD_R_EAX) && (ud_prev.operand[1].base == UD_R_EDX)) ||
                     ((ud_prev.operand[0].base == UD_R_EDX) && (ud_prev.operand[1].base == UD_R_EAX))
                    )
                   )
                {
                    // mov eax, edx / mov edx, eax -> edx is sign extended from eax
                    return 1;
                }
                if ((ud_prev.mnemonic == UD_Imov) &&
                    (ud_prev.operand[0].type == UD_OP_REG) &&
                    ((ud_prev.operand[0].base == UD_R_EDX) || (ud_prev.operand[0].base == UD_R_EAX))
                   )
                {
                    // mov edx, ... / mov eax, ... -> edx is possibly sign extended from eax
                    ud_op_prev = ud_prev.operand[1];
                    signed_extension = (ud_prev.operand[0].base == UD_R_EDX) ? 4 : 6;
                }
                break;
            case 4:
                signed_extension = 5;
                // fallthrough
            case 5:
                if ((ud_prev.mnemonic == UD_Imov) &&
                    (ud_prev.operand[0].type == UD_OP_REG) &&
                    (ud_prev.operand[0].base == UD_R_EAX) &&
                    (ud_prev.operand[1].type == ud_op_prev.type) &&
                    (ud_prev.operand[1].size == ud_op_prev.size) &&
                    (ud_prev.operand[1].base == ud_op_prev.base) &&
                    (ud_prev.operand[1].index == ud_op_prev.index) &&
                    (ud_prev.operand[1].scale == ud_op_prev.scale) &&
                    (ud_prev.operand[1].offset == ud_op_prev.offset) &&
                    (SR_disassemble_get_value(&(ud_prev.operand[1]), ZERO_EXTEND) == SR_disassemble_get_value(&ud_op_prev, ZERO_EXTEND))
                   )
                {
                    // mov eax, ... -> edx is sign extended from eax
                    return 1;
                }
                break;
            case 6:
                signed_extension = 7;
                // fallthrough
            case 7:
                if ((ud_prev.mnemonic == UD_Imov) &&
                    (ud_prev.operand[0].type == UD_OP_REG) &&
                    (ud_prev.operand[0].base == UD_R_EDX) &&
                    (ud_prev.operand[1].type == ud_op_prev.type) &&
                    (ud_prev.operand[1].size == ud_op_prev.size) &&
                    (ud_prev.operand[1].base == ud_op_prev.base) &&
                    (ud_prev.operand[1].index == ud_op_prev.index) &&
                    (ud_prev.operand[1].scale == ud_op_prev.scale) &&
                    (ud_prev.operand[1].offset == ud_op_prev.offset) &&
                    (SR_disassemble_get_value(&(ud_prev.operand[1]), ZERO_EXTEND) == SR_disassemble_get_value(&ud_op_prev, ZERO_EXTEND))
                   )
                {
                    // mov edx, ... -> edx is sign extended from eax
                    return 1;
                }
                break;
            default:
                break;
        }

        if (prev_output->has_label)
        {
            // start of block
            prev_inst_ok = 0;
        }
        else  if ((signed_extension != 2) && (signed_extension != 4) && (signed_extension != 6))
        {
            if ((ud_prev.mnemonic == UD_Imov) ||
                (ud_prev.mnemonic == UD_Ilea) ||
                (ud_prev.mnemonic == UD_Imovsx) ||
                (ud_prev.mnemonic == UD_Imovzx) ||
                (ud_prev.mnemonic == UD_Iadd) ||
                (ud_prev.mnemonic == UD_Iadc) ||
                (ud_prev.mnemonic == UD_Isub) ||
                (ud_prev.mnemonic == UD_Isbb) ||
                (ud_prev.mnemonic == UD_Iand) ||
                (ud_prev.mnemonic == UD_Ior) ||
                (ud_prev.mnemonic == UD_Ixor) ||
                (ud_prev.mnemonic == UD_Ishl) ||
                (ud_prev.mnemonic == UD_Ishr) ||
                (ud_prev.mnemonic == UD_Isar) ||
                (ud_prev.mnemonic == UD_Iinc) ||
                (ud_prev.mnemonic == UD_Idec) ||
                (ud_prev.mnemonic == UD_Ipop) ||
                ((ud_prev.mnemonic == UD_Iimul) && (ud_prev.operand[1].type != UD_NONE))
               )
            {
                if (ud_prev.operand[0].type == UD_OP_REG)
                {
                    if ((ud_prev.operand[0].base == UD_R_EDX) ||
                        (ud_prev.operand[0].base == UD_R_DX) ||
                        (ud_prev.operand[0].base == UD_R_DL) ||
                        (ud_prev.operand[0].base == UD_R_DH)
                       )
                    {
                        prev_inst_ok = 0;
                    }
                    if ((signed_extension != 0) &&
                        ((ud_prev.operand[0].base == UD_R_EAX) ||
                         (ud_prev.operand[0].base == UD_R_AX) ||
                         (ud_prev.operand[0].base == UD_R_AL) ||
                         (ud_prev.operand[0].base == UD_R_AH)
                        )
                       )
                    {
                        prev_inst_ok = 0;
                    }
                }
            }
            else if ((ud_prev.mnemonic != UD_Icmp) &&
                     (ud_prev.mnemonic != UD_Itest) &&
                     (ud_prev.mnemonic != UD_Ipush) &&
                     (ud_prev.mnemonic != UD_Ifst) &&
                     (ud_prev.mnemonic != UD_Ifstp) &&
                     (ud_prev.mnemonic != UD_Ifist) &&
                     (ud_prev.mnemonic != UD_Ifistp) &&
                     (ud_prev.mnemonic != UD_Ifld) &&
                     (ud_prev.mnemonic != UD_Ifldcw)
                    )
            {
                prev_inst_ok = 0;
            }
        }

        if (prev_inst_ok)
        {
            prev_inst_ok = 0;

            prev_output = section_output_list_FindEntryEqualOrLower(Entry, prev_output->ofs - 1);
            if (prev_output != NULL)
            {
                SR_ud_set_input(&ud_prev, &(section[Entry].adr[prev_output->ofs]), prev_output->len + 1, section[Entry].start + prev_output->ofs);

                if ((prev_output->len + 1) == SR_ud_decode(&ud_prev))
                {
                    prev_inst_ok = 1;
                }
            }
        }
    }

    return 0;
}

#include "SR_full_llasm_instr_helper.h"

/* rcl by 1 of the W-bit value in tmp1 (zero-extended) through CF: the result is in tmp1 (the caller stores its low W bits).
   Uses tmp1 (value), tmp2, tmp3; needs Tflags_to_write, pOutput, cOutput, cOutPart. */
#define RCL1_ON_TMP1(W, MASK) \
    OUTPUT_STRING("and tmp3, eflags, CF\n"); \
    if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW)) \
    { \
        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0); \
    } \
    if (Tflags_to_write & FL_CARRY) \
    { \
        OUTPUT_PARAMSTRING("lshr tmp2, tmp1, %d - CF_SHIFT\n", (W) - 1); \
        OUTPUT_STRING("and tmp2, tmp2, CF\n"); \
        OUTPUT_STRING("or eflags, eflags, tmp2\n"); \
    } \
    if (Tflags_to_write & FL_OVERFLOW) \
    { \
        OUTPUT_STRING("shl tmp2, tmp1, 1\n"); \
        OUTPUT_STRING("xor tmp2, tmp2, tmp1\n"); \
        OUTPUT_PARAMSTRING("and tmp2, tmp2, 0x%x\n", (unsigned int)(MASK)); \
        if ((W) == 8) /* bit 7 is below OF (bit 11) */ \
        { \
            OUTPUT_STRING("shl tmp2, tmp2, OF_SHIFT - 7\n"); \
        } \
        else \
        { \
            OUTPUT_PARAMSTRING("lshr tmp2, tmp2, %d - OF_SHIFT\n", (W) - 1); \
        } \
        OUTPUT_STRING("or eflags, eflags, tmp2\n"); \
    } \
    OUTPUT_STRING("shl tmp1, tmp1, 1\n"); \
    OUTPUT_STRING("or tmp1, tmp1, tmp3\n");

/* self_modifying_code (SR.cfg): the program writes bytes of this instruction.
 * A written displacement (disp32) stays a memory operand whose address adds
 * the value of the copy (smc_<address>[n]); a written immediate becomes a
 * memory operand that reads the copy, in the forms that have one: mov, add,
 * sub, adc, sbb, and, or, xor, cmp, test and push with an immediate of the
 * operand's size, and imul r32, r32, imm32 (as imul r32, [copy]).  Any other
 * written byte is an error. */
// the size of a general register (udis86 leaves the size of some register operands, mov r32, imm32, at 0)
static unsigned int SR_smc_reg_size(enum ud_type reg)
{
    if (reg >= UD_R_EAX && reg <= UD_R_EDI) return 32;
    if (reg >= UD_R_AX && reg <= UD_R_DI) return 16;
    if (reg >= UD_R_AL && reg <= UD_R_BH) return 8;
    return 0;
}

static int SR_smc_operands(unsigned int Entry, uint_fast32_t cur_ofs, unsigned int decoded_length, fixup_data **fixup, extrn_data **extrn)
{
    const smc_data *smc;
    unsigned int i, imm_bytes, disp_ofs, size;
    int k, imm_op, mem_op;
    char label[32];

    smc = SR_smc_find(Entry, cur_ofs);
    if (smc == NULL || smc->ofs != cur_ofs) return 0;

    imm_op = -1;
    mem_op = -1;
    imm_bytes = 0;
    for (k = 0; k < 3; k++)
    {
        if (ud_obj.operand[k].type == UD_OP_IMM)
        {
            if (imm_op < 0)
            {
                imm_op = k;
                imm_bytes = ud_obj.operand[k].size / 8;
            }
            else imm_op = 3;    // two immediates (enter): not handled
        }
        else if (ud_obj.operand[k].type == UD_OP_MEM)
        {
            mem_op = k;
        }
    }
    disp_ofs = decoded_length - imm_bytes - 4;

    for (i = 1; i < decoded_length; i += size)
    {
        size = 1;
        if (!(smc->written & (1u << i))) continue;

        k = -1;
        if (imm_op >= 0 && imm_op < 3 && i == decoded_length - imm_bytes)
        {
            switch (ud_obj.mnemonic)
            {
                case UD_Imov:
                case UD_Iadd:
                case UD_Isub:
                case UD_Iadc:
                case UD_Isbb:
                case UD_Iand:
                case UD_Ior:
                case UD_Ixor:
                case UD_Icmp:
                case UD_Itest:
                    if (imm_op == 1 && ud_obj.operand[0].type == UD_OP_REG && SR_smc_reg_size(ud_obj.operand[0].base) == ud_obj.operand[1].size) k = 1;
                    break;
                case UD_Ipush:
                    if (imm_op == 0 && ud_obj.operand[0].size == 32) k = 0;
                    break;
                case UD_Iimul:
                    if (imm_op == 2 && ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[1].type == UD_OP_REG &&
                        ud_obj.operand[0].base == ud_obj.operand[1].base && ud_obj.operand[2].size == SR_smc_reg_size(ud_obj.operand[0].base))
                    {
                        // imul r, r, imm = imul r, [copy]: the immediate moves to the second operand
                        ud_obj.operand[1] = ud_obj.operand[2];
                        ud_obj.operand[2].type = UD_NONE;
                        fixup[1] = fixup[2];
                        extrn[1] = extrn[2];
                        fixup[2] = NULL;
                        extrn[2] = NULL;
                        k = 1;
                    }
                    break;
                default:
                    break;
            }

            if (k >= 0)
            {
                ud_obj.operand[k].type = UD_OP_MEM;
                ud_obj.operand[k].base = UD_NONE;
                ud_obj.operand[k].index = UD_NONE;
                ud_obj.operand[k].scale = 0;
                ud_obj.operand[k].offset = 32;
                ud_obj.operand[k].lval.udword = 0;
                size = imm_bytes;
            }
        }
        else if (mem_op >= 0 && ud_obj.operand[mem_op].offset == 32 && i == disp_ofs)
        {
            k = mem_op;
            smc_disp[k] = 1;
            size = 4;
        }

        if (k < 0)
        {
            SR_get_label(label, section[Entry].start + cur_ofs);
            fprintf(stderr, "Error: self-modifying code: SR cannot read byte %i of %s from its copy - %s\n", i, label, SR_ud_text(&ud_obj));
            return 1;
        }

        smc_fixup[k].sofs = cur_ofs + i;
        smc_fixup[k].tofs = (int_fast32_t)(cur_ofs + i);
        smc_fixup[k].tsec = Entry;
        smc_fixup[k].type = FT_NORMAL;
        fixup[k] = &(smc_fixup[k]);
        extrn[k] = NULL;
    }

    return 0;
}

#include "SR_full_llasm_real16.inc"

int SR_disassemble_llasm_instruction(unsigned int Entry, output_data *output, uint_fast32_t flags_to_write, uint_fast32_t *pflags_write, uint_fast32_t *pflags_read, int *plast_instruction)
{
    char cOutput[8192];
    char cOutPart[256];
    char cAddress[128];
    char cLabel[128];
    fixup_data *fixup1, *fixup2, *fixup[3];
    extrn_data *extrn[3];
    uint_fast32_t cur_ofs, flags_write, flags_read;
    unsigned int decoded_length;
    int last_instruction;
    struct madr_result memadr;

    cur_ofs = output->ofs;
    decoded_length = SR_ud_len(&ud_obj);
    last_instruction = 0;
    flags_write = *pflags_write;
    flags_read = *pflags_read;
    Tflags_to_write = flags_to_write;
    llasm_register_error = 0;


    fixup[0] = NULL; fixup[1] = NULL; fixup[2] = NULL;
    extrn[0] = NULL; extrn[1] = NULL; extrn[2] = NULL;

    fixup2 = NULL;
    fixup1 = section_fixup_list_FindEntryEqualOrHigher(Entry, cur_ofs);

    if (fixup1 != NULL)
    {
        if (fixup1->sofs >= cur_ofs + decoded_length) fixup1 = NULL;
        else
        {
            int fixuplen, fixuplen2;

            fixuplen = (fixup1->type == FT_NORMAL || fixup1->type == FT_SELFREL || fixup1->type == FT_IMAGEBASE)?4:2;

            if (fixup1->sofs > cur_ofs + decoded_length - fixuplen)
            {
                fprintf(stderr, "Error: decoding fixup mismatch - %i - %i\n", Entry, (unsigned int)cur_ofs);

                return 4;
            }

            if (fixup1->sofs != cur_ofs + decoded_length - fixuplen)
            {
                fixup2 = section_fixup_list_FindEntryHigher(Entry, fixup1->sofs);

                if (fixup2 != NULL)
                {
                    if (fixup2->sofs >= cur_ofs + decoded_length) fixup2 = NULL;
                    else
                    {
                        fixuplen2 = (fixup2->type == FT_NORMAL || fixup2->type == FT_SELFREL || fixup2->type == FT_IMAGEBASE)?4:2;

                        if (fixup2->sofs > cur_ofs + decoded_length - fixuplen2)
                        {
                            fprintf(stderr, "Error: decoding fixup mismatch - %i - %i\n", Entry, (unsigned int)cur_ofs);

                            return 4;
                        }
                    }
                }
            }
        }

        if (fixup1 != NULL)
        {
            int i, j;

            i = SR_ud_fixup_operand(&ud_obj, cur_ofs, fixup1->sofs);

            if (i == 0)
            {
                fprintf(stderr, "Error: fixup operand mismatch - %i - %i\n", Entry, (unsigned int)cur_ofs);

                return 6;
            }

            fixup[i - 1] = fixup1;


            if (fixup2 != NULL)
            {
                j = SR_ud_fixup_operand(&ud_obj, cur_ofs, fixup2->sofs);

                if (j == 0 || j == i)
                {
                    fprintf(stderr, "Error: fixup operand mismatch - %i - %i\n", Entry, (unsigned int)cur_ofs);

                    return 6;
                }

                fixup[j - 1] = fixup2;
            }

            for (i = 0; i <= 2; i++)
            {
                if (fixup[i] != NULL)
                {
                    extrn[i] = section_extrn_list_FindEntryEqual(fixup[i]->tsec, fixup[i]->tofs);
                }
            }
        }
    }

    smc_disp[0] = smc_disp[1] = smc_disp[2] = 0;
    if (smc_count != 0)
    {
        if (SR_smc_operands(Entry, cur_ofs, decoded_length, fixup, extrn)) return 9;
    }

    cOutput[0] = 0;
#if defined(__GNUC__) && (__GNUC__ >= 12)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdangling-pointer"
#endif
    pOutput = &(cOutput[0]);
#if defined(__GNUC__) && (__GNUC__ >= 12)
#pragma GCC diagnostic pop
#endif

#define OUTPUT_PARAMSTRING(x, ...) sprintf(cOutPart, x, __VA_ARGS__); strcat(cOutput, cOutPart);
#define OUTPUT_STRING(x) strcat(cOutput, x)
// the ACTION_* macros: timer checks of the runtime (macros.llinc: call SR_CheckTimer) at calls and jumps;
// action_macros (SR.cfg), by default only for an LE
#define OUTPUT_ACTION(x) do { if (action_macros) { OUTPUT_STRING(x); } } while (0)

    // 16-bit code (a real-mode input): its own instructions first (SR_full_llasm_real16.inc)
    if (real_mode)
    {
        // a game's replacement of the instruction (instruction_replacements.sci):
        // the same as for 32-bit code, whose emitter it replaces entirely
        replace_data *real16_replace = section_replace_list_FindEntryEqualOrLower(Entry, cur_ofs);

        if ((real16_replace != NULL) && (real16_replace->ofs == cur_ofs))
        {
            OUTPUT_STRING(real16_replace->instr);
            OUTPUT_STRING("\n");
            last_instruction = -1;
            goto real16_done;
        }

        // the program writes bytes of the instruction (core/SR_real16.c)
        r16_linear_operand = 0;
        if (SR_real16_smc_written(section[Entry].start + cur_ofs, decoded_length))
        {
            int smc = SR_llasm_real16_smc(Entry, cur_ofs, decoded_length, cOutput);

            // a form SR cannot read from memory: a variable in the code segment that the first
            // pass took for code, as a rule; the static bytes stay, a warning names it
            if (smc < 0 && !SR_llasm_dry_run)
            {
                fprintf(stderr, "Warning: self-modifying code: SR keeps the static bytes of 0x%x - %s\n", (unsigned int)(section[Entry].start + cur_ofs), output->str);
            }
            if (smc > 0)
            {
                if (flags_write == FL_SPECIFIC) flags_write = FL_NONE;
                if (flags_read == FL_SPECIFIC) flags_read = FL_NONE;
                goto real16_done;
            }
        }

        int real16 = SR_llasm_real16(Entry, cur_ofs, decoded_length, cOutput, &last_instruction, flags_to_write);

        if (real16 < 0)
        {
            fprintf(stderr, "Error: real-mode instruction - %i - %i (0x%x) - %s\n", Entry, (unsigned int)cur_ofs, (unsigned int)(section[Entry].start + cur_ofs), output->str);
            return 5;
        }
        if (real16 > 0)
        {
            // what the 32-bit case of the instruction would say of the flags (mov with a segment register)
            if (flags_write == FL_SPECIFIC) flags_write = FL_NONE;
            if (flags_read == FL_SPECIFIC) flags_read = FL_NONE;
            goto real16_done;
        }
    }

    switch (ud_obj.mnemonic)
    {
        case UD_Iaad:
        case UD_Iaam:
            {
                /* OF,AF,CF undefined, SF,ZF,PF - modified (from the new AL) */

                if (ud_obj.operand[0].type == UD_OP_IMM)
                {
                    uint32_t base;

                    base = ud_obj.operand[0].lval.ubyte;

                    if (ud_obj.mnemonic == UD_Iaad)
                    {
                        // AL = AL + AH * base, AH = 0
                        OUTPUT_STRING("lshr tmp1, eax, 8\n");
                        OUTPUT_STRING("and tmp1, tmp1, 0xff\n");
                        OUTPUT_PARAMSTRING("mul tmp1, tmp1, 0x%x\n", base);
                        OUTPUT_STRING("add tmp1, tmp1, eax\n");
                        OUTPUT_STRING("and tmp1, tmp1, 0xff\n");
                        OUTPUT_STRING("ins16 eax, eax, tmp1\n");
                    }
                    else if (base != 0)
                    {
                        // AH = AL / base, AL = AL % base
                        OUTPUT_STRING("and tmp1, eax, 0xff\n");
                        OUTPUT_STRING("ins16 eax, eax, tmp1\n");
                        OUTPUT_PARAMSTRING("mov tmp1, 0x%x\n", base);
                        OUTPUT_STRING("DIV_16 tmp1\n");
                    }
                    else
                    {
                        /* aam 0: undefined (a division by zero on the CPU) */
                        OUTPUT_STRING("; aam 0\n");
                    }

                    if (ud_obj.mnemonic == UD_Iaad || base != 0)
                    {
                        if (SR_llasm_helper_and_8l(UD_Itest, LR_TMP1, LR_EAX, LR_NONE, 0xff000000))
                        {
                            flags_write = flags_to_write;
                        }
                    }
                }
            }
            break;
        case UD_Iadc:
        case UD_Isbb:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_llasm_helper_adc_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[1].base), 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            SR_llasm_helper_adc_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                SR_llasm_helper_adc_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), LR_NONE, value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_llasm_helper_adc_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[1].base), 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_llasm_helper_adc_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) (SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND) << 16);

                                SR_llasm_helper_adc_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), LR_NONE, value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_llasm_helper_adc_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_llasm_helper_adc_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            SR_llasm_helper_adc_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) << 24;

                            SR_llasm_helper_adc_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), LR_NONE, value);
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));

                                SR_llasm_helper_adc_8l(ud_obj.mnemonic, LR_TMP1, X868L2LLREG(ud_obj.operand[1].base), 0);

                                OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));

                                if (ud_obj.operand[0].base == ud_obj.operand[1].base)
                                {
                                    SR_llasm_helper_adc_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, 0);
                                }
                                else
                                {
                                    SR_llasm_helper_adc_8l(ud_obj.mnemonic, LR_TMP1, X868H2LLREG(ud_obj.operand[1].base), 8);
                                }

                                OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            OUTPUT_PARAMSTRING("lshr tmp2, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));

                            SR_llasm_helper_adc_8l(ud_obj.mnemonic, LR_TMP2, LR_TMP1, 0);

                            OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp2\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) << 24;

                            OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));

                            SR_llasm_helper_adc_8l(ud_obj.mnemonic, LR_TMP1, LR_NONE, value);

                            OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            SR_llasm_helper_adc_32(ud_obj.mnemonic, LR_TMP1, X86322LLREG(ud_obj.operand[1].base), 0);

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                SR_llasm_helper_adc_32(ud_obj.mnemonic, LR_TMP1, LR_NONE, value);

                                SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_llasm_helper_adc_16(ud_obj.mnemonic, LR_TMP1, X86162LLREG(ud_obj.operand[1].base), 0);

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = ((int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND)) << 16;

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                                SR_llasm_helper_adc_16(ud_obj.mnemonic, LR_TMP1, LR_NONE, value);

                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_llasm_helper_adc_8l(ud_obj.mnemonic, LR_TMP1, X868L2LLREG(ud_obj.operand[1].base), 0);
                            }
                            else
                            {
                                SR_llasm_helper_adc_8l(ud_obj.mnemonic, LR_TMP1, X868H2LLREG(ud_obj.operand[1].base), 8);
                            }

                            SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) << 24;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            SR_llasm_helper_adc_8l(ud_obj.mnemonic, LR_TMP1, LR_NONE, value);

                            SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                        }
                    }
                }
            }
            break;
        case UD_Iadd:
        case UD_Isub:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (SR_llasm_helper_add_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (SR_llasm_helper_add_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                if (ud_obj.mnemonic == UD_Iadd && SR_is_guest_address_jump((uint32_t) ud_obj.insn_offset))
                                {
                                    // the register holds the code pointer of a procedure, the program adds
                                    // an offset in the procedure: the code at that address of the original
                                    // program (a "target" of guest_address_jumps.sci)
                                    OUTPUT_PARAMSTRING("mov tmp1, %d\n", value);
                                    OUTPUT_PARAMSTRING("call x86_guest_code_add %s, tmp1\n", X86REGSTR(ud_obj.operand[0].base));
                                    OUTPUT_PARAMSTRING("mov %s, tmp0\n", X86REGSTR(ud_obj.operand[0].base));
                                }
                                else
                                if (SR_llasm_helper_add_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[0].base), LR_NONE, value))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else
                            {
                                SR_get_fixup_label(cAddress, fixup[1], extrn[1]);

                                OUTPUT_PARAMSTRING("mov tmp1, %s\n", cAddress);

                                if (SR_llasm_helper_add_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_llasm_helper_add_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[1].base), 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_llasm_helper_add_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND) << 16;

                            SR_llasm_helper_add_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[0].base), LR_NONE, value);
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_llasm_helper_add_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_llasm_helper_add_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            SR_llasm_helper_add_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            SR_llasm_helper_add_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[0].base), LR_NONE, value);
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_llasm_helper_add_8h(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_llasm_helper_add_8h(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            SR_llasm_helper_add_8h(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            SR_llasm_helper_add_8h(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[0].base), LR_NONE, value);
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X86322LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value))
                                {
                                    flags_write = flags_to_write;
                                }

                                SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                            }

                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_llasm_helper_add_16(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X86162LLREG(ud_obj.operand[1].base), 0);

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            int32_t value;

                            value = ((int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND)) << 16;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_llasm_helper_add_16(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value);

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X868L2LLREG(ud_obj.operand[1].base), 0);

                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X868H2LLREG(ud_obj.operand[1].base), 8);

                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value);

                            SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                        }
                    }
                }
            }
            break;
        case UD_Iand:
        case UD_Ior:
        case UD_Ixor:
            {
                /* CF,OF cleared, AF undefined, SF,ZF,PF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (SR_llasm_helper_and_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (SR_llasm_helper_and_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                if (SR_llasm_helper_and_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[0].base), LR_NONE, value))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else
                            {
                                // an address: MSVC's "setcc al; dec eax; and eax, offset" is 0 or the address
                                SR_get_fixup_label(cAddress, fixup[1], extrn[1]);

                                OUTPUT_PARAMSTRING("mov tmp1, %s\n", cAddress);

                                if (SR_llasm_helper_and_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_llasm_helper_and_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[1].base), 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_llasm_helper_and_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND) << 16;

                            SR_llasm_helper_and_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[0].base), LR_NONE, value);
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_llasm_helper_and_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_llasm_helper_and_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            SR_llasm_helper_and_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            SR_llasm_helper_and_8l(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[0].base), LR_NONE, value);
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_llasm_helper_and_8h(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_llasm_helper_and_8h(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            SR_llasm_helper_and_8h(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[0].base), LR_TMP1, 0);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            SR_llasm_helper_and_8h(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[0].base), LR_NONE, value);
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (SR_llasm_helper_and_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X86322LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                if (SR_llasm_helper_and_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value))
                                {
                                    flags_write = flags_to_write;
                                }

                                SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_llasm_helper_and_16(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X86162LLREG(ud_obj.operand[1].base), 0);

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND) << 16;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_llasm_helper_and_16(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value);

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X868L2LLREG(ud_obj.operand[1].base), 0);

                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X868H2LLREG(ud_obj.operand[1].base), 8);

                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value);

                            SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                        }
                    }
                }
            }
            break;
        case UD_Ibsr:
        case UD_Ibsf:
            {
                /* CF,OF,AF,SF,PF undefined, ZF - modified: a 16-bit destination here (the value
                 * zero-extended: the scan of 32 bits gives the same index and ZF) */
                if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI &&
                    ((ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI) ||
                     (ud_obj.operand[1].type == UD_OP_MEM && ud_obj.operand[1].size == 16)))
                {
                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        SR_llasm_helper_get_reg(ud_obj.operand[1].base, LR_TMP1);
                    }
                    else
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);
                        SR_llasm_helper_read_mem(&memadr, 16, LR_TMP1);
                    }

                    if (flags_to_write & FL_ZERO)
                    {
                        SR_disassemble_change_flags(pOutput, flags_to_write, 0, 0);
                    }

                    if (ud_obj.mnemonic == UD_Ibsf)
                    {
                        OUTPUT_STRING("sub tmp2, 0, tmp1\n");
                        OUTPUT_STRING("and tmp2, tmp2, tmp1\n");
                        OUTPUT_STRING("ctlz tmp2, tmp2\n");
                    }
                    else
                    {
                        OUTPUT_STRING("ctlz tmp2, tmp1\n");
                    }
                    OUTPUT_STRING("sub tmp3, 31, tmp2\n");
                    SR_llasm_helper_set_reg(ud_obj.operand[0].base, LR_TMP3);

                    if (flags_to_write & FL_ZERO)
                    {
                        OUTPUT_STRING("and tmp4, tmp2, 0x20\n");
                        OUTPUT_STRING("shl tmp4, tmp4, ZF_SHIFT - 5\n");
                        OUTPUT_STRING("or eflags, eflags, tmp4\n");
                    }
                    break;
                }

                if (ud_obj.mnemonic == UD_Ibsf) goto bsf_main;
            }
            {
                /* CF,OF,AF,SF,PF undefined, ZF - modified */

                if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                {
                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        if (flags_to_write & FL_ZERO)
                        {
                            SR_disassemble_change_flags(pOutput, flags_to_write, 0, 0);
                        }

                        OUTPUT_PARAMSTRING("ctlz tmp1, %s\n", X86REGSTR(ud_obj.operand[1].base));
                        OUTPUT_PARAMSTRING("sub %s, 31, tmp1\n", X86REGSTR(ud_obj.operand[0].base));

                        if (flags_to_write & FL_ZERO)
                        {
                            OUTPUT_STRING("and tmp2, tmp1, 0x20\n");
                            OUTPUT_STRING("shl tmp2, tmp2, ZF_SHIFT - 5\n");
                            OUTPUT_STRING("or eflags, eflags, tmp2\n");
                        }
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM && ud_obj.operand[1].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);
                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                        if (flags_to_write & FL_ZERO)
                        {
                            SR_disassemble_change_flags(pOutput, flags_to_write, 0, 0);
                        }

                        OUTPUT_STRING("ctlz tmp2, tmp1\n");
                        OUTPUT_PARAMSTRING("sub %s, 31, tmp2\n", X86REGSTR(ud_obj.operand[0].base));

                        if (flags_to_write & FL_ZERO)
                        {
                            OUTPUT_STRING("and tmp3, tmp2, 0x20\n");
                            OUTPUT_STRING("shl tmp3, tmp3, ZF_SHIFT - 5\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                }
            }
            break;
        bsf_main:
            {
                /* CF,OF,AF,SF,PF undefined, ZF - modified */

                if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                {
                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        if (flags_to_write & FL_ZERO)
                        {
                            SR_disassemble_change_flags(pOutput, flags_to_write, 0, 0);
                        }

                        OUTPUT_PARAMSTRING("sub tmp1, 0, %s\n", X86REGSTR(ud_obj.operand[1].base));
                        OUTPUT_PARAMSTRING("and tmp1, tmp1, %s\n", X86REGSTR(ud_obj.operand[1].base));
                        OUTPUT_STRING("ctlz tmp1, tmp1\n");
                        OUTPUT_PARAMSTRING("sub %s, 31, tmp1\n", X86REGSTR(ud_obj.operand[0].base));

                        if (flags_to_write & FL_ZERO)
                        {
                            OUTPUT_STRING("and tmp2, tmp1, 0x20\n");
                            OUTPUT_STRING("shl tmp2, tmp2, ZF_SHIFT - 5\n");
                            OUTPUT_STRING("or eflags, eflags, tmp2\n");
                        }
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM && ud_obj.operand[1].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);
                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                        if (flags_to_write & FL_ZERO)
                        {
                            SR_disassemble_change_flags(pOutput, flags_to_write, 0, 0);
                        }

                        OUTPUT_STRING("sub tmp2, 0, tmp1\n");
                        OUTPUT_STRING("and tmp2, tmp2, tmp1\n");
                        OUTPUT_STRING("ctlz tmp2, tmp2\n");
                        OUTPUT_PARAMSTRING("sub %s, 31, tmp2\n", X86REGSTR(ud_obj.operand[0].base));

                        if (flags_to_write & FL_ZERO)
                        {
                            OUTPUT_STRING("and tmp3, tmp2, 0x20\n");
                            OUTPUT_STRING("shl tmp3, tmp3, ZF_SHIFT - 5\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                }
            }
            break;
        case UD_Ipaddb:
        case UD_Ipaddw:
        case UD_Ipaddd:
        case UD_Ipaddq:
        case UD_Ipsubb:
        case UD_Ipsubw:
        case UD_Ipsubd:
        case UD_Ipsubq:
        case UD_Ipaddsb:
        case UD_Ipaddsw:
        case UD_Ipaddusb:
        case UD_Ipaddusw:
        case UD_Ipsubsb:
        case UD_Ipsubsw:
        case UD_Ipsubusb:
        case UD_Ipsubusw:
        case UD_Ipmullw:
        case UD_Ipmulhw:
        case UD_Ipmulhuw:
        case UD_Ipmaddwd:
        case UD_Ipmuludq:
        case UD_Ipcmpeqb:
        case UD_Ipcmpeqw:
        case UD_Ipcmpeqd:
        case UD_Ipcmpgtb:
        case UD_Ipcmpgtw:
        case UD_Ipcmpgtd:
        case UD_Ipand:
        case UD_Ipandn:
        case UD_Ipor:
        case UD_Ipxor:
        case UD_Ipacksswb:
        case UD_Ipackssdw:
        case UD_Ipackuswb:
        case UD_Ipunpcklbw:
        case UD_Ipunpcklwd:
        case UD_Ipunpckldq:
        case UD_Ipunpckhbw:
        case UD_Ipunpckhwd:
        case UD_Ipunpckhdq:
        case UD_Ipsllw:
        case UD_Ipslld:
        case UD_Ipsllq:
        case UD_Ipsrlw:
        case UD_Ipsrld:
        case UD_Ipsrlq:
        case UD_Ipsraw:
        case UD_Ipsrad:
        case UD_Ipavgb:
        case UD_Ipavgw:
        case UD_Ipmaxub:
        case UD_Ipmaxsw:
        case UD_Ipminub:
        case UD_Ipminsw:
        case UD_Ipfadd:
        case UD_Ipfsub:
        case UD_Ipfmul:
        case UD_Ipfmax:
        case UD_Ipfmin:
        case UD_Ipfrcp:
        case UD_Ipfrsqrt:
        case UD_Ipf2id:
        case UD_Ipi2fd:
        case UD_Ipfacc:
        case UD_Ipfcmpge:
        case UD_Ipfcmpgt:
        case UD_Ipfrcpit1:
        case UD_Ipfrcpit2:
        case UD_Ipsadbw:
            {
                /* MMX: no flags affected; llasm_mmx.c does the work, mm0..mm7 are cpu->_mm */
                char mmxop[24];
                const char *mnemonic_name = SR_ud_mnemonic_name(ud_obj.mnemonic);
                unsigned int mmxi;

                for (mmxi = 0; mnemonic_name[mmxi] != 0 && mmxi < 16; mmxi++)
                {
                    mmxop[4 + mmxi] = (mnemonic_name[mmxi] >= 'a' && mnemonic_name[mmxi] <= 'z') ? (mnemonic_name[mmxi] - 'a' + 'A') : mnemonic_name[mmxi];
                }
                mmxop[4 + mmxi] = 0;
                memcpy(mmxop, "MMX_", 4);

                if (ud_obj.operand[0].type == UD_OP_REG &&
                    ud_obj.operand[0].base >= UD_R_MM0 && ud_obj.operand[0].base <= UD_R_MM7)
                {
                    int mmxdst = ud_obj.operand[0].base - UD_R_MM0;

                    if (ud_obj.operand[1].type == UD_OP_REG &&
                        ud_obj.operand[1].base >= UD_R_MM0 && ud_obj.operand[1].base <= UD_R_MM7)
                    {
                        OUTPUT_PARAMSTRING("call x86_mmx_rr $, %s, %i, %i\n", mmxop, mmxdst, ud_obj.operand[1].base - UD_R_MM0);
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                        OUTPUT_PARAMSTRING("call x86_mmx_rm $, %s, %i, %s\n", mmxop, mmxdst, memadr.madr);
                    }
                    else if (ud_obj.operand[1].type == UD_OP_IMM)
                    {
                        OUTPUT_PARAMSTRING("call x86_mmx_ri $, %s, %i, %u\n", mmxop, mmxdst, (unsigned int)(SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0xff));
                    }
                    else
                    {
                        fprintf(stderr, "Error: unsupported MMX operand - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                    }
                }
                else
                {
                    fprintf(stderr, "Error: unsupported MMX operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }
            }
            break;
        case UD_Imovq:
        case UD_Imovntq:
            {
                /* no flags affected */

                if (ud_obj.operand[0].type == UD_OP_REG &&
                    ud_obj.operand[0].base >= UD_R_MM0 && ud_obj.operand[0].base <= UD_R_MM7)
                {
                    int mmxdst = ud_obj.operand[0].base - UD_R_MM0;

                    if (ud_obj.operand[1].type == UD_OP_REG &&
                        ud_obj.operand[1].base >= UD_R_MM0 && ud_obj.operand[1].base <= UD_R_MM7)
                    {
                        OUTPUT_PARAMSTRING("call x86_mmx_rr $, MMX_MOVQ, %i, %i\n", mmxdst, ud_obj.operand[1].base - UD_R_MM0);
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                        OUTPUT_PARAMSTRING("call x86_mmx_rm $, MMX_MOVQ, %i, %s\n", mmxdst, memadr.madr);
                    }
                    else
                    {
                        fprintf(stderr, "Error: unsupported MMX operand - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM &&
                         ud_obj.operand[1].type == UD_OP_REG &&
                         ud_obj.operand[1].base >= UD_R_MM0 && ud_obj.operand[1].base <= UD_R_MM7)
                {
                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                    OUTPUT_PARAMSTRING("call x86_mmx_movq_store $, %i, %s\n", ud_obj.operand[1].base - UD_R_MM0, memadr.madr);
                }
                else
                {
                    fprintf(stderr, "Error: unsupported MMX operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }
            }
            break;
        case UD_Imovd:
            {
                /* no flags affected */

                if (ud_obj.operand[0].type == UD_OP_REG &&
                    ud_obj.operand[0].base >= UD_R_MM0 && ud_obj.operand[0].base <= UD_R_MM7)
                {
                    int mmxdst = ud_obj.operand[0].base - UD_R_MM0;

                    if (ud_obj.operand[1].type == UD_OP_REG &&
                        ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI)
                    {
                        OUTPUT_PARAMSTRING("call x86_mmx_movd_in $, %i, %s\n", mmxdst, X86REGSTR(ud_obj.operand[1].base));
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                        OUTPUT_PARAMSTRING("call x86_mmx_movd_load $, %i, %s\n", mmxdst, memadr.madr);
                    }
                    else
                    {
                        fprintf(stderr, "Error: unsupported MMX operand - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                    }
                }
                else if (ud_obj.operand[1].type == UD_OP_REG &&
                         ud_obj.operand[1].base >= UD_R_MM0 && ud_obj.operand[1].base <= UD_R_MM7)
                {
                    int mmxsrc = ud_obj.operand[1].base - UD_R_MM0;

                    if (ud_obj.operand[0].type == UD_OP_REG &&
                        ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        OUTPUT_PARAMSTRING("call x86_mmx_movd_out $, %i\n", mmxsrc);
                        OUTPUT_PARAMSTRING("mov %s, tmp0\n", X86REGSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                        OUTPUT_PARAMSTRING("call x86_mmx_movd_store $, %i, %s\n", mmxsrc, memadr.madr);
                    }
                    else
                    {
                        fprintf(stderr, "Error: unsupported MMX operand - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                    }
                }
                else
                {
                    fprintf(stderr, "Error: unsupported MMX operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }
            }
            break;
        case UD_Ipshufw:
            {
                /* no flags affected: pshufw mm, mm/m64, imm8 */

                if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[2].type == UD_OP_IMM)
                {
                    unsigned int mmximm = SR_disassemble_get_value(&(ud_obj.operand[2]), ZERO_EXTEND) & 0xff;

                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        OUTPUT_PARAMSTRING("call x86_mmx_pshufw_rr $, %i, %i, %u\n", ud_obj.operand[0].base - UD_R_MM0, ud_obj.operand[1].base - UD_R_MM0, mmximm);
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                        OUTPUT_PARAMSTRING("call x86_mmx_pshufw_rm $, %i, %s, %u\n", ud_obj.operand[0].base - UD_R_MM0, memadr.madr, mmximm);
                    }
                }
                else
                {
                    fprintf(stderr, "Error: unsupported MMX operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }
            }
            break;
        case UD_Ipextrw:
            {
                /* no flags affected: pextrw r32, mm, imm8 */

                if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI &&
                    ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_MM0 && ud_obj.operand[1].base <= UD_R_MM7 &&
                    ud_obj.operand[2].type == UD_OP_IMM)
                {
                    OUTPUT_PARAMSTRING("call x86_mmx_pextrw $, %i, %u\n", ud_obj.operand[1].base - UD_R_MM0, (unsigned int)(SR_disassemble_get_value(&(ud_obj.operand[2]), ZERO_EXTEND) & 0xff));
                    OUTPUT_PARAMSTRING("mov %s, tmp0\n", X86REGSTR(ud_obj.operand[0].base));
                }
                else
                {
                    fprintf(stderr, "Error: unsupported MMX operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }
            }
            break;
        case UD_Ipinsrw:
            {
                /* no flags affected: pinsrw mm, r32, imm8 */

                if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_MM0 && ud_obj.operand[0].base <= UD_R_MM7 &&
                    ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI &&
                    ud_obj.operand[2].type == UD_OP_IMM)
                {
                    OUTPUT_PARAMSTRING("call x86_mmx_pinsrw $, %i, %s, %u\n", ud_obj.operand[0].base - UD_R_MM0, X86REGSTR(ud_obj.operand[1].base), (unsigned int)(SR_disassemble_get_value(&(ud_obj.operand[2]), ZERO_EXTEND) & 0xff));
                }
                else
                {
                    fprintf(stderr, "Error: unsupported MMX operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }
            }
            break;
        case UD_Ipmovmskb:
            {
                /* no flags affected: pmovmskb r32, mm */

                if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI &&
                    ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_MM0 && ud_obj.operand[1].base <= UD_R_MM7)
                {
                    OUTPUT_PARAMSTRING("call x86_mmx_pmovmskb $, %i\n", ud_obj.operand[1].base - UD_R_MM0);
                    OUTPUT_PARAMSTRING("mov %s, tmp0\n", X86REGSTR(ud_obj.operand[0].base));
                }
                else
                {
                    fprintf(stderr, "Error: unsupported MMX operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }
            }
            break;
        case UD_Imaskmovq:
            {
                /* no flags affected: maskmovq mm, mm stores to [edi] */

                if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_MM0 && ud_obj.operand[0].base <= UD_R_MM7 &&
                    ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_MM0 && ud_obj.operand[1].base <= UD_R_MM7)
                {
                    OUTPUT_PARAMSTRING("call x86_mmx_maskmovq $, %i, %i, edi\n", ud_obj.operand[0].base - UD_R_MM0, ud_obj.operand[1].base - UD_R_MM0);
                }
                else
                {
                    fprintf(stderr, "Error: unsupported MMX operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }
            }
            break;
        case UD_Iemms:
            {
                /* no flags affected: the MMX registers are not shared with the x87 stack */

                OUTPUT_STRING("NOP\n");
            }
            break;
        case UD_Ifemms:
            {
                /* no flags affected */

                OUTPUT_STRING("; femms\n");
            }
            break;
        case UD_Iprefetch:
        case UD_Iprefetchnta:
        case UD_Iprefetcht0:
        case UD_Iprefetcht1:
        case UD_Iprefetcht2:
            {
                /* no flags affected: a cache hint, nothing to do */

                OUTPUT_STRING("; prefetch\n");
            }
            break;
        case UD_Icpuid:
            {
                /* no flags affected */

                OUTPUT_STRING("call x86_cpuid $\n");
            }
            break;
        case UD_Irdtsc:
            {
                /* no flags affected */

                OUTPUT_STRING("call x86_rdtsc $\n");
            }
            break;
        case UD_Ibswap:
            {
                /* no flags affected */
                if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                {
                    OUTPUT_PARAMSTRING("bswap %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                }
            }
            break;
        case UD_Ibt:
            {
                /* ZF,OF,AF,SF,PF undefined, CF - modified */

                if (flags_to_write & FL_CARRY)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].size == 32 || ud_obj.operand[0].size == 16)
                        {
                            uint32_t mask;

                            mask = (ud_obj.operand[0].size == 32) ? 0x1f : 0x0f;

                            if (ud_obj.operand[1].type == UD_OP_IMM)
                            {
                                uint32_t value;

                                value = ud_obj.operand[1].lval.ubyte & mask;

                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                if (value != 0)
                                {
                                    OUTPUT_PARAMSTRING("lshr tmp1, %s, %i\n", X862LLSTR(ud_obj.operand[0].base), value);
                                }
                                else
                                {
                                    OUTPUT_PARAMSTRING("mov tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                }
                                OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }
                            else if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_PARAMSTRING("and tmp2, %s, %i\n", X862LLSTR(ud_obj.operand[1].base), mask);
                                OUTPUT_PARAMSTRING("lshr tmp1, %s, tmp2\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }
                        }
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 32)
                        {
                            if (ud_obj.operand[1].type == UD_OP_IMM)
                            {
                                uint32_t value;

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);
                                memadr.align = 1;

                                value = ud_obj.operand[1].lval.ubyte & 0x1f;

                                if (value >= 8)
                                {
                                    OUTPUT_PARAMSTRING("add tmpadr, tmpadr, %i\n", value >> 3);

                                    value &= 7;
                                }

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                if (value != 0)
                                {
                                    OUTPUT_PARAMSTRING("lshr tmp1, tmp1, %i\n", value);
                                }
                                OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }
                            else if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                                OUTPUT_PARAMSTRING("and tmp2, %s, 0x1f\n", X86REGSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("ashr tmp3, %s, 5\n", X86REGSTR(ud_obj.operand[1].base));
                                OUTPUT_STRING("shl tmp3, tmp3, 2\n");
                                OUTPUT_STRING("add tmpadr, tmpadr, tmp3\n");

                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_STRING("lshr tmp1, tmp1, tmp2\n");
                                OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }
                        }
                        else if (ud_obj.operand[0].size == 16)
                        {
                            if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);
                                memadr.align = 1;

                                OUTPUT_PARAMSTRING("ext16s tmp1, %s\n", X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_STRING("ashr tmp1, tmp1, 3\n");
                                OUTPUT_STRING("add tmpadr, tmpadr, tmp1\n");

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_PARAMSTRING("and tmp2, %s, 7\n", X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_STRING("lshr tmp1, tmp1, tmp2\n");
                                OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }
                            else if (ud_obj.operand[1].type == UD_OP_IMM)
                            {
                                uint32_t value;

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);
                                memadr.align = 1;

                                value = ud_obj.operand[1].lval.ubyte & 0x0f;

                                if (value >= 8)
                                {
                                    OUTPUT_PARAMSTRING("add tmpadr, tmpadr, %i\n", value >> 3);

                                    value &= 7;
                                }

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                if (value != 0)
                                {
                                    OUTPUT_PARAMSTRING("lshr tmp1, tmp1, %i\n", value);
                                }
                                OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }
                        }
                    }
                }
                else
                {
                    OUTPUT_STRING("NOP\n");
                }

            }
            break;
        case UD_Ibtr:
        case UD_Ibtc:
        case UD_Ibts:
            {
                /* ZF,OF,AF,SF,PF undefined, CF - modified: a 16-bit register here (bts by an
                 * immediate, and each by a register); the bit index modulo 16 */
                if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI &&
                    ((ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI) ||
                     (ud_obj.operand[1].type == UD_OP_IMM && ud_obj.mnemonic == UD_Ibts)))
                {
                    const char *dst;

                    dst = X862LLSTR(ud_obj.operand[0].base);

                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        OUTPUT_PARAMSTRING("and tmp2, %s, 15\n", X862LLSTR(ud_obj.operand[1].base));
                    }
                    else
                    {
                        OUTPUT_PARAMSTRING("mov tmp2, %i\n", ud_obj.operand[1].lval.ubyte & 15);
                    }

                    if (flags_to_write & FL_CARRY)
                    {
                        SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                        OUTPUT_PARAMSTRING("lshr tmp4, %s, tmp2\n", dst);
                        OUTPUT_STRING("and tmp4, tmp4, CF\n");
                        OUTPUT_STRING("or eflags, eflags, tmp4\n");
                    }

                    OUTPUT_STRING("mov tmp4, 0x1\n");
                    OUTPUT_STRING("shl tmp4, tmp4, tmp2\n");
                    if (ud_obj.mnemonic == UD_Ibts)
                    {
                        OUTPUT_PARAMSTRING("or %s, %s, tmp4\n", dst, dst);
                    }
                    else if (ud_obj.mnemonic == UD_Ibtc)
                    {
                        OUTPUT_PARAMSTRING("xor %s, %s, tmp4\n", dst, dst);
                    }
                    else
                    {
                        OUTPUT_STRING("not tmp4\n");
                        OUTPUT_PARAMSTRING("and %s, %s, tmp4\n", dst, dst);
                    }
                    break;
                }

                if (ud_obj.mnemonic == UD_Ibts) goto bts_main;
            }
            {
                /* ZF,OF,AF,SF,PF undefined, CF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                if (ud_obj.operand[1].lval.ubyte & 0x1f)
                                {
                                    OUTPUT_PARAMSTRING("lshr tmp1, %s, %i\n", X86REGSTR(ud_obj.operand[0].base), ud_obj.operand[1].lval.ubyte & 0x1f);
                                    OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                }
                                else
                                {
                                    OUTPUT_PARAMSTRING("and tmp1, %s, CF\n", X86REGSTR(ud_obj.operand[0].base));
                                }
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }

                            if (ud_obj.mnemonic == UD_Ibtc)
                            {
                                OUTPUT_PARAMSTRING("xor %s, %s, (1 << %i)\n",
                                    X86REGSTR(ud_obj.operand[0].base),
                                    X86REGSTR(ud_obj.operand[0].base),
                                    ud_obj.operand[1].lval.ubyte & 0x1f);
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mov tmp1, (1 << %i)\n", ud_obj.operand[1].lval.ubyte & 0x1f);
                                OUTPUT_STRING("not tmp1\n");
                                OUTPUT_PARAMSTRING("and %s, %s, tmp1\n",
                                    X86REGSTR(ud_obj.operand[0].base),
                                    X86REGSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            OUTPUT_PARAMSTRING("and tmp2, %s, 0x1f\n", X86REGSTR(ud_obj.operand[1].base));

                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_PARAMSTRING("lshr tmp4, %s, tmp2\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp4\n");
                            }

                            OUTPUT_STRING("mov tmp4, 0x1\n");
                            OUTPUT_STRING("shl tmp4, tmp4, tmp2\n");
                            if (ud_obj.mnemonic == UD_Ibtc)
                            {
                                OUTPUT_PARAMSTRING("xor %s, %s, tmp4\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                            }
                            else
                            {
                                OUTPUT_STRING("not tmp4\n");
                                OUTPUT_PARAMSTRING("and %s, %s, tmp4\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                if (ud_obj.operand[1].lval.ubyte & 0x0f)
                                {
                                    OUTPUT_PARAMSTRING("lshr tmp1, %s, %i\n", X862LLSTR(ud_obj.operand[0].base), ud_obj.operand[1].lval.ubyte & 0x0f);
                                    OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                }
                                else
                                {
                                    OUTPUT_PARAMSTRING("and tmp1, %s, CF\n", X862LLSTR(ud_obj.operand[0].base));
                                }
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }

                            if (ud_obj.mnemonic == UD_Ibtc)
                            {
                                OUTPUT_PARAMSTRING("xor %s, %s, (1 << %i)\n",
                                    X862LLSTR(ud_obj.operand[0].base),
                                    X862LLSTR(ud_obj.operand[0].base),
                                    ud_obj.operand[1].lval.ubyte & 0x0f);
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mov tmp1, (1 << %i)\n", ud_obj.operand[1].lval.ubyte & 0x0f);
                                OUTPUT_STRING("not tmp1\n");
                                OUTPUT_PARAMSTRING("and %s, %s, tmp1\n",
                                    X862LLSTR(ud_obj.operand[0].base),
                                    X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                uint32_t value;

                                value = ud_obj.operand[1].lval.ubyte & 0x1f;

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);
                                memadr.align = 1;

                                if (value >= 8)
                                {
                                    OUTPUT_PARAMSTRING("add tmpadr, tmpadr, %i\n", value >> 3);
                                    value &= 7;
                                }

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                if (flags_to_write & FL_CARRY)
                                {
                                    SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                    if (value != 0)
                                    {
                                        OUTPUT_PARAMSTRING("lshr tmp4, tmp1, %i\n", value);
                                        OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                    }
                                    else
                                    {
                                        OUTPUT_STRING("and tmp4, tmp1, CF\n");
                                    }
                                    OUTPUT_STRING("or eflags, eflags, tmp4\n");
                                }

                                if (ud_obj.mnemonic == UD_Ibtc)
                                {
                                    OUTPUT_STRING("mov tmp2, 0x1\n");
                                    OUTPUT_PARAMSTRING("shl tmp2, tmp2, %i\n", value);
                                    OUTPUT_STRING("xor tmp1, tmp1, tmp2\n");
                                }
                                else
                                {
                                    OUTPUT_STRING("mov tmp2, 0x1\n");
                                    OUTPUT_PARAMSTRING("shl tmp2, tmp2, %i\n", value);
                                    OUTPUT_STRING("not tmp2\n");
                                    OUTPUT_STRING("and tmp1, tmp1, tmp2\n");
                                }

                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);

                                if (value >= 8)
                                {
                                    OUTPUT_PARAMSTRING("sub tmpadr, tmpadr, %i\n", value >> 3);
                                }
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                            OUTPUT_PARAMSTRING("and tmp2, %s, 0x1f\n", X86REGSTR(ud_obj.operand[1].base));
                            OUTPUT_PARAMSTRING("ashr tmp3, %s, 5\n", X86REGSTR(ud_obj.operand[1].base));
                            OUTPUT_STRING("shl tmp3, tmp3, 2\n");
                            OUTPUT_STRING("add tmpadr, tmpadr, tmp3\n");

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_STRING("lshr tmp4, tmp1, tmp2\n");
                                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp4\n");
                            }

                            OUTPUT_STRING("mov tmp4, 0x1\n");
                            OUTPUT_STRING("shl tmp4, tmp4, tmp2\n");
                            if (ud_obj.mnemonic == UD_Ibtc)
                            {
                                OUTPUT_STRING("xor tmp1, tmp1, tmp4\n");
                            }
                            else
                            {
                                OUTPUT_STRING("not tmp4\n");
                                OUTPUT_STRING("and tmp1, tmp1, tmp4\n");
                            }

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                uint32_t value;

                                value = ud_obj.operand[1].lval.ubyte & 0x0f;

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                                if (flags_to_write & FL_CARRY)
                                {
                                    SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                    if (value != 0)
                                    {
                                        OUTPUT_PARAMSTRING("lshr tmp4, tmp1, %i\n", value);
                                        OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                    }
                                    else
                                    {
                                        OUTPUT_STRING("and tmp4, tmp1, CF\n");
                                    }
                                    OUTPUT_STRING("or eflags, eflags, tmp4\n");
                                }

                                if (ud_obj.mnemonic == UD_Ibtc)
                                {
                                    OUTPUT_STRING("mov tmp2, 0x1\n");
                                    OUTPUT_PARAMSTRING("shl tmp2, tmp2, %i\n", value);
                                    OUTPUT_STRING("xor tmp1, tmp1, tmp2\n");
                                }
                                else
                                {
                                    OUTPUT_STRING("mov tmp2, 0x1\n");
                                    OUTPUT_PARAMSTRING("shl tmp2, tmp2, %i\n", value);
                                    OUTPUT_STRING("not tmp2\n");
                                    OUTPUT_STRING("and tmp1, tmp1, tmp2\n");
                                }

                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                            // the bit index is signed: the word at the address + (index >> 4) * 2
                            OUTPUT_PARAMSTRING("ext16s tmp3, %s\n", X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_STRING("ashr tmp3, tmp3, 4\n");
                            OUTPUT_STRING("shl tmp3, tmp3, 1\n");
                            OUTPUT_STRING("add tmpadr, tmpadr, tmp3\n");

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            OUTPUT_PARAMSTRING("and tmp2, %s, 0x0f\n", X862LLSTR(ud_obj.operand[1].base));

                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_STRING("lshr tmp4, tmp1, tmp2\n");
                                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp4\n");
                            }

                            OUTPUT_STRING("mov tmp4, 0x1\n");
                            OUTPUT_STRING("shl tmp4, tmp4, tmp2\n");
                            if (ud_obj.mnemonic == UD_Ibtc)
                            {
                                OUTPUT_STRING("xor tmp1, tmp1, tmp4\n");
                            }
                            else
                            {
                                OUTPUT_STRING("not tmp4\n");
                                OUTPUT_STRING("and tmp1, tmp1, tmp4\n");
                            }

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                    }
                }
            }
            break;
        bts_main:
            {
                /* ZF,OF,AF,SF,PF undefined, CF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].size == 32)
                        {
                            OUTPUT_PARAMSTRING("and tmp2, %s, 0x1f\n", X86REGSTR(ud_obj.operand[1].base));

                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_PARAMSTRING("lshr tmp4, %s, tmp2\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp4\n");
                            }

                            OUTPUT_STRING("mov tmp4, 0x1\n");
                            OUTPUT_STRING("shl tmp4, tmp4, tmp2\n");
                            OUTPUT_PARAMSTRING("or %s, %s, tmp4\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                if (ud_obj.operand[1].lval.ubyte & 0x1f)
                                {
                                    OUTPUT_PARAMSTRING("lshr tmp1, %s, %i\n", X86REGSTR(ud_obj.operand[0].base), ud_obj.operand[1].lval.ubyte & 0x1f);
                                    OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                }
                                else
                                {
                                    OUTPUT_PARAMSTRING("and tmp1, %s, CF\n", X86REGSTR(ud_obj.operand[0].base));
                                }
                                OUTPUT_STRING("or eflags, eflags, tmp1\n");
                            }

                            OUTPUT_PARAMSTRING("or %s, %s, (1 << %i)\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base), ud_obj.operand[1].lval.ubyte & 0x1f);
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                            OUTPUT_PARAMSTRING("and tmp2, %s, 0x1f\n", X86REGSTR(ud_obj.operand[1].base));
                            OUTPUT_PARAMSTRING("ashr tmp3, %s, 5\n", X86REGSTR(ud_obj.operand[1].base));
                            OUTPUT_STRING("shl tmp3, tmp3, 2\n");
                            OUTPUT_STRING("add tmpadr, tmpadr, tmp3\n");

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_STRING("lshr tmp4, tmp1, tmp2\n");
                                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp4\n");
                            }

                            OUTPUT_STRING("mov tmp4, 0x1\n");
                            OUTPUT_STRING("shl tmp4, tmp4, tmp2\n");
                            OUTPUT_STRING("or tmp1, tmp1, tmp4\n");

                                SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ud_obj.operand[1].lval.ubyte & 0x1f;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (flags_to_write & FL_CARRY)
                            {
                                // CF is the bit before it is set
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                if (value != 0)
                                {
                                    OUTPUT_PARAMSTRING("lshr tmp4, tmp1, %i\n", value);
                                    OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                }
                                else
                                {
                                    OUTPUT_STRING("and tmp4, tmp1, CF\n");
                                }
                                OUTPUT_STRING("or eflags, eflags, tmp4\n");
                            }

                            OUTPUT_PARAMSTRING("or tmp1, tmp1, (1 << %i)\n", value);

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                uint32_t value;

                                value = ud_obj.operand[1].lval.ubyte & 0x0f;

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                                if (flags_to_write & FL_CARRY)
                                {
                                    // CF is the bit before it is set
                                    SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                    if (value != 0)
                                    {
                                        OUTPUT_PARAMSTRING("lshr tmp4, tmp1, %i\n", value);
                                        OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                    }
                                    else
                                    {
                                        OUTPUT_STRING("and tmp4, tmp1, CF\n");
                                    }
                                    OUTPUT_STRING("or eflags, eflags, tmp4\n");
                                }

                                OUTPUT_STRING("mov tmp2, 0x1\n");
                                OUTPUT_PARAMSTRING("shl tmp2, tmp2, %i\n", value);
                                OUTPUT_STRING("or tmp1, tmp1, tmp2\n");

                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                            // the bit index is signed: the word at the address + (index >> 4) * 2
                            OUTPUT_PARAMSTRING("ext16s tmp3, %s\n", X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_STRING("ashr tmp3, tmp3, 4\n");
                            OUTPUT_STRING("shl tmp3, tmp3, 1\n");
                            OUTPUT_STRING("add tmpadr, tmpadr, tmp3\n");

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            OUTPUT_PARAMSTRING("and tmp2, %s, 0x0f\n", X862LLSTR(ud_obj.operand[1].base));

                            if (flags_to_write & FL_CARRY)
                            {
                                SR_disassemble_change_flags(pOutput, FL_CARRY, 0, 0);

                                OUTPUT_STRING("lshr tmp4, tmp1, tmp2\n");
                                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp4\n");
                            }

                            OUTPUT_STRING("mov tmp4, 0x1\n");
                            OUTPUT_STRING("shl tmp4, tmp4, tmp2\n");
                            OUTPUT_STRING("or tmp1, tmp1, tmp4\n");

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                    }
                }
            }
            break;
        case UD_Icall:
            {
                /* no flags affected */
                SR_get_label(cLabel, section[Entry].start + cur_ofs + decoded_length);

                last_instruction = -1;

                if (fixup[0] == NULL &&
                    ud_obj.operand[0].type == UD_OP_JIMM &&
                    ud_obj.operand[0].size == 32)
                {
                    uint32_t address;
                    extrn_data *extrnadr;
                    char *altaction;

                    address = ud_obj.operand[0].lval.sdword + (uint32_t) ud_obj.pc;

                    extrnadr = SR_disassemble_find_proc(Entry, address);
                    altaction = NULL;

                    if (extrnadr != NULL)
                    {
                        altaction = extrnadr->altaction;
                        strcpy(cAddress, extrnadr->proc);
                    }
                    else
                    {
                        if ( SR_disassemble_find_noret(address) )
                        {
                            strcpy(cLabel, "0 ; no return");
                            last_instruction = -2;
                        }

                        SR_get_label(cAddress, address);
                    }

                    if (altaction == NULL)
                    {
                        OUTPUT_ACTION("ACTION_CALL\n");

                        OUTPUT_PARAMSTRING("PUSH %s\n", cLabel);

                        OUTPUT_PARAMSTRING("tcall %s\n", cAddress);
                    }
                    else
                    {
                        OUTPUT_PARAMSTRING("%s\n", altaction);
                        last_instruction = 0;
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM &&
                         ud_obj.operand[0].size == 32)
                {
                    if (extrn[0] != NULL && extrn[0]->is_import)
                    {
                        if (ud_obj.operand[0].base == UD_NONE &&
                            ud_obj.operand[0].index == UD_NONE
                           )
                        {
                            OUTPUT_ACTION("ACTION_CALL\n");
                            OUTPUT_PARAMSTRING("PUSH %s\n", cLabel);
                            OUTPUT_PARAMSTRING("tcall %s\n", extrn[0]->proc);
                        }
                    }
                    else
                    {
                        OUTPUT_ACTION("ACTION_CALL\n");

                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP2);

                        if (ud_obj.br_far)
                        {
                            OUTPUT_STRING("PUSH 0\n");
                        }

                        OUTPUT_PARAMSTRING("PUSH %s\n", cLabel);

                        if (SR_is_guest_address_jump((uint32_t) ud_obj.insn_offset))
                        {
                            // the memory holds an address of the guest's code
                            OUTPUT_STRING("call x86_resolve_guest_code tmp2\n");
                            OUTPUT_STRING("tcall tmp0\n");
                        }
                        else
                        {
                            OUTPUT_STRING("tcall tmp2\n");
                        }
                    }
                }
                else if (fixup[0] == NULL &&
                         ud_obj.operand[0].type == UD_OP_REG &&
                         ud_obj.operand[0].size == 32)
                {
                    OUTPUT_ACTION("ACTION_CALL\n");

                    OUTPUT_PARAMSTRING("PUSH %s\n", cLabel);

                    if (SR_is_guest_address_jump((uint32_t) ud_obj.insn_offset))
                    {
                        // the register holds an address of the guest's code
                        OUTPUT_PARAMSTRING("call x86_resolve_guest_code %s\n", X86REGSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("tcall tmp0\n");
                    }
                    else
                    {
                        OUTPUT_PARAMSTRING("tcall %s\n", X86REGSTR(ud_obj.operand[0].base));
                    }
                }
                else if (fixup[0] != NULL &&
                         ud_obj.operand[0].type == UD_OP_JIMM &&
                         ud_obj.operand[0].size == 32)
                {
                    extrn_data *extrnadr;
                    char *altaction;

                    extrnadr = SR_disassemble_find_proc(fixup[0]->tsec, fixup[0]->tofs);
                    altaction = NULL;

                    if (extrnadr != NULL)
                    {
                        altaction = extrnadr->altaction;
                        strcpy(cAddress, extrnadr->proc);
                    }
                    else
                    {
                        SR_get_fixup_label(cAddress, fixup[0], extrn[0]);
                    }

                    if (altaction == NULL)
                    {
                        OUTPUT_ACTION("ACTION_CALL\n");

                        OUTPUT_PARAMSTRING("PUSH %s\n", cLabel);

                        OUTPUT_PARAMSTRING("tcall %s\n", cAddress);
                    }
                    else
                    {
                        OUTPUT_PARAMSTRING("%s\n", altaction);
                        last_instruction = 0;
                    }

                }

                if ((last_instruction == 0) && flags_to_write)
                {
                    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                }

                if ((last_instruction == -1) && (cOutput[0] != 0))
                {
                    SR_add_label(Entry, cur_ofs + decoded_length);
                }
            }
            break;
        case UD_Icbw:
            {
                /* no flags affected */

                OUTPUT_STRING("ext8s tmp1, eax\n");
                OUTPUT_STRING("ins16 eax, eax, tmp1\n");
            }
            break;
        case UD_Icdq:
            {
                /* no flags affected */

                OUTPUT_STRING("ashr edx, eax, 31\n");
            }
            break;
        case UD_Iclc:
            {
                /* clear carry flag */

                SR_disassemble_change_flags(cOutput, FL_CARRY, 0, 0);
            }
            break;
        case UD_Icld:
            {
                /* clear direction flag */

                OUTPUT_STRING("and eflags, eflags, ~DF\n");
            }
            break;
        case UD_Icli:
            {
                /* clear interrupt flag */

                OUTPUT_STRING("CLI\n");
            }
            break;
        case UD_Icmc:
            {
                /* CF - inverted */

                SR_disassemble_change_flags(cOutput, 0, 0, FL_CARRY);

            }
            break;
        case UD_Icmp:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP1, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP2, X86322LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP1, X86322LLREG(ud_obj.operand[0].base), LR_NONE, value))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else
                            {
                                SR_get_fixup_label(cAddress, fixup[1], extrn[1]);

                                OUTPUT_PARAMSTRING("mov tmp1, %s\n", cAddress);

                                if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP2, X862LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (SR_llasm_helper_add_16(ud_obj.mnemonic, LR_TMP1, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            if (SR_llasm_helper_add_16(ud_obj.mnemonic, LR_TMP2, X86162LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            int32_t value;

                            value = ((int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND)) << 16;

                            if (SR_llasm_helper_add_16(ud_obj.mnemonic, LR_TMP1, X86162LLREG(ud_obj.operand[0].base), LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                if (SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                if (SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, X868L2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            if (SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP2, X868L2LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            if (SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, X868L2LLREG(ud_obj.operand[0].base), LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                if (SR_llasm_helper_add_8h(ud_obj.mnemonic, LR_TMP1, X868H2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                if (SR_llasm_helper_add_8h(ud_obj.mnemonic, LR_TMP1, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            if (SR_llasm_helper_add_8h(ud_obj.mnemonic, LR_TMP2, X868H2LLREG(ud_obj.operand[0].base), LR_TMP1, 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            if (SR_llasm_helper_add_8h(ud_obj.mnemonic, LR_TMP1, X868H2LLREG(ud_obj.operand[0].base), LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (extrn[0] != NULL && extrn[0]->is_import)
                    {
                        // cmp dword [import], imm: the slot of the import table holds the address of the
                        // import (the disassembler lets only this form through)
                        int32_t value;

                        value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                        OUTPUT_PARAMSTRING("mov tmp1, %s\n", extrn[0]->proc);

                        if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP2, LR_TMP1, LR_NONE, value))
                        {
                            flags_write = flags_to_write;
                        }
                    }
                    else if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X862LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                SR_get_fixup_label(cAddress, fixup[1], extrn[1]);

                                OUTPUT_PARAMSTRING("mov tmp2, %s\n", cAddress);

                                if (SR_llasm_helper_add_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_TMP2, 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }

                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            if (SR_llasm_helper_add_16(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X86162LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            int32_t value;

                            value = ((int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND)) << 16;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            if (SR_llasm_helper_add_16(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                if (SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X868L2LLREG(ud_obj.operand[1].base), 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                if (SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X868H2LLREG(ud_obj.operand[1].base), 8))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            if (SR_llasm_helper_add_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                }

            }
            break;
        case UD_Icmpsb:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("ifnz ecx\n");

                    if (ud_obj.pfx_repne)
                    {
                        OUTPUT_STRING("REPNE_CMPSB\n");
                    }
                    else
                    {
                        OUTPUT_STRING("REPE_CMPSB\n");
                    }

                    if (flags_to_write)
                    {
                        SR_llasm_helper_add_8l(UD_Icmp, LR_TMP1, LR_TMP0, LR_TMP0, 8);
                    }

                    OUTPUT_STRING("endif\n");
                }
                else
                {
                    if (flags_to_write)
                    {
                        OUTPUT_STRING("load8z tmp1, esi, 1\n");
                        OUTPUT_STRING("load8z tmp2, edi, 1\n");
                        OUTPUT_STRING("and tmp3, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp3, tmp3, 1, -1\n");
                        OUTPUT_STRING("add esi, esi, tmp3\n");
                        OUTPUT_STRING("add edi, edi, tmp3\n");

                        // the helper inserts the result into tmp6: only the flags are used
                        OUTPUT_STRING("mov tmp6, 0\n");
                        SR_llasm_helper_add_8l(UD_Icmp, LR_TMP6, LR_TMP1, LR_TMP2, 0);
                    }
                    else
                    {
                        OUTPUT_STRING("and tmp3, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp3, tmp3, 1, -1\n");
                        OUTPUT_STRING("add esi, esi, tmp3\n");
                        OUTPUT_STRING("add edi, edi, tmp3\n");
                    }
                }

            }
            break;
        case UD_Icmpsw:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("ifnz ecx\n");

                    if (ud_obj.pfx_repne)
                    {
                        OUTPUT_STRING("REPNE_CMPSW\n");
                    }
                    else
                    {
                        OUTPUT_STRING("REPE_CMPSW\n");
                    }

                    if (flags_to_write)
                    {
                        /* the last compared pair is in front of esi and edi */
                        OUTPUT_STRING("and tmp3, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp3, tmp3, 2, -2\n");
                        OUTPUT_STRING("sub tmp1, esi, tmp3\n");
                        OUTPUT_STRING("sub tmp2, edi, tmp3\n");
                        OUTPUT_STRING("load16z tmp1, tmp1, 1\n");
                        OUTPUT_STRING("load16z tmp2, tmp2, 1\n");

                        // the helper inserts the result into tmp6: only the flags are used
                        OUTPUT_STRING("mov tmp6, 0\n");
                        SR_llasm_helper_add_16(UD_Icmp, LR_TMP6, LR_TMP1, LR_TMP2, 0);
                    }

                    OUTPUT_STRING("endif\n");
                }
                else
                {
                    if (flags_to_write)
                    {
                        OUTPUT_STRING("load16z tmp1, esi, 1\n");
                        OUTPUT_STRING("load16z tmp2, edi, 1\n");
                        OUTPUT_STRING("and tmp3, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp3, tmp3, 2, -2\n");
                        OUTPUT_STRING("add esi, esi, tmp3\n");
                        OUTPUT_STRING("add edi, edi, tmp3\n");

                        // the helper inserts the result into tmp6: only the flags are used
                        OUTPUT_STRING("mov tmp6, 0\n");
                        SR_llasm_helper_add_16(UD_Icmp, LR_TMP6, LR_TMP1, LR_TMP2, 0);
                    }
                    else
                    {
                        OUTPUT_STRING("and tmp3, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp3, tmp3, 2, -2\n");
                        OUTPUT_STRING("add esi, esi, tmp3\n");
                        OUTPUT_STRING("add edi, edi, tmp3\n");
                    }
                }
            }
            break;
        case UD_Icmpsd:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("ifnz ecx\n");

                    if (ud_obj.pfx_repne)
                    {
                        OUTPUT_STRING("REPNE_CMPSD\n");
                    }
                    else
                    {
                        OUTPUT_STRING("REPE_CMPSD\n");
                    }

                    if (flags_to_write)
                    {
                        /* the last compared pair is in front of esi and edi */
                        OUTPUT_STRING("and tmp3, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp3, tmp3, 4, -4\n");
                        OUTPUT_STRING("sub tmp1, esi, tmp3\n");
                        OUTPUT_STRING("sub tmp2, edi, tmp3\n");
                        OUTPUT_STRING("load tmp1, tmp1, 1\n");
                        OUTPUT_STRING("load tmp2, tmp2, 1\n");

                        SR_llasm_helper_add_32(UD_Icmp, LR_TMP6, LR_TMP1, LR_TMP2, 0);
                    }

                    OUTPUT_STRING("endif\n");
                }
                else
                {
                    if (flags_to_write)
                    {
                        OUTPUT_STRING("load tmp1, esi, 1\n");
                        OUTPUT_STRING("load tmp2, edi, 1\n");
                        OUTPUT_STRING("and tmp3, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp3, tmp3, 4, -4\n");
                        OUTPUT_STRING("add esi, esi, tmp3\n");
                        OUTPUT_STRING("add edi, edi, tmp3\n");

                        SR_llasm_helper_add_32(UD_Icmp, LR_TMP6, LR_TMP1, LR_TMP2, 0);
                    }
                    else
                    {
                        OUTPUT_STRING("and tmp3, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp3, tmp3, 4, -4\n");
                        OUTPUT_STRING("add esi, esi, tmp3\n");
                        OUTPUT_STRING("add edi, edi, tmp3\n");
                    }
                }
            }
            break;
        case UD_Icwd:
            {
                /* no flags affected */

                OUTPUT_STRING("ext16s tmp1, eax\n");
                OUTPUT_STRING("lshr tmp1, tmp1, 16\n");
                OUTPUT_STRING("and edx, edx, 0xffff0000\n");
                OUTPUT_STRING("or edx, edx, tmp1\n");
            }
            break;
        case UD_Icwde:
            {
                /* no flags affected */

                OUTPUT_STRING("ext16s eax, eax\n");
            }
            break;
        case UD_Idec:
        case UD_Iinc:
            {
                /* CF - not modified, OS,SF,ZF,AF,PF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (SR_llasm_helper_dec_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base)))
                        {
                            flags_write = flags_to_write;
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (SR_llasm_helper_dec_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base)))
                        {
                            flags_write = flags_to_write;
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (SR_llasm_helper_dec_8(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), 0))
                        {
                            flags_write = flags_to_write;
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (SR_llasm_helper_dec_8(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), 8))
                        {
                            flags_write = flags_to_write;
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                        if (SR_llasm_helper_dec_32(ud_obj.mnemonic, LR_TMP1))
                        {
                            flags_write = flags_to_write;
                        }

                        SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                        if (SR_llasm_helper_dec_16(ud_obj.mnemonic, LR_TMP1))
                        {
                            flags_write = flags_to_write;
                        }

                        SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                        if (SR_llasm_helper_dec_8(ud_obj.mnemonic, LR_TMP1, 0))
                        {
                            flags_write = flags_to_write;
                        }

                        SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                    }
                }
            }
            break;
        case UD_Idiv:
            {
                /* CF,OF,SF,ZF,AF,PF undefined */
                int zero_extended;

                zero_extended = 0;

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (output->has_label == 0)
                        {
                            zero_extended = SR_check_extended_value(Entry, cur_ofs, 0);
                        }

                        OUTPUT_PARAMSTRING("%s %s\n", ((zero_extended) ? "DIV_64_ZE" : "DIV_64"), X86REGSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        OUTPUT_PARAMSTRING("and tmp1, %s, 0xffff\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("DIV_32 tmp1\n");
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        OUTPUT_PARAMSTRING("and tmp1, %s, 0xff\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("DIV_16 tmp1\n");
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("and tmp1, tmp1, 0xff\n");
                        OUTPUT_STRING("DIV_16 tmp1\n");
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP3);

                        if (output->has_label == 0)
                        {
                            zero_extended = SR_check_extended_value(Entry, cur_ofs, 0);
                        }

                        OUTPUT_PARAMSTRING("%s tmp3\n", ((zero_extended) ? "DIV_64_ZE" : "DIV_64"));
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP2, READ16TO32ZERO);

                        OUTPUT_STRING("DIV_32 tmp2\n");
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP2, READ8TO32ZERO);

                        OUTPUT_STRING("DIV_16 tmp2\n");
                    }
                }
            }
            break;
        case UD_Ienter:
            {
                /* no flags affected */
                uint32_t NestingLevel, Size, Level;

                Size = SR_disassemble_get_value(&(ud_obj.operand[0]), ZERO_EXTEND);
                NestingLevel = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) % 32;

                if (NestingLevel == 0)
                {
                    OUTPUT_STRING("PUSH ebp\n");
                    OUTPUT_STRING("mov ebp, esp\n");
                    if (Size != 0)
                    {
                        OUTPUT_PARAMSTRING("sub esp, esp, 0x%x\n", Size);
                    }
                }
                else
                {
                    OUTPUT_STRING("PUSH ebp\n");
                    OUTPUT_STRING("mov tmp1, esp\n");

                    if (NestingLevel > 1)
                    {
                        for (Level = 1; Level < NestingLevel; Level++)
                        {
                            OUTPUT_STRING("sub ebp, ebp, 4\n");
                            OUTPUT_STRING("load tmp2, ebp, 4\n");
                            OUTPUT_STRING("PUSH tmp2\n");
                        }
                    }

                    OUTPUT_STRING("PUSH tmp1\n");
                    OUTPUT_STRING("mov ebp, tmp1\n");

                    if (Size != 0)
                    {
                        OUTPUT_PARAMSTRING("sub esp, esp, 0x%x\n", Size);
                    }
                }
            }
            break;
        case UD_Iidiv:
            {
                /* CF,OF,SF,ZF,AF,PF undefined */
                int sign_extended;

                sign_extended = 0;

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (output->has_label == 0)
                        {
                            sign_extended = SR_check_extended_value(Entry, cur_ofs, 1);
                        }

                        OUTPUT_PARAMSTRING("%s %s\n", ((sign_extended) ? "IDIV_64_SE" : "IDIV_64"), X86REGSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        OUTPUT_PARAMSTRING("ext16s tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("IDIV_32 tmp1\n");
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        OUTPUT_PARAMSTRING("ext8s tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("IDIV_16 tmp1\n");
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("ext8s tmp1, tmp1\n");
                        OUTPUT_STRING("IDIV_16 tmp1\n");
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP3);

                        if (output->has_label == 0)
                        {
                            sign_extended = SR_check_extended_value(Entry, cur_ofs, 1);
                        }

                        OUTPUT_PARAMSTRING("%s tmp3\n", ((sign_extended) ? "IDIV_64_SE" : "IDIV_64"));
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, SIGN_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP3, READ16TO32SIGN);

                        OUTPUT_STRING("IDIV_32 tmp3\n");
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, SIGN_EXTEND, &memadr);

                        SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP3, READ8TO32SIGN);

                        OUTPUT_STRING("IDIV_16 tmp3\n");
                    }
                }
            }
            break;
        case UD_Iimul:
            {
                /* SF,ZF,AF,PF undefined, CF,OF - modified */

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    /* one-operand form */
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                        {
                            OUTPUT_PARAMSTRING("imul eax, edx, eax, %s\n", X86REGSTR(ud_obj.operand[0].base));

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ashr tmp2, eax, 31\n");
                                OUTPUT_STRING("cmoveq edx, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                        {
                            OUTPUT_STRING("ext16s tmp1, eax\n");
                            OUTPUT_PARAMSTRING("ext16s tmp2, %s\n", X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                            OUTPUT_STRING("ins16 eax, eax, tmp1\n");
                            OUTPUT_STRING("lshr tmp2, tmp1, 16\n");
                            OUTPUT_STRING("and edx, edx, 0xffff0000\n");
                            OUTPUT_STRING("or edx, edx, tmp2\n");

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext16s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                        {
                            OUTPUT_STRING("ext8s tmp1, eax\n");
                            OUTPUT_PARAMSTRING("ext8s tmp2, %s\n", X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                            OUTPUT_STRING("ins16 eax, eax, tmp1\n");

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext8s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                        {
                            OUTPUT_STRING("ext8s tmp1, eax\n");
                            OUTPUT_PARAMSTRING("lshr tmp2, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_STRING("ext8s tmp2, tmp2\n");
                            OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                            OUTPUT_STRING("ins16 eax, eax, tmp1\n");

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext8s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                        }
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 32)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            OUTPUT_STRING("imul eax, edx, eax, tmp1\n");

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ashr tmp2, eax, 31\n");
                                OUTPUT_STRING("cmoveq edx, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                        }
                        else if (ud_obj.operand[0].size == 16)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP2, READ16TO32SIGN);

                            OUTPUT_STRING("ext16s tmp1, eax\n");
                            OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                            OUTPUT_STRING("ins16 eax, eax, tmp1\n");
                            OUTPUT_STRING("lshr tmp2, tmp1, 16\n");
                            OUTPUT_STRING("and edx, edx, 0xffff0000\n");
                            OUTPUT_STRING("or edx, edx, tmp2\n");

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext16s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                        }
                        else if (ud_obj.operand[0].size == 8)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP2, READ8TO32SIGN);

                            OUTPUT_STRING("ext8s tmp1, eax\n");
                            OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                            OUTPUT_STRING("ins16 eax, eax, tmp1\n");

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext8s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                        }
                    }
                }
                else if (ud_obj.operand[2].type != UD_NONE)
                {
                    /* three-operand form */
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[2]), SIGN_EXTEND);

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                OUTPUT_PARAMSTRING("imul %s, tmp1, %s, %i\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[1].base), value);

                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_PARAMSTRING("ashr tmp2, %s, 31\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mul %s, %s, %i\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[1].base), value);
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[2]), SIGN_EXTEND);

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                OUTPUT_PARAMSTRING("imul %s, tmp1, tmp1, %i\n", X86REGSTR(ud_obj.operand[0].base), value);

                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_PARAMSTRING("ashr tmp2, %s, 31\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mul %s, tmp1, %i\n", X86REGSTR(ud_obj.operand[0].base), value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[2]), SIGN_EXTEND);


                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                OUTPUT_PARAMSTRING("ext16s tmp1, %s\n", X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("mul tmp1, tmp1, %i\n", value);
                                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));

                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext16s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mul tmp1, %s, %i\n", X862LLSTR(ud_obj.operand[1].base), value);
                                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[2]), SIGN_EXTEND);

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32SIGN);

                            OUTPUT_PARAMSTRING("mul tmp1, tmp1, %i\n", value);
                            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext16s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                        }
                    }
                }
                else
                {
                    /* two-operand form */
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                OUTPUT_PARAMSTRING("imul %s, tmp1, %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[1].base));

                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_PARAMSTRING("ashr tmp2, %s, 31\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mul %s, %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[1].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                OUTPUT_PARAMSTRING("imul %s, tmp1, %s, tmp1\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));

                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_PARAMSTRING("ashr tmp2, %s, 31\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mul %s, %s, tmp1\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                OUTPUT_PARAMSTRING("ext16s tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("ext16s tmp2, %s\n", X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));

                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext16s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mul tmp1, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP2, READ16TO32SIGN);

                            if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                OUTPUT_PARAMSTRING("ext16s tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));

                                SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                                OUTPUT_STRING("ext16s tmp2, tmp1\n");
                                OUTPUT_STRING("cmoveq tmp1, tmp2, tmp3, 0, CF | OF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp3\n");
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mul tmp1, %s, tmp2\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                    }
                }
            }
            break;
        case UD_Iin:
            {
                /* no flags affected */

                if (ud_obj.operand[1].type == UD_OP_REG)
                {
                    OUTPUT_PARAMSTRING("IN_%s_DX\n", X86REGSTR(ud_obj.operand[0].base));
                }
                else
                {
                    OUTPUT_PARAMSTRING("IN_%s_IMM 0x%x\n", X86REGSTR(ud_obj.operand[0].base), ud_obj.operand[1].lval.ubyte);
                }
            }
            break;
        case UD_Idaa:
        case UD_Idas:
        case UD_Iaaa:
        case UD_Iaas:
            {
                /* daa, das: CF, AF, SF, ZF, PF - modified, OF - undefined (cleared);
                 * aaa, aas: CF, AF - modified, OF, SF, ZF, PF - undefined (of al; OF cleared);
                 * as the 386 and later do them (aaa: ax + 106h; aas: ax - 6, ah - 1) */
                uint_fast32_t flags;

                flags = flags_to_write & (FL_CARRY | FL_ADJUST | FL_SIGN | FL_ZERO | FL_PARITY | FL_OVERFLOW);

                // tmp4: (al & 0x0f) > 9 or AF
                OUTPUT_STRING("and tmp1, eax, 0xff\n");
                OUTPUT_STRING("and tmp3, tmp1, 0x0f\n");
                OUTPUT_STRING("cmovugt tmp3, 9, tmp4, 1, 0\n");
                OUTPUT_STRING("and tmp5, eflags, AF\n");
                OUTPUT_STRING("cmovz tmp5, tmp5, 0, 1\n");
                OUTPUT_STRING("or tmp4, tmp4, tmp5\n");

                if (ud_obj.mnemonic == UD_Idaa || ud_obj.mnemonic == UD_Idas)
                {
                    const char *op = (ud_obj.mnemonic == UD_Idaa) ? "add" : "sub";

                    OUTPUT_STRING("and tmp2, eflags, CF\n");
                    // tmp7: al +- 6
                    OUTPUT_STRING("cmovz tmp4, tmp6, 0, 6\n");
                    OUTPUT_PARAMSTRING("%s tmp7, tmp1, tmp6\n", op);
                    // tmp3: CF = the old CF, or a carry (borrow) of al +- 6
                    if (ud_obj.mnemonic == UD_Idaa)
                    {
                        OUTPUT_STRING("cmovugt tmp1, 0xf9, tmp3, 1, 0\n");
                    }
                    else
                    {
                        OUTPUT_STRING("cmovult tmp1, 6, tmp3, 1, 0\n");
                    }
                    OUTPUT_STRING("and tmp3, tmp3, tmp4\n");
                    OUTPUT_STRING("or tmp3, tmp3, tmp2\n");
                    // the old al > 99h or the old CF: al +- 60h, CF
                    OUTPUT_STRING("cmovugt tmp1, 0x99, tmp5, 1, 0\n");
                    OUTPUT_STRING("or tmp5, tmp5, tmp2\n");
                    OUTPUT_STRING("cmovz tmp5, tmp6, 0, 0x60\n");
                    OUTPUT_PARAMSTRING("%s tmp7, tmp7, tmp6\n", op);
                    OUTPUT_STRING("or tmp3, tmp3, tmp5\n");
                    OUTPUT_STRING("ins8ll eax, eax, tmp7\n");
                }
                else
                {
                    if (ud_obj.mnemonic == UD_Iaaa)
                    {
                        OUTPUT_STRING("cmovz tmp4, tmp6, 0, 0x106\n");
                        OUTPUT_STRING("add tmp7, eax, tmp6\n");
                    }
                    else
                    {
                        OUTPUT_STRING("cmovz tmp4, tmp6, 0, 6\n");
                        OUTPUT_STRING("sub tmp7, eax, tmp6\n");
                        OUTPUT_STRING("cmovz tmp4, tmp6, 0, 0x100\n");
                        OUTPUT_STRING("sub tmp7, tmp7, tmp6\n");
                    }
                    OUTPUT_STRING("and tmp7, tmp7, 0xff0f\n");
                    OUTPUT_STRING("ins16 eax, eax, tmp7\n");
                    OUTPUT_STRING("mov tmp3, tmp4\n");
                }

                if (flags)
                {
                    SR_disassemble_change_flags(cOutput, flags, 0, 0);
                }
                if (flags & FL_CARRY)
                {
                    OUTPUT_STRING("or eflags, eflags, tmp3\n");
                }
                if (flags & FL_ADJUST)
                {
                    OUTPUT_STRING("cmovz tmp4, tmp4, 0, AF\n");
                    OUTPUT_STRING("or eflags, eflags, tmp4\n");
                }
                SR_disassemble_set_flags_AZSP(cOutput, LR_TMP7, LR_TMP5, 8, 0, ud_obj.mnemonic, flags & (FL_SIGN | FL_ZERO | FL_PARITY));
            }
            break;
        case UD_Iud2:
            {
                /* all flags modified: #UD, interrupt 6; the flow ends here, so if the
                 * handler returns, it is to the caller (as ret) */

                last_instruction = -1;

                OUTPUT_STRING("INT 6\n");
                OUTPUT_STRING("POP tmp1\n");
                OUTPUT_STRING("tcall tmp1\n");
            }
            break;
        case UD_Ixgetbv:
            {
                /* no flags affected: XCR0 = x87 and SSE state, no AVX (the CRT of MSVC
                 * checks it after cpuid) */

                OUTPUT_STRING("mov eax, 3\n");
                OUTPUT_STRING("mov edx, 0\n");
            }
            break;
        case UD_Iint:
        case UD_Iint1:
        case UD_Iint3:
            {
                /* all flags modified */

                unsigned int intno;

                if (ud_obj.mnemonic == UD_Iint1)
                {
                    intno = 1;
                }
                else if (ud_obj.mnemonic == UD_Iint3)
                {
                    intno = 3;
                }
                else
                {
                    intno = ud_obj.operand[0].lval.ubyte;
                }

                OUTPUT_PARAMSTRING("INT %i\n", intno);
            }
            break;
        case UD_Iiretd:
            {
                /* all flags modified */

                // push dword [esp+8] / popfd / retn 8, as the other backends get it:
                // POPFD is a call, so no temporary may be live across it
                last_instruction = -1;

                OUTPUT_STRING("add tmpadr, esp, 8\n");
                OUTPUT_STRING("load tmp1, tmpadr, 4\n");
                OUTPUT_STRING("PUSH tmp1\n");
                OUTPUT_STRING("POPFD\n");
                OUTPUT_STRING("POP tmp1\n");
                OUTPUT_STRING("add esp, esp, 8\n");
                OUTPUT_STRING("tcall tmp1\n");
            }
            break;
        case UD_Ija:
        case UD_Ijae:
        case UD_Ijb:
        case UD_Ijbe:
        case UD_Ijg:
        case UD_Ijge:
        case UD_Ijl:
        case UD_Ijle:
        case UD_Ijp:
        case UD_Ijnp:
        case UD_Ijns:
        case UD_Ijnz:
        case UD_Ijs:
        case UD_Ijz:
        case UD_Ijo:
        case UD_Ijno:
            {
                /* no flags affected */

                int optimize_cond, jumpifzero, prev_inst_ok;
                uint_fast32_t opt_flags;

                last_instruction = 1;

                optimize_cond = 0;
                if ((flags_to_write == 0) && (output->has_label == 0))
                {
                    output_data *prev_output;

                    prev_output = section_output_list_FindEntryEqualOrLower(Entry, cur_ofs - 1);

                    jumpifzero = 0;
                    switch (ud_obj.mnemonic)
                    {
                        case UD_Ijz:
                            jumpifzero = 1;
                            // fallthrough
                        case UD_Ijnz:
                            opt_flags = FL_INST_Z;
                            break;

                        case UD_Ijs:
                            jumpifzero = 1;
                            // fallthrough
                        case UD_Ijns:
                            opt_flags = FL_INST_S;
                            break;

                        case UD_Ijb:
                            jumpifzero = 1;
                            // fallthrough
                        case UD_Ijae:
                            opt_flags = FL_INST_B;
                            break;

                        case UD_Ija:
                            jumpifzero = 1;
                            // fallthrough
                        case UD_Ijbe:
                            opt_flags = FL_INST_A;
                            break;

                        case UD_Ijl:
                            jumpifzero = 1;
                            // fallthrough
                        case UD_Ijge:
                            opt_flags = FL_INST_L;
                            break;

                        case UD_Ijg:
                            jumpifzero = 1;
                            // fallthrough
                        case UD_Ijle:
                            opt_flags = FL_INST_G;
                            break;

                        default:
                            opt_flags = 0;
                            break;
                    }

                    if ((opt_flags != 0) && (prev_output != NULL))
                    {
                        ud_t ud_prev;

                        SR_ud_init(&ud_prev, SR_UD_MODE);

                        SR_ud_set_input(&ud_prev, &(section[Entry].adr[prev_output->ofs]), prev_output->len + 1, section[Entry].start + prev_output->ofs);

                        prev_inst_ok = 0;
                        if ((prev_output->len + 1) == SR_ud_decode(&ud_prev))
                        {
                            prev_inst_ok = 1;
                        }

                        while (prev_inst_ok)
                        {
                            if ((prev_output->has_label == 0) &&
                                ((ud_prev.mnemonic == UD_Ilea) ||
                                 (ud_prev.mnemonic == UD_Imovsx) ||
                                 (ud_prev.mnemonic == UD_Imovzx) ||
                                 ((ud_prev.mnemonic == UD_Imov) &&
                                  (ud_obj.pfx_seg == UD_R_CS ||
                                   ud_obj.pfx_seg == UD_R_DS ||
                                   ud_obj.pfx_seg == UD_R_ES ||
                                   ud_obj.pfx_seg == UD_R_SS ||
                                   ud_obj.pfx_seg == UD_NONE
                                  ) &&
                                  (((ud_prev.operand[0].type == UD_OP_REG) &&
                                    ((ud_prev.operand[0].base >= UD_R_EAX && ud_prev.operand[0].base <= UD_R_EDI) ||
                                     (ud_prev.operand[0].base >= UD_R_AX && ud_prev.operand[0].base <= UD_R_DI) ||
                                     (ud_prev.operand[0].base >= UD_R_AL && ud_prev.operand[0].base <= UD_R_BL) ||
                                     (ud_prev.operand[0].base >= UD_R_AH && ud_prev.operand[0].base <= UD_R_BH)
                                    )
                                   ) ||
                                   (ud_prev.operand[0].type == UD_OP_MEM)
                                  ) &&
                                  (((ud_prev.operand[1].type == UD_OP_REG) &&
                                    ((ud_prev.operand[1].base >= UD_R_EAX && ud_prev.operand[1].base <= UD_R_EDI) ||
                                     (ud_prev.operand[1].base >= UD_R_AX && ud_prev.operand[1].base <= UD_R_DI) ||
                                     (ud_prev.operand[1].base >= UD_R_AL && ud_prev.operand[1].base <= UD_R_BL) ||
                                     (ud_prev.operand[1].base >= UD_R_AH && ud_prev.operand[1].base <= UD_R_BH)
                                    )
                                   ) ||
                                   (ud_prev.operand[1].type == UD_OP_MEM) ||
                                   (ud_prev.operand[1].type == UD_OP_IMM)
                                  )
                                 ) ||
                                 (((ud_prev.mnemonic == UD_Ipush) ||
                                   (ud_prev.mnemonic == UD_Ipop)
                                  ) &&
                                  (ud_obj.pfx_seg == UD_R_CS ||
                                   ud_obj.pfx_seg == UD_R_DS ||
                                   ud_obj.pfx_seg == UD_R_ES ||
                                   ud_obj.pfx_seg == UD_R_SS ||
                                   ud_obj.pfx_seg == UD_NONE
                                  )
                                 )
                                )
                               )
                            {
                                prev_inst_ok = 0;

                                prev_output = section_output_list_FindEntryEqualOrLower(Entry, prev_output->ofs - 1);
                                if (prev_output != NULL)
                                {
                                    SR_ud_set_input(&ud_prev, &(section[Entry].adr[prev_output->ofs]), prev_output->len + 1, section[Entry].start + prev_output->ofs);

                                    if ((prev_output->len + 1) == SR_ud_decode(&ud_prev))
                                    {
                                        prev_inst_ok = 1;
                                    }
                                }
                            }
                            else
                            {
                                break;
                            }
                        }

                        if (prev_inst_ok)
                        {
                            // optimize conditional jump without using eflags register

                            if (((ud_prev.mnemonic == UD_Icmp) ||
                                 (ud_prev.mnemonic == UD_Isub) ||
                                 (((opt_flags == FL_INST_Z) ||
                                   (opt_flags == FL_INST_S)
                                  ) &&
                                  ((ud_prev.mnemonic == UD_Iadd) ||
                                   (ud_prev.mnemonic == UD_Idec) ||
                                   (ud_prev.mnemonic == UD_Iinc)
                                  )
                                 ) ||
                                 (((opt_flags == FL_INST_L) ||
                                   (opt_flags == FL_INST_G)
                                  ) &&
                                  (ud_prev.mnemonic == UD_Idec)
                                 )
                                ) &&
                                (((ud_prev.operand[0].type == UD_OP_REG) &&
                                  (ud_prev.operand[0].base >= UD_R_EAX && ud_prev.operand[0].base <= UD_R_EDI)
                                 ) ||
                                 ((ud_prev.operand[0].type == UD_OP_MEM) &&
                                  (ud_prev.operand[0].size == 32)
                                 )
                                )
                               )
                            {
                                // 32-bit cmp, sub, add, dec, inc
                                optimize_cond = 1;
                            }
                            else
                            if (((ud_prev.mnemonic == UD_Itest) ||
                                 (ud_prev.mnemonic == UD_Iand) ||
                                 (ud_prev.mnemonic == UD_Ior) ||
                                 (ud_prev.mnemonic == UD_Ixor)
                                ) &&
                                (((ud_prev.operand[0].type == UD_OP_REG) &&
                                  (ud_prev.operand[0].base >= UD_R_EAX && ud_prev.operand[0].base <= UD_R_EDI)
                                 ) ||
                                 ((ud_prev.operand[0].type == UD_OP_MEM) &&
                                  (ud_prev.operand[0].size == 32)
                                 )
                                )
                               )
                            {
                                // 32-bit test, and, or, xor
                                if (opt_flags == FL_INST_A)
                                {
                                    jumpifzero = !jumpifzero;
                                }
                                optimize_cond = 1;
                            }
                            else
                            if (((ud_prev.mnemonic == UD_Icmp) ||
                                 (ud_prev.mnemonic == UD_Idec) ||
                                 (ud_prev.mnemonic == UD_Iinc)
                                ) &&
                                (opt_flags == FL_INST_Z)
                               )
                            {
                                // 8/16-bit cmp, dec, inc
                                optimize_cond = 1;
                            }
                            else
                            if ((ud_prev.mnemonic == UD_Itest) &&
                                ((opt_flags == FL_INST_Z) ||
                                 (opt_flags == FL_INST_A)
                                )
                               )
                            {
                                // 8/16-bit test
                                if (opt_flags == FL_INST_A)
                                {
                                    jumpifzero = !jumpifzero;
                                }
                                optimize_cond = 1;
                            }
                        }

                        if (!optimize_cond)
                        {
                            //printf("loc_%x: %s ; %s\n", (uint32_t)(section[Entry].start + prev_output->ofs), prev_output->str, output->str);
                        }
                    }
                }

                if (fixup[0] == NULL &&
                    ud_obj.operand[0].type == UD_OP_JIMM &&
                    (ud_obj.operand[0].size == 32 || ud_obj.operand[0].size == 8 || (real_mode && ud_obj.operand[0].size == 16))
                    )
                {
                    uint32_t address;
                    extrn_data *extrnadr;
                    int backward;

                    if (real_mode)
                    {
                        // 16-bit code: IP wraps in the 64 KiB of CS, as the code search has it
                        address = (uint32_t) SR_real16_near_target((uint_fast32_t) ud_obj.pc, SR_real16_rel(&(ud_obj.operand[0])));
                        backward = (address < (uint32_t) ud_obj.pc) ? 1 : 0;
                    }
                    else if (ud_obj.operand[0].size == 32)
                    {
                        backward = (ud_obj.operand[0].lval.sdword < 0)?1:0;
                        address = ud_obj.operand[0].lval.sdword + (uint32_t) ud_obj.pc;
                    }
                    else
                    {
                        backward = (ud_obj.operand[0].lval.sbyte < 0)?1:0;
                        address = ud_obj.operand[0].lval.sbyte + (uint32_t) ud_obj.pc;
                    }

                    extrnadr = SR_disassemble_find_proc(Entry, address);

                    if (extrnadr != NULL)
                    {
                        strcpy(cAddress, extrnadr->proc);
                    }
                    else
                    {
                        SR_get_label(cAddress, address);
                    }

                    if (optimize_cond)
                    {
                        flags_read = opt_flags;

                        if (backward)
                        {
                            OUTPUT_ACTION("ACTION_OPTIMIZED_CONDITIONAL_JUMP_BACKWARD\n");
                        }
                        else
                        {
                            OUTPUT_ACTION("ACTION_OPTIMIZED_CONDITIONAL_JUMP_FORWARD\n");
                        }

                        if (jumpifzero)
                        {
                            OUTPUT_PARAMSTRING("ctcallz tmpcnd, %s\n", cAddress);
                        }
                        else
                        {
                            OUTPUT_PARAMSTRING("ctcallnz tmpcnd, %s\n", cAddress);
                        }
                    }
                    else
                    {
                        if (backward)
                        {
                            OUTPUT_ACTION("ACTION_CONDITIONAL_JUMP_BACKWARD\n");
                        }
                        else
                        {
                            OUTPUT_ACTION("ACTION_CONDITIONAL_JUMP_FORWARD\n");
                        }


                        if ((ud_obj.mnemonic == UD_Ijz) || (ud_obj.mnemonic == UD_Ijnz))
                        {
                            OUTPUT_STRING("and tmp1, eflags, ZF\n");
                            jumpifzero = (ud_obj.mnemonic == UD_Ijz)?0:1;
                        }
                        else if ((ud_obj.mnemonic == UD_Ijs) || (ud_obj.mnemonic == UD_Ijns))
                        {
                            OUTPUT_STRING("and tmp1, eflags, SF\n");
                            jumpifzero = (ud_obj.mnemonic == UD_Ijs)?0:1;
                        }
                        else if ((ud_obj.mnemonic == UD_Ijp) || (ud_obj.mnemonic == UD_Ijnp))
                        {
                            OUTPUT_STRING("and tmp1, eflags, PF\n");
                            jumpifzero = (ud_obj.mnemonic == UD_Ijp)?0:1;
                        }
                        else if ((ud_obj.mnemonic == UD_Ijo) || (ud_obj.mnemonic == UD_Ijno))
                        {
                            OUTPUT_STRING("and tmp1, eflags, OF\n");
                            jumpifzero = (ud_obj.mnemonic == UD_Ijo)?0:1;
                        }
                        else if ((ud_obj.mnemonic == UD_Ijb) || (ud_obj.mnemonic == UD_Ijae))
                        {
                            OUTPUT_STRING("and tmp1, eflags, CF\n");
                            jumpifzero = (ud_obj.mnemonic == UD_Ijb)?0:1;
                        }
                        else if ((ud_obj.mnemonic == UD_Ijbe) || (ud_obj.mnemonic == UD_Ija))
                        {
                            OUTPUT_STRING("and tmp1, eflags, ZF | CF\n");
                            jumpifzero = (ud_obj.mnemonic == UD_Ijbe)?0:1;
                        }
                        else if ((ud_obj.mnemonic == UD_Ijl) || (ud_obj.mnemonic == UD_Ijge))
                        {
                            OUTPUT_STRING("lshr tmp1, eflags, OF_SHIFT - SF_SHIFT\n");
                            OUTPUT_STRING("xor tmp1, tmp1, eflags\n");
                            OUTPUT_STRING("and tmp1, tmp1, SF\n");
                            jumpifzero = (ud_obj.mnemonic == UD_Ijl)?0:1;
                        }
                        else //if ((ud_obj.mnemonic == UD_Ijle) || (ud_obj.mnemonic == UD_Ijg))
                        {
                            OUTPUT_STRING("lshr tmp1, eflags, SF_SHIFT - ZF_SHIFT\n");
                            OUTPUT_STRING("lshr tmp2, eflags, OF_SHIFT - ZF_SHIFT\n");
                            OUTPUT_STRING("xor tmp1, tmp1, tmp2\n");
                            OUTPUT_STRING("or tmp1, tmp1, eflags\n");
                            OUTPUT_STRING("and tmp1, tmp1, ZF\n");
                            jumpifzero = (ud_obj.mnemonic == UD_Ijle)?0:1;
                        }


                        if (jumpifzero)
                        {
                            OUTPUT_PARAMSTRING("ctcallz tmp1, %s\n", cAddress);
                        }
                        else
                        {
                            OUTPUT_PARAMSTRING("ctcallnz tmp1, %s\n", cAddress);
                        }
                    }


                    SR_add_label(Entry, cur_ofs + decoded_length);
                }
            }
            break;
        case UD_Ijcxz:
        case UD_Ijecxz:
            {
                /* no flags affected */

                uint32_t address;
                extrn_data *extrnadr;
                int backward;

                last_instruction = 1;

                if (ud_obj.operand[0].size == 32)
                {
                    backward = (ud_obj.operand[0].lval.sdword < 0)?1:0;
                    address = ud_obj.operand[0].lval.sdword + (uint32_t) ud_obj.pc;
                }
                else
                {
                    backward = (ud_obj.operand[0].lval.sbyte < 0)?1:0;
                    address = ud_obj.operand[0].lval.sbyte + (uint32_t) ud_obj.pc;
                }

                extrnadr = SR_disassemble_find_proc(Entry, address);

                if (extrnadr != NULL)
                {
                    strcpy(cAddress, extrnadr->proc);
                }
                else
                {
                    SR_get_label(cAddress, address);
                }

                if (backward)
                {
                    OUTPUT_STRING("ACTION_CONDITIONAL_JUMP_BACKWARD\n");
                }
                else
                {
                    OUTPUT_STRING("ACTION_CONDITIONAL_JUMP_FORWARD\n");
                }

                if (ud_obj.mnemonic == UD_Ijcxz)
                {
                    // jcxz (address-size prefix) tests cx only
                    OUTPUT_STRING("and tmp1, ecx, 0xffff\n");
                    OUTPUT_PARAMSTRING("ctcallz tmp1, %s\n", cAddress);
                }
                else
                {
                    OUTPUT_PARAMSTRING("ctcallz ecx, %s\n", cAddress);
                }

                SR_add_label(Entry, cur_ofs + decoded_length);
            }
            break;
        case UD_Ijmp:
            {
                /* no flags affected */

                last_instruction = -1;

                if (fixup[0] == NULL &&
                    ud_obj.operand[0].type == UD_OP_JIMM &&
                    (ud_obj.operand[0].size == 32 || ud_obj.operand[0].size == 8)
                    )
                {
                    uint32_t address;
                    extrn_data *extrnadr;
                    int backward, shortjump;

                    if (ud_obj.operand[0].size == 32)
                    {
                        shortjump = 0;
                        backward = (ud_obj.operand[0].lval.sdword < 0)?1:0;
                        address = ud_obj.operand[0].lval.sdword + (uint32_t) ud_obj.pc;
                    }
                    else
                    {
                        shortjump = 1;
                        backward = (ud_obj.operand[0].lval.sbyte < 0)?1:0;
                        address = ud_obj.operand[0].lval.sbyte + (uint32_t) ud_obj.pc;
                    }

                    extrnadr = SR_disassemble_find_proc(Entry, address);

                    if (extrnadr != NULL)
                    {
                        strcpy(cAddress, extrnadr->proc);
                    }
                    else
                    {
                        SR_get_label(cAddress, address);
                    }

                    if (shortjump)
                    {
                        if (backward)
                        {
                            OUTPUT_ACTION("ACTION_UNCONDITIONAL_SHORT_JUMP_BACKWARD\n");
                        }
                        else
                        {
                            OUTPUT_ACTION("ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD\n");
                        }
                    }
                    else
                    {
                        OUTPUT_ACTION("ACTION_UNCONDITIONAL_JUMP\n");
                    }

                    OUTPUT_PARAMSTRING("tcall %s\n", cAddress);
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM &&
                         ud_obj.operand[0].size == 32)
                {
                    if (extrn[0] != NULL && extrn[0]->is_import)
                    {
                        if (ud_obj.operand[0].base == UD_NONE &&
                            ud_obj.operand[0].index == UD_NONE
                           )
                        {
                            OUTPUT_ACTION("ACTION_UNCONDITIONAL_JUMP\n");
                            OUTPUT_PARAMSTRING("tcall %s\n", extrn[0]->proc);
                        }
                    }
                    else
                    {
                        OUTPUT_ACTION("ACTION_UNCONDITIONAL_JUMP\n");

                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                        if (SR_is_guest_address_jump((uint32_t) ud_obj.insn_offset))
                        {
                            OUTPUT_STRING("call x86_resolve_guest_code tmp1\n");
                            OUTPUT_STRING("tcall tmp0\n");
                        }
                        else
                        {
                            OUTPUT_STRING("tcall tmp1\n");
                        }
                    }
                }
                else if (fixup[0] == NULL &&
                         ud_obj.operand[0].type == UD_OP_REG &&
                         ud_obj.operand[0].size == 32)
                {
                    OUTPUT_ACTION("ACTION_UNCONDITIONAL_JUMP\n");

                    if (SR_is_guest_address_jump((uint32_t) ud_obj.insn_offset))
                    {
                        // the register holds an address of the guest's code
                        OUTPUT_PARAMSTRING("call x86_resolve_guest_code %s\n", X86REGSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("tcall tmp0\n");
                    }
                    else
                    {
                        OUTPUT_PARAMSTRING("tcall %s\n", X86REGSTR(ud_obj.operand[0].base));
                    }
                }
            }
            break;
        case UD_Ilahf:
            {
                /* no flags affected */
                OUTPUT_STRING("ins8hl eax, eax, eflags\n");
            }
            break;
        case UD_Ilea:
            {
                /* no flags affected */

                if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                {
                    SR_disassemble_get_memory_address(cOutput, X862LLREG(ud_obj.operand[0].base), &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_REG, &memadr);

                    if (int_stub_found && fixup[1] != NULL && extrn[1] == NULL &&
                        fixup[1]->tsec == int_stub_section && fixup[1]->tofs >= 0 && (uint_fast32_t)fixup[1]->tofs == int_stub_offset)
                    {
                        /* the address of stub N of the table `int N / ret` (int_stub_table
                         * of SR.cfg), which the program enters by a jump or a return:
                         * sr_int_stub does the stub (SR_output.c), with the stub's
                         * address in sr_int_stub_address */
                        OUTPUT_PARAMSTRING("store %s, sr_int_stub_address, 4\n", X86REGSTR(ud_obj.operand[0].base));
                        OUTPUT_PARAMSTRING("mov %s, sr_int_stub\n", X86REGSTR(ud_obj.operand[0].base));
                        int_stub_used = 1;
                    }
                }
                else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                {
                    // the low 16 bits of the address (the address size of 32 bits)
                    SR_disassemble_get_memory_address(cOutput, LR_TMP1, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_REG, &memadr);
                    OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                }
            }
            break;
        case UD_Ileave:
            {
                /* no flags affected */

                OUTPUT_STRING("mov esp, ebp\n");
                OUTPUT_STRING("POP ebp\n");
            }
            break;
        case UD_Ilodsb:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    SR_llasm_helper_rep_lods(8);
                }
                else
                {
                    OUTPUT_STRING("load8z tmp1, esi, 1\n");
                    OUTPUT_STRING("and eax, eax, 0xffffff00\n");
                    OUTPUT_STRING("or eax, eax, tmp1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 1, -1\n");
                    OUTPUT_STRING("add esi, esi, tmp2\n");
                }


            }
            break;
        case UD_Ilodsd:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    SR_llasm_helper_rep_lods(32);
                }
                else
                {
                    OUTPUT_STRING("load eax, esi, 1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 4, -4\n");
                    OUTPUT_STRING("add esi, esi, tmp2\n");
                }
            }
            break;
        case UD_Ilodsw:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    SR_llasm_helper_rep_lods(16);
                }
                else
                {
                    OUTPUT_STRING("load16z tmp1, esi, 1\n");
                    OUTPUT_STRING("and eax, eax, 0xffff0000\n");
                    OUTPUT_STRING("or eax, eax, tmp1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 2, -2\n");
                    OUTPUT_STRING("add esi, esi, tmp2\n");
                }
            }
            break;
        case UD_Iloop:
        case UD_Iloope:
        case UD_Iloopne:
            {
                /* no flags affected */

                uint32_t address;
                extrn_data *extrnadr;
                int backward;
                const char *count_reg;

                last_instruction = 1;

                if (ud_obj.operand[0].size == 32)
                {
                    backward = (ud_obj.operand[0].lval.sdword < 0)?1:0;
                    address = ud_obj.operand[0].lval.sdword + (uint32_t) ud_obj.pc;
                }
                else
                {
                    backward = (ud_obj.operand[0].lval.sbyte < 0)?1:0;
                    address = ud_obj.operand[0].lval.sbyte + (uint32_t) ud_obj.pc;
                }

                extrnadr = SR_disassemble_find_proc(Entry, address);

                if (extrnadr != NULL)
                {
                    strcpy(cAddress, extrnadr->proc);
                }
                else
                {
                    SR_get_label(cAddress, address);
                }

                if (backward)
                {
                    OUTPUT_ACTION("ACTION_LOOP_BACKWARD\n");
                }
                else
                {
                    OUTPUT_ACTION("ACTION_LOOP_FORWARD\n");
                }

                if (ud_obj.adr_mode == 16)
                {
                    OUTPUT_STRING("sub tmp3, ecx, 1\n");
                    OUTPUT_STRING("ins16 ecx, ecx, tmp3\n");
                    OUTPUT_STRING("and tmpcnd, ecx, 0xffff\n");
                    count_reg = "tmpcnd";
                }
                else
                {
                    OUTPUT_STRING("sub ecx, ecx, 1\n");
                    count_reg = "ecx";
                }

                if (ud_obj.mnemonic == UD_Iloope)
                {
                    OUTPUT_STRING("and tmp1, eflags, ZF\n");
                    OUTPUT_PARAMSTRING("cmovz tmp1, tmp1, 0, %s\n", count_reg);
                    OUTPUT_PARAMSTRING("ctcallnz tmp1, %s\n", cAddress);
                }
                else if (ud_obj.mnemonic == UD_Iloopne)
                {
                    OUTPUT_STRING("and tmp1, eflags, ZF\n");
                    OUTPUT_PARAMSTRING("cmovz tmp1, tmp1, %s, 0\n", count_reg);
                    OUTPUT_PARAMSTRING("ctcallnz tmp1, %s\n", cAddress);
                }
                else
                {
                    OUTPUT_PARAMSTRING("ctcallnz %s, %s\n", count_reg, cAddress);
                }

                SR_add_label(Entry, cur_ofs + decoded_length);
            }
            break;
        case UD_Imov:
        case UD_Ilds:
        case UD_Iles:
        case UD_Ilfs:
        case UD_Ilgs:
        case UD_Ilss:
            {
                if (ud_obj.mnemonic == UD_Imov &&
                    ud_obj.operand[0].type == UD_OP_REG &&
                    ud_obj.operand[1].type == UD_OP_REG &&
                    ( (ud_obj.operand[0].base >= UD_R_CR0 && ud_obj.operand[0].base <= UD_R_DR15) ||
                      (ud_obj.operand[1].base >= UD_R_CR0 && ud_obj.operand[1].base <= UD_R_DR15)
                    ))
                {
                    /* flags undefined */
                    flags_write = FL_COND;
                }
                else
                {
                    /* no flags affected */
                    flags_write = FL_NONE;
                }

                if (ud_obj.mnemonic == UD_Imov &&
                    ud_obj.operand[0].type == UD_OP_REG &&
                    ud_obj.operand[1].type == UD_OP_REG &&
                    (ud_obj.operand[0].base == UD_R_CR0 || ud_obj.operand[1].base == UD_R_CR0)
                    )
                {
                    // CR0 of the DOS extender: READ_CR0 and WRITE_CR0 are macros of the runtime
                    if (ud_obj.operand[1].base == UD_R_CR0 && ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        OUTPUT_PARAMSTRING("READ_CR0 %s\n", X86REGSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base == UD_R_CR0 && ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI)
                    {
                        OUTPUT_PARAMSTRING("WRITE_CR0 %s\n", X86REGSTR(ud_obj.operand[1].base));
                    }
                    break;
                }

                if (ud_obj.mnemonic != UD_Imov &&
                    ud_obj.operand[0].type == UD_OP_REG &&
                    ud_obj.operand[1].type == UD_OP_MEM &&
                    ud_obj.operand[1].size == 0
                    )
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        ud_obj.operand[1].size = 32;
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        ud_obj.operand[1].size = 16;
                    }
                }

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.mnemonic == UD_Imov && !real_mode &&
                        ud_obj.operand[1].type == UD_OP_MEM &&
                        ud_obj.operand[1].base == UD_NONE &&
                        ud_obj.operand[1].index == UD_NONE &&
                        fixup[1] == NULL &&
                        ((ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BH) ||
                         (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI) ||
                         (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                        ) &&
                        (
                         ud_obj.pfx_seg == UD_R_CS ||
                         ud_obj.pfx_seg == UD_R_DS ||
                         ud_obj.pfx_seg == UD_R_ES ||
                         ud_obj.pfx_seg == UD_R_SS ||
                         ud_obj.pfx_seg == UD_NONE
                        )
                       )
                    {
                        // mov reg, [] - memory access with constant address

                        OUTPUT_PARAMSTRING("call x86_mov_reg_mem_%i 0x%x\n", ud_obj.operand[0].size, ud_obj.operand[1].lval.udword);

                        if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                        {
                            OUTPUT_PARAMSTRING("mov %s, tmp0\n", X86REGSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                        {
                            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp0\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                        {
                            OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp0\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else
                        {
                            OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp0\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.mnemonic == UD_Imov &&
                        ud_obj.operand[1].type == UD_OP_MEM &&
                        ud_obj.operand[1].base == UD_NONE &&
                        ud_obj.operand[1].index == UD_NONE &&
                        ud_obj.operand[1].size == 32 &&
                        fixup[1] == NULL &&
                        (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI) &&
                        !platform_dos && ud_obj.pfx_seg == UD_R_FS
                       )
                    {
                        // mov reg, fs:[const]

                        OUTPUT_PARAMSTRING("call x86_read_fs_dword 0x%x\n", ud_obj.operand[1].lval.udword);
                        OUTPUT_PARAMSTRING("mov %s, tmp0\n", X86REGSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.mnemonic == UD_Imov &&
                        ud_obj.operand[1].type == UD_OP_MEM &&
                        (ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI) &&
                        ud_obj.operand[1].index == UD_NONE &&
                        ud_obj.operand[1].lval.udword == 0 &&
                        fixup[1] == NULL &&
                        (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI) &&
                        !platform_dos && ud_obj.pfx_seg == UD_R_FS
                       )
                    {
                        // mov reg, fs:[reg]

                        OUTPUT_PARAMSTRING("call x86_read_fs_dword %s\n", X86REGSTR(ud_obj.operand[1].base));
                        OUTPUT_PARAMSTRING("mov %s, tmp0\n", X86REGSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI)
                            {
                                OUTPUT_PARAMSTRING("mov %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[1].base));
                            }
                            else if (ud_obj.operand[1].base >= UD_R_ES && ud_obj.operand[1].base <= UD_R_GS)
                            {
                                OUTPUT_PARAMSTRING("mov %s, 0\n", X86REGSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            if (extrn[1] != NULL && extrn[1]->is_import)
                            {
                                if (ud_obj.operand[1].base == UD_NONE &&
                                    ud_obj.operand[1].index == UD_NONE
                                   )
                                {
                                    OUTPUT_PARAMSTRING("mov %s, %s\n", X86REGSTR(ud_obj.operand[0].base), extrn[1]->proc);
                                }
                            }
                            else
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_word(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] != NULL && fixup[1]->type != FT_SEGMENT)
                            {
                                SR_get_fixup_label(cAddress, fixup[1], extrn[1]);

                                OUTPUT_PARAMSTRING("mov %s, %s\n", X86REGSTR(ud_obj.operand[0].base), cAddress);
                            }
                            else
                            {
                                uint32_t value;

                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND);
                                if (fixup[1] != NULL)
                                {
                                    // a selector in the low half: the flat one, 0, as mov r32, sreg gets it
                                    value &= 0xffff0000;
                                }

                                OUTPUT_PARAMSTRING("mov %s, 0x%x\n", X86REGSTR(ud_obj.operand[0].base), value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_ES && ud_obj.operand[1].base <= UD_R_GS)
                            {
                                OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                            {
                                OUTPUT_PARAMSTRING("ins16 %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ16TO16);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND);
                            if (fixup[1] != NULL && fixup[1]->type == FT_SEGMENT)
                            {
                                // a selector: the flat one, 0, as mov r16, sreg gets it
                                value = 0;
                            }

                            OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            if (value != 0)
                            {
                                OUTPUT_PARAMSTRING("or %s, %s, 0x%x\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                OUTPUT_PARAMSTRING("ins8ll %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                OUTPUT_PARAMSTRING("ins8lh %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ8TO8LOW);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            if (ud_obj.operand[1].lval.ubyte != 0)
                            {
                                OUTPUT_PARAMSTRING("or %s, %s, 0x%x\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), ud_obj.operand[1].lval.ubyte);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                OUTPUT_PARAMSTRING("ins8hl %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                OUTPUT_PARAMSTRING("ins8hh %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ8TO8HIGH);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            OUTPUT_PARAMSTRING("and %s, %s, 0xffff00ff\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            if (ud_obj.operand[1].lval.ubyte != 0)
                            {
                                OUTPUT_PARAMSTRING("or %s, %s, 0x%x << 8\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), ud_obj.operand[1].lval.ubyte);
                            }
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.mnemonic == UD_Imov && !real_mode &&
                        ud_obj.operand[0].base == UD_NONE &&
                        ud_obj.operand[0].index == UD_NONE &&
                        fixup[0] == NULL &&
                        fixup[1] == NULL &&
                        ((ud_obj.operand[1].type == UD_OP_REG &&
                          ((ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BH) ||
                           (ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI) ||
                           (ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI)
                          )
                         ) ||
                         ud_obj.operand[1].type == UD_OP_IMM
                        ) &&
                        (
                         ud_obj.pfx_seg == UD_R_CS ||
                         ud_obj.pfx_seg == UD_R_DS ||
                         ud_obj.pfx_seg == UD_R_ES ||
                         ud_obj.pfx_seg == UD_R_SS ||
                         ud_obj.pfx_seg == UD_NONE
                        )
                       )
                    {
                        // mov [], reg/imm - memory access with constant address

                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("call x86_mov_mem_reg_%i 0x%x, tmp1\n", ud_obj.operand[1].size, ud_obj.operand[0].lval.udword);
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("call x86_mov_mem_reg_%i 0x%x, %s\n", ud_obj.operand[1].size, ud_obj.operand[0].lval.udword, X862LLSTR(ud_obj.operand[1].base));
                            }
                        }
                        else
                        {
                            uint32_t value;

                            value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND);

                            OUTPUT_PARAMSTRING("call x86_mov_mem_reg_%i 0x%x, 0x%x\n", ud_obj.operand[1].size, ud_obj.operand[0].lval.udword, value);
                        }
                    }
                    else if (ud_obj.mnemonic == UD_Imov &&
                        ud_obj.operand[0].base == UD_NONE &&
                        ud_obj.operand[0].index == UD_NONE &&
                        ud_obj.operand[0].size == 32 &&
                        fixup[0] == NULL &&
                        fixup[1] == NULL &&
                        ud_obj.operand[1].type == UD_OP_REG &&
                        ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI &&
                        !platform_dos && ud_obj.pfx_seg == UD_R_FS
                       )
                    {
                        // mov fs:[const], reg

                        OUTPUT_PARAMSTRING("call x86_write_fs_dword 0x%x, %s\n", ud_obj.operand[0].lval.udword, X86REGSTR(ud_obj.operand[1].base));
                    }
                    else if (ud_obj.mnemonic == UD_Imov &&
                        ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI &&
                        ud_obj.operand[0].index == UD_NONE &&
                        ud_obj.operand[0].lval.udword == 0 &&
                        fixup[0] == NULL &&
                        fixup[1] == NULL &&
                        ud_obj.operand[1].type == UD_OP_REG &&
                        ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI &&
                        !platform_dos && ud_obj.pfx_seg == UD_R_FS
                       )
                    {
                        // mov fs:[reg], reg

                        OUTPUT_PARAMSTRING("call x86_write_fs_dword %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[1].base));
                    }
                    else if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_ES && ud_obj.operand[1].base <= UD_R_GS)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                                /* a segment register is stored to memory as a
                                 * word, whatever the operand size is */
                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_ZERO);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], ud_obj.operand[1].base, MADR_WRITE, ZERO_EXTEND, &memadr);

                                SR_disassemble_write_mem_word(cOutput, &memadr, X862LLREG(ud_obj.operand[1].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                uint32_t value;

                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND);

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                                if (value == 0)
                                {
                                    SR_disassemble_write_mem_word(cOutput, &memadr, LR_ZERO);
                                }
                                else
                                {
                                    OUTPUT_PARAMSTRING("mov tmp1, 0x%x\n", value);

                                    SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                                }
                            }
                            else
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                                SR_get_fixup_label(cAddress, fixup[1], extrn[1]);

                                OUTPUT_PARAMSTRING("mov tmp1, %s\n", cAddress);

                                SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_ES && ud_obj.operand[1].base <= UD_R_GS)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_ZERO);
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], ud_obj.operand[1].base, MADR_WRITE, ZERO_EXTEND, &memadr);

                                SR_disassemble_write_mem_halfword(cOutput, &memadr, X862LLREG(ud_obj.operand[1].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND);

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            if (value == 0)
                            {
                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_ZERO);
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mov tmp1, 0x%x\n", value);

                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            enum byte_write_mode highlow;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], ud_obj.operand[1].base, MADR_WRITE, ZERO_EXTEND, &memadr);

                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                highlow = WRITE8LOW;
                            }
                            else
                            {
                                highlow = WRITE8HIGH;
                            }

                            SR_disassemble_write_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[1].base), highlow);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND);

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            if (value == 0)
                            {
                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_ZERO, WRITE8LOW);
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("mov tmp1, 0x%x\n", value);

                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                            }
                        }
                    }
                }
            }
            break;
        case UD_Imovsb:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("REP_MOVSB\n");
                }
                else
                {
                    OUTPUT_STRING("load8z tmp1, esi, 1\n");
                    OUTPUT_STRING("store8 tmp1, edi, 1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 1, -1\n");
                    OUTPUT_STRING("add esi, esi, tmp2\n");
                    OUTPUT_STRING("add edi, edi, tmp2\n");
                }

            }
            break;
        case UD_Imovsd:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("REP_MOVSD\n");
                }
                else
                {
                    OUTPUT_STRING("load tmp1, esi, 1\n");
                    OUTPUT_STRING("store tmp1, edi, 1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 4, -4\n");
                    OUTPUT_STRING("add esi, esi, tmp2\n");
                    OUTPUT_STRING("add edi, edi, tmp2\n");
                }

            }
            break;
        case UD_Imovsw:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("REP_MOVSW\n");
                }
                else
                {
                    OUTPUT_STRING("load16z tmp1, esi, 1\n");
                    OUTPUT_STRING("store16 tmp1, edi, 1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 2, -2\n");
                    OUTPUT_STRING("add esi, esi, tmp2\n");
                    OUTPUT_STRING("add edi, edi, tmp2\n");
                }
            }
            break;
        case UD_Imovsx:
            {
                /* no flags affected */

                if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                {
                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                        {
                            OUTPUT_PARAMSTRING("ext16s %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                        }
                        else if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                        {
                            OUTPUT_PARAMSTRING("ext8s %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                        }
                        else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                        {
                            OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_PARAMSTRING("ext8s %s, tmp1\n", X86REGSTR(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[1].size == 16)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ16TO32SIGN);
                        }
                        else if (ud_obj.operand[1].size == 8)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ8TO32SIGN);
                        }
                    }
                }
                else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                {
                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                        {
                            // movsx r16, r16 (0F BF without a 32-bit operand size) is mov r16, r16
                            OUTPUT_PARAMSTRING("ins16 %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                        }
                        else if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                        {
                            OUTPUT_PARAMSTRING("ext8s tmp1, %s\n", X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                        {
                            OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_STRING("ext8s tmp1, tmp1\n");
                            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[1].size == 16)
                        {
                            // movsx r16, m16 is mov r16, m16
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ16TO16);
                        }
                        else if (ud_obj.operand[1].size == 8)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ8TO16SIGN);
                        }
                    }
                }

            }
            break;
        case UD_Imovzx:
            {
                /* no flags affected */

                if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                {
                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                        {
                            OUTPUT_PARAMSTRING("and %s, %s, 0xffff\n", X86REGSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                        }
                        else if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                        {
                            OUTPUT_PARAMSTRING("and %s, %s, 0xff\n", X86REGSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                        }
                        else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                        {
                            OUTPUT_PARAMSTRING("lshr %s, %s, 8\n", X86REGSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_PARAMSTRING("and %s, %s, 0xff\n", X86REGSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[1].size == 16)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ16TO32ZERO);
                        }
                        else if (ud_obj.operand[1].size == 8)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ8TO32ZERO);
                        }
                    }
                }
                else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                {
                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                        {
                            // movzx r16, r16 (0F B7 without a 32-bit operand size) is mov r16, r16
                            OUTPUT_PARAMSTRING("ins16 %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                        }
                        else if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                        {
                            if (X862LLREG(ud_obj.operand[0].base) == X862LLREG(ud_obj.operand[1].base))
                            {
                                OUTPUT_PARAMSTRING("and %s, %s, 0xffff00ff\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("and tmp1, %s, 0xff\n", X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                        {
                            OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_STRING("and tmp1, tmp1, 0xff\n");
                            OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[1].size == 16)
                        {
                            // movzx r16, m16 is mov r16, m16
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ16TO16);
                        }
                        else if (ud_obj.operand[1].size == 8)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], ud_obj.operand[0].base, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[0].base), READ8TO16ZERO);
                        }
                    }
                }

            }
            break;
        case UD_Imul:
            {
                /* SF,ZF,AF,PF undefined, CF,OF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        OUTPUT_PARAMSTRING("umul eax, edx, eax, %s\n", X86REGSTR(ud_obj.operand[0].base));

                        if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                        {
                            SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                            OUTPUT_STRING("cmovz edx, tmp3, 0, CF | OF\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        OUTPUT_STRING("and tmp1, eax, 0xffff\n");
                        OUTPUT_PARAMSTRING("and tmp2, %s, 0xffff\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                        OUTPUT_STRING("ins16 eax, eax, tmp1\n");
                        OUTPUT_STRING("lshr tmp2, tmp1, 16\n");
                        OUTPUT_STRING("and edx, edx, 0xffff0000\n");
                        OUTPUT_STRING("or edx, edx, tmp2\n");

                        if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                        {
                            SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                            OUTPUT_STRING("cmovz tmp2, tmp3, 0, CF | OF\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        OUTPUT_STRING("and tmp1, eax, 0xff\n");
                        OUTPUT_PARAMSTRING("and tmp2, %s, 0xff\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                        OUTPUT_STRING("and eax, eax, 0xffff0000\n");
                        OUTPUT_STRING("or eax, eax, tmp1\n");

                        if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                        {
                            SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                            OUTPUT_STRING("and tmp2, tmp1, 0xff00\n");
                            OUTPUT_STRING("cmovz tmp2, tmp3, 0, CF | OF\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        OUTPUT_STRING("and tmp1, eax, 0xff\n");
                        OUTPUT_PARAMSTRING("lshr tmp2, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("and tmp2, tmp2, 0xff\n");
                        OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                        OUTPUT_STRING("and eax, eax, 0xffff0000\n");
                        OUTPUT_STRING("or eax, eax, tmp1\n");

                        if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                        {
                            SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                            OUTPUT_STRING("and tmp2, tmp1, 0xff00\n");
                            OUTPUT_STRING("cmovz tmp2, tmp3, 0, CF | OF\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                        OUTPUT_STRING("umul eax, edx, eax, tmp1\n");

                        if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                        {
                            SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                            OUTPUT_STRING("cmovz edx, tmp3, 0, CF | OF\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP2, READ16TO32ZERO);

                        OUTPUT_STRING("and tmp1, eax, 0xffff\n");
                        OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                        OUTPUT_STRING("ins16 eax, eax, tmp1\n");
                        OUTPUT_STRING("lshr tmp2, tmp1, 16\n");
                        OUTPUT_STRING("and edx, edx, 0xffff0000\n");
                        OUTPUT_STRING("or edx, edx, tmp2\n");

                        if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                        {
                            SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                            OUTPUT_STRING("cmovz tmp2, tmp3, 0, CF | OF\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP2, READ8TO32ZERO);

                        OUTPUT_STRING("and tmp1, eax, 0xff\n");
                        OUTPUT_STRING("mul tmp1, tmp1, tmp2\n");
                        OUTPUT_STRING("and eax, eax, 0xffff0000\n");
                        OUTPUT_STRING("or eax, eax, tmp1\n");

                        if (flags_to_write & (FL_CARRY | FL_OVERFLOW))
                        {
                            SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

                            OUTPUT_STRING("and tmp2, tmp1, 0xff00\n");
                            OUTPUT_STRING("cmovz tmp2, tmp3, 0, CF | OF\n");
                            OUTPUT_STRING("or eflags, eflags, tmp3\n");
                        }
                    }
                }
            }
            break;
        case UD_Ineg:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        SR_llasm_helper_neg_32(X86322LLREG(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        SR_llasm_helper_neg_16(X86162LLREG(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        SR_llasm_helper_neg_8(X868L2LLREG(ud_obj.operand[0].base), 0);
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        SR_llasm_helper_neg_8(X868H2LLREG(ud_obj.operand[0].base), 8);
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                        SR_llasm_helper_neg_32(LR_TMP1);

                        SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                        SR_llasm_helper_neg_16(LR_TMP1);

                        SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                        SR_llasm_helper_neg_8(LR_TMP1, 0);

                        SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                    }
                }
            }
            break;
        case UD_Inop:
            {
                /* no flags affected */

                OUTPUT_STRING("NOP\n");
            }
            break;
        case UD_Inot:
            {
                /* no flags affected */
                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        OUTPUT_PARAMSTRING("xor %s, %s, 0xffffffff\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        OUTPUT_PARAMSTRING("xor %s, %s, 0xffff\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        OUTPUT_PARAMSTRING("xor %s, %s, 0xff\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        OUTPUT_PARAMSTRING("xor %s, %s, 0xff00\n", LLREGSTR(X868H2LLREG(ud_obj.operand[0].base)), LLREGSTR(X868H2LLREG(ud_obj.operand[0].base)));
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                        OUTPUT_STRING("xor tmp1, tmp1, 0xffffffff\n");

                        SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                        OUTPUT_STRING("xor tmp1, tmp1, 0xffffffff\n");

                        SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                        OUTPUT_STRING("xor tmp1, tmp1, 0xffffffff\n");

                        SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                    }
                }
            }
            break;
        case UD_Iout:
            {
                /* no flags affected */
                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    OUTPUT_PARAMSTRING("OUT_DX_%s\n", X86REGSTR(ud_obj.operand[1].base));
                }
                else
                {
                    OUTPUT_PARAMSTRING("OUT_IMM_%s 0x%x\n", X86REGSTR(ud_obj.operand[1].base), ud_obj.operand[0].lval.ubyte);
                }
            }
            break;
        case UD_Ioutsb:
        case UD_Ioutsw:
        case UD_Ioutsd:
            {
                /* no flags affected */
                char *instr;

                if (ud_obj.mnemonic == UD_Ioutsb) instr = "OUTSB";
                else if (ud_obj.mnemonic == UD_Ioutsw) instr = "OUTSW";
                else /*if (ud_obj.mnemonic == UD_Ioutsd)*/ instr = "OUTSD";

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_PARAMSTRING("REP_%s\n", instr);
                }
                else
                {
                    OUTPUT_PARAMSTRING("%s\n", instr);
                }
            }
            break;
        case UD_Ipop:
            {
                /* no flags affected */
                if (exact_push16 && ud_obj.opr_mode == 16)
                {
                    /* exact_push16 (SR.cfg): two bytes off the stack */
                    if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);
                    }

                    OUTPUT_STRING("load16z tmp1, esp, 2\n");
                    OUTPUT_STRING("add esp, esp, 2\n");

                    if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base == UD_R_SP)
                    {
                        OUTPUT_STRING("ins16 esp, esp, tmp1\n");
                    }
                    else if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                    }
                    /* a segment register: nothing to load in the flat model */
                }
                else if (fixup[0] == NULL &&
                    ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[0].base == UD_R_ESP)
                        {
                            OUTPUT_STRING("POP tmp1\n");
                            OUTPUT_STRING("mov esp, tmp1\n");
                        }
                        else
                        {
                            OUTPUT_PARAMSTRING("POP %s\n", X86REGSTR(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_ES && ud_obj.operand[0].base <= UD_R_GS)
                    {
                        OUTPUT_STRING("add esp, esp, 4\n");
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        // 16 bits on the stack: esp moves by 4 (by 2 with exact_push16, above)
                        OUTPUT_STRING("POP tmp1\n");
                        OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].base == UD_NONE &&
                        ud_obj.operand[0].index == UD_NONE &&
                        ud_obj.operand[0].size == 32 &&
                        fixup[0] == NULL &&
                        !platform_dos && ud_obj.pfx_seg == UD_R_FS
                       )
                    {
                        // pop dword fs:[const]

                        OUTPUT_STRING("POP tmp1\n");
                        OUTPUT_PARAMSTRING("call x86_write_fs_dword 0x%x, tmp1\n", ud_obj.operand[0].lval.udword);
                    }
                    else if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                        OUTPUT_STRING("POP tmp1\n");

                        SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                        // 16 bits on the stack: esp moves by 4 (by 2 with exact_push16, above)
                        OUTPUT_STRING("POP tmp1\n");

                        SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                    }
                }
            }
            break;
        case UD_Ipopa: // popaw
            {
                /* no flags affected */

                OUTPUT_STRING("POPAW\n");
            }
            break;
        case UD_Ipopad:
            {
                /* no flags affected */

                OUTPUT_STRING("POPAD\n");
            }
            break;
        case UD_Ipopfw:
            {
                /* all flags modified (low 16 bits) */

                // 4 bytes, as pushfw pushes them (2 with exact_push16)
                OUTPUT_STRING((exact_push16)?"POPFW\n":"POPFD\n");
            }
            break;
        case UD_Ipopfd:
            {
                /* all flags modified */

                OUTPUT_STRING("POPFD\n");
            }
            break;
        case UD_Ipush:
            {
                /* no flags affected */
                if (exact_push16 && ud_obj.opr_mode == 16)
                {
                    /* exact_push16 (SR.cfg): two bytes onto the stack */
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                        {
                            OUTPUT_PARAMSTRING("mov tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                        }
                        else
                        {
                            /* a segment register: 0 in the flat model */
                            OUTPUT_STRING("mov tmp1, 0\n");
                        }
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);
                    }
                    else if (fixup[0] == NULL && ud_obj.operand[0].type == UD_OP_IMM)
                    {
                        OUTPUT_PARAMSTRING("mov tmp1, 0x%x\n", (unsigned int)(SR_disassemble_get_value(&(ud_obj.operand[0]), SIGN_EXTEND) & 0xffff));
                    }
                    else
                    {
                        SR_get_fixup_label(cAddress, fixup[0], extrn[0]);

                        OUTPUT_PARAMSTRING("mov tmp1, %s\n", cAddress);
                    }

                    OUTPUT_STRING("sub esp, esp, 2\n");
                    OUTPUT_STRING("store16 tmp1, esp, 2\n");
                }
                else if (fixup[0] == NULL &&
                    ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[0].base == UD_R_ESP)
                        {
                            OUTPUT_STRING("mov tmp1, esp\n");
                            OUTPUT_STRING("PUSH tmp1\n");
                        }
                        else
                        {
                            OUTPUT_PARAMSTRING("PUSH %s\n", X86REGSTR(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_ES && ud_obj.operand[0].base <= UD_R_GS)
                    {
                        OUTPUT_STRING("PUSH 0\n");
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[0].base == UD_R_SP)
                        {
                            OUTPUT_STRING("mov tmp1, esp\n");
                            OUTPUT_STRING("PUSH tmp1\n");
                        }
                        else
                        {
                            // 16 bits on the stack: esp moves by 4 (by 2 with exact_push16, above)
                            OUTPUT_PARAMSTRING("PUSH %s\n", X862LLSTR(ud_obj.operand[0].base));
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].base == UD_NONE &&
                        ud_obj.operand[0].index == UD_NONE &&
                        ud_obj.operand[0].size == 32 &&
                        fixup[0] == NULL &&
                        !platform_dos && ud_obj.pfx_seg == UD_R_FS
                       )
                    {
                        // push dword fs:[const]

                        OUTPUT_PARAMSTRING("call x86_read_fs_dword 0x%x\n", ud_obj.operand[0].lval.udword);
                        OUTPUT_STRING("PUSH tmp0\n");
                    }
                    else if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                        OUTPUT_STRING("PUSH tmp1\n");
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                        // 16 bits on the stack: esp moves by 4 (by 2 with exact_push16, above)
                        OUTPUT_STRING("PUSH tmp1\n");
                    }
                }
                else if (fixup[0] == NULL &&
                         ud_obj.operand[0].type == UD_OP_IMM)
                {
                    int32_t value;

                    value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[0]), SIGN_EXTEND);

                    OUTPUT_PARAMSTRING("PUSH 0x%x\n", value);
                }
                else if (ud_obj.operand[0].type == UD_OP_IMM)
                {
                    SR_get_fixup_label(cAddress, fixup[0], extrn[0]);

                    OUTPUT_PARAMSTRING("PUSH %s\n", cAddress);
                }
            }
            break;
        case UD_Ipusha: // pushaw
            {
                /* no flags affected */

                OUTPUT_STRING("PUSHAW\n");
            }
            break;
        case UD_Ipushad:
            {
                /* no flags affected */

                OUTPUT_STRING("PUSHAD\n");
            }
            break;
        case UD_Ipushfd:
            {
                /* no flags affected */
                OUTPUT_STRING("PUSHFD\n");
            }
            break;
        case UD_Ipushfw:
            {
                /* no flags affected */
                // 4 bytes, as a push of a 16-bit register (2 with exact_push16)
                OUTPUT_STRING((exact_push16)?"PUSHFW\n":"PUSHFD\n");
            }
            break;
        case UD_Ircl:
        case UD_Ircr:
            {
                /* CF - modified, OF - modified for 1-bit shifts, else not modified */
                int count, size, reg;

                // a register by 1 goes below; any other form here, the value through tmp1
                count = (ud_obj.operand[1].type == UD_OP_REG) ? -1 :
                        ((ud_obj.operand[1].type == UD_OP_CONST) ? 1 : (int)(ud_obj.operand[1].lval.ubyte & 0x1f));
                size = ud_obj.operand[0].size;
                reg = (ud_obj.operand[0].type == UD_OP_REG);

                if ((ud_obj.operand[1].type == UD_OP_REG || ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST) &&
                    (size == 32 || size == 16 || size == 8) &&
                    ((reg && count != 1) || ud_obj.operand[0].type == UD_OP_MEM))
                {
                    if (reg)
                    {
                        if (size == 32)
                        {
                            OUTPUT_PARAMSTRING("mov tmp1, %s\n", X86REGSTR(ud_obj.operand[0].base));
                        }
                        else if (size == 16)
                        {
                            OUTPUT_PARAMSTRING("and tmp1, %s, 0xffff\n", X862LLSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                        {
                            OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_STRING("and tmp1, tmp1, 0xff\n");
                        }
                        else
                        {
                            OUTPUT_PARAMSTRING("and tmp1, %s, 0xff\n", X862LLSTR(ud_obj.operand[0].base));
                        }
                    }
                    else
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        if (size == 32) SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);
                        else if (size == 16) SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);
                        else SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);
                    }

                    if (!SR_llasm_helper_rcx(ud_obj.mnemonic, size, count))
                    {
                        flags_write = 0;
                    }
                    else if (reg)
                    {
                        if (size == 32)
                        {
                            OUTPUT_PARAMSTRING("mov %s, tmp1\n", X86REGSTR(ud_obj.operand[0].base));
                        }
                        else if (size == 16)
                        {
                            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                        {
                            OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else
                        {
                            OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                    }
                    else
                    {
                        if (size == 32) SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        else if (size == 16) SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        else SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                    }
                    break;
                }

                if (ud_obj.mnemonic == UD_Ircr) goto rcr_by_one;
            }
            {
                /* rcl of a register by 1 */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }

                            if (value != 0)
                            {
                                if (value == 1)
                                {
                                    OUTPUT_STRING("and tmp3, eflags, CF\n");

                                    if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW))
                                    {
                                        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
                                    }

                                    if (Tflags_to_write & FL_CARRY)
                                    {
                                        OUTPUT_PARAMSTRING("lshr tmp1, %s, 31 - CF_SHIFT\n", X86REGSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING(";and tmp1, tmp1, CF\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    if (Tflags_to_write & FL_OVERFLOW)
                                    {
                                        OUTPUT_PARAMSTRING("shl tmp1, %s, 1\n", X86REGSTR(ud_obj.operand[0].base));
                                        OUTPUT_PARAMSTRING("xor tmp1, tmp1, %s\n", X86REGSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("and tmp1, tmp1, 0x80000000\n");
                                        OUTPUT_STRING("lshr tmp1, tmp1, 31 - OF_SHIFT\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_PARAMSTRING("shl %s, %s, 1\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                                    OUTPUT_PARAMSTRING("or %s, %s, tmp3\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                                }
                                else
                                {
                                    fprintf(stderr, "Error: rcl with shifts > 1 not implemented");
                                }

                            }
                        }

                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = (SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 17;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }

                            if (value != 0)
                            {
                                if (value == 1)
                                {
                                    OUTPUT_STRING("and tmp3, eflags, CF\n");

                                    if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW))
                                    {
                                        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
                                    }

                                    if (Tflags_to_write & FL_CARRY)
                                    {
                                        OUTPUT_PARAMSTRING("lshr tmp1, %s, 15 - CF_SHIFT\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    if (Tflags_to_write & FL_OVERFLOW)
                                    {
                                        OUTPUT_PARAMSTRING("shl tmp1, %s, 1\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_PARAMSTRING("xor tmp1, tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("and tmp1, tmp1, 0x8000\n");
                                        OUTPUT_STRING("lshr tmp1, tmp1, 15 - OF_SHIFT\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_PARAMSTRING("shl tmp1, %s, 1\n", X862LLSTR(ud_obj.operand[0].base));
                                    OUTPUT_STRING("or tmp1, tmp1, tmp3\n");
                                    OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                }
                                else
                                {
                                    fprintf(stderr, "Error: rcl with shifts > 1 not implemented");
                                }

                            }

                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL &&
                             (ud_obj.operand[1].type == UD_OP_CONST || (ud_obj.operand[1].type == UD_OP_IMM && ((SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 9) == 1)))
                    {
                        OUTPUT_PARAMSTRING("and tmp1, %s, 0xff\n", X862LLSTR(ud_obj.operand[0].base));
                        RCL1_ON_TMP1(8, 0x80)
                        OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH &&
                             (ud_obj.operand[1].type == UD_OP_CONST || (ud_obj.operand[1].type == UD_OP_IMM && ((SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 9) == 1)))
                    {
                        OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_STRING("and tmp1, tmp1, 0xff\n");
                        RCL1_ON_TMP1(8, 0x80)
                        OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                }
                // rcl m,1 (or a count that is 1 modulo the operand size + 1)
                else if (ud_obj.operand[0].type == UD_OP_MEM &&
                         (ud_obj.operand[1].type == UD_OP_CONST ||
                          (ud_obj.operand[1].type == UD_OP_IMM && ((SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % (ud_obj.operand[0].size + 1)) == 1)))
                {
                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);
                    if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);
                        RCL1_ON_TMP1(32, 0x80000000u)
                        SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);
                        RCL1_ON_TMP1(16, 0x8000)
                        SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);
                        RCL1_ON_TMP1(8, 0x80)
                        SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                    }
                }


            }
            break;
        rcr_by_one:
            {
                /* CF - modified, OF - modified for 1-bit shifts, else not modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }

                            if (value != 0)
                            {
                                if (value == 1)
                                {
                                    OUTPUT_STRING("and tmp3, eflags, CF\n");

                                    if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW))
                                    {
                                        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
                                    }

                                    if (Tflags_to_write & FL_CARRY)
                                    {
                                        OUTPUT_PARAMSTRING("and tmp1, %s, CF\n", X86REGSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_STRING("shl tmp3, tmp3, 31\n");

                                    if (Tflags_to_write & FL_OVERFLOW)
                                    {
                                        /* OF = MSB(reg) XOR CF */
                                        OUTPUT_PARAMSTRING("xor tmp1, %s, tmp3\n", X86REGSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("and tmp1, tmp1, 0x80000000\n");
                                        OUTPUT_STRING("lshr tmp1, tmp1, 31 - OF_SHIFT\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_PARAMSTRING("lshr %s, %s, 1\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                                    OUTPUT_PARAMSTRING("or %s, %s, tmp3\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                                }
                                else
                                {
                                    fprintf(stderr, "Error: rcr with shifts > 1 not implemented");
                                }

                            }

                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = (SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 17;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }

                            if (value != 0)
                            {
                                if (value == 1)
                                {
                                    OUTPUT_STRING("and tmp3, eflags, CF\n");

                                    if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW))
                                    {
                                        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
                                    }

                                    if (Tflags_to_write & FL_CARRY)
                                    {
                                        OUTPUT_PARAMSTRING("and tmp1, %s, CF\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_STRING("shl tmp3, tmp3, 15\n");

                                    if (Tflags_to_write & FL_OVERFLOW)
                                    {
                                        /* OF = MSB(reg) XOR CF */
                                        OUTPUT_PARAMSTRING("xor tmp1, %s, tmp3\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("and tmp1, tmp1, 0x8000\n");
                                        OUTPUT_STRING("lshr tmp1, tmp1, 15 - OF_SHIFT\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_PARAMSTRING("and tmp1, %s, 0xffff\n", X862LLSTR(ud_obj.operand[0].base));
                                    OUTPUT_STRING("lshr tmp1, tmp1, 1\n");
                                    OUTPUT_STRING("or tmp1, tmp1, tmp3\n");
                                    OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                    OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                }
                                else
                                {
                                    fprintf(stderr, "Error: rcr with shifts > 1 not implemented");
                                }

                            }

                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = (SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 9;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }

                            if (value != 0)
                            {
                                if (value == 1)
                                {
                                    OUTPUT_STRING("and tmp3, eflags, CF\n");

                                    if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW))
                                    {
                                        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
                                    }

                                    if (Tflags_to_write & FL_CARRY)
                                    {
                                        OUTPUT_PARAMSTRING("and tmp1, %s, CF\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_STRING("shl tmp3, tmp3, 7\n");

                                    if (Tflags_to_write & FL_OVERFLOW)
                                    {
                                        /* OF = MSB(reg) XOR CF */
                                        OUTPUT_PARAMSTRING("xor tmp1, %s, tmp3\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("and tmp1, tmp1, 0x80\n");
                                        OUTPUT_STRING("shl tmp1, tmp1, OF_SHIFT - 7\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_PARAMSTRING("and tmp1, %s, 0xff\n", X862LLSTR(ud_obj.operand[0].base));
                                    OUTPUT_STRING("lshr tmp1, tmp1, 1\n");
                                    OUTPUT_STRING("or tmp1, tmp1, tmp3\n");
                                    OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                    OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                }
                                else
                                {
                                    fprintf(stderr, "Error: rcr with shifts > 1 not implemented");
                                }

                            }

                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = (SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 9;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }

                            if (value != 0)
                            {
                                if (value == 1)
                                {
                                    OUTPUT_STRING("and tmp3, eflags, CF\n");

                                    if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW))
                                    {
                                        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
                                    }

                                    if (Tflags_to_write & FL_CARRY)
                                    {
                                        OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("and tmp1, tmp1, CF\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_STRING("shl tmp3, tmp3, 15\n");

                                    if (Tflags_to_write & FL_OVERFLOW)
                                    {
                                        /* OF = MSB(reg) XOR CF */
                                        OUTPUT_PARAMSTRING("xor tmp1, %s, tmp3\n", X862LLSTR(ud_obj.operand[0].base));
                                        OUTPUT_STRING("and tmp1, tmp1, 0x8000\n");
                                        OUTPUT_STRING("lshr tmp1, tmp1, 15 - OF_SHIFT\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp1\n");
                                    }

                                    OUTPUT_PARAMSTRING("and tmp1, %s, 0xfe00\n", X862LLSTR(ud_obj.operand[0].base));
                                    OUTPUT_STRING("lshr tmp1, tmp1, 1\n");
                                    OUTPUT_STRING("or tmp1, tmp1, tmp3\n");
                                    OUTPUT_PARAMSTRING("and %s, %s, 0xffff00ff\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                    OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                }
                                else
                                {
                                    fprintf(stderr, "Error: rcr with shifts > 1 not implemented");
                                }

                            }

                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }

                            if (value != 0)
                            {
                                if (value == 1)
                                {
                                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                    SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                    OUTPUT_STRING("and tmp3, eflags, CF\n");

                                    if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW))
                                    {
                                        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
                                    }

                                    if (Tflags_to_write & FL_CARRY)
                                    {
                                        OUTPUT_STRING("and tmp2, tmp1, CF\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp2\n");
                                    }

                                    OUTPUT_STRING("shl tmp3, tmp3, 31\n");

                                    if (Tflags_to_write & FL_OVERFLOW)
                                    {
                                        /* OF = MSB(reg) XOR CF */
                                        OUTPUT_STRING("xor tmp2, tmp1, tmp3\n");
                                        OUTPUT_STRING("and tmp2, tmp2, 0x80000000\n");
                                        OUTPUT_STRING("lshr tmp2, tmp2, 31 - OF_SHIFT\n");
                                        OUTPUT_STRING("or eflags, eflags, tmp2\n");
                                    }

                                    OUTPUT_STRING("lshr tmp1, tmp1, 1\n");
                                    OUTPUT_STRING("or tmp1, tmp1, tmp3\n");

                                    SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                                }
                                else
                                {
                                    fprintf(stderr, "Error: rcr with shifts > 1 not implemented");
                                }

                            }

                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_CONST ||
                            (ud_obj.operand[1].type == UD_OP_IMM && (SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 17 == 1))
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            OUTPUT_STRING("and tmp3, eflags, CF\n");

                            if (Tflags_to_write & (FL_CARRY | FL_OVERFLOW))
                            {
                                SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
                            }

                            if (Tflags_to_write & FL_CARRY)
                            {
                                OUTPUT_STRING("and tmp2, tmp1, CF\n");
                                OUTPUT_STRING("or eflags, eflags, tmp2\n");
                            }

                            OUTPUT_STRING("shl tmp3, tmp3, 15\n");

                            if (Tflags_to_write & FL_OVERFLOW)
                            {
                                /* OF = MSB(mem) XOR CF */
                                OUTPUT_STRING("xor tmp2, tmp1, tmp3\n");
                                OUTPUT_STRING("and tmp2, tmp2, 0x8000\n");
                                OUTPUT_STRING("lshr tmp2, tmp2, 15 - OF_SHIFT\n");
                                OUTPUT_STRING("or eflags, eflags, tmp2\n");
                            }

                            OUTPUT_STRING("lshr tmp1, tmp1, 1\n");
                            OUTPUT_STRING("or tmp1, tmp1, tmp3\n");

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                    }
                }

            }
            break;
        case UD_Iret:
        case UD_Iretf:
            {
                /* no flags affected */

                int32_t value;

                value = 0;

                if (ud_obj.operand[0].type == UD_NONE ||
                    ud_obj.operand[0].type == UD_OP_IMM)
                {
                    last_instruction = -1;

                    if (ud_obj.operand[0].type == UD_OP_IMM)
                    {
                        value = SR_disassemble_get_value(&(ud_obj.operand[0]), ZERO_EXTEND);
                    }

                    if (ud_obj.opr_mode == 16)
                    {
                        // 66 C3, 66 C2, 66 CB, 66 CA: the offset (and cs) are words, the offset zero-extended to eip
                        OUTPUT_STRING("load16z tmp1, esp, 1\n");
                        value += (ud_obj.mnemonic == UD_Iretf) ? 4 : 2;
                    }
                    else
                    {
                        if (ud_obj.mnemonic == UD_Iretf)
                        {
                            value += 4;
                        }

                        OUTPUT_STRING("POP tmp1\n");
                    }

                    if (value != 0)
                    {
                        OUTPUT_PARAMSTRING("add esp, esp, %i\n", value);
                    }

                    OUTPUT_STRING("tcall tmp1\n");
                }
            }
            break;
        case UD_Irol:
        case UD_Iror:
        case UD_Ishl:
        case UD_Isar:
        case UD_Ishr:
            {
                /* a count in cl with the flags read: the value through tmp1 (any size, a register
                 * or memory); otherwise below, where the flags of a count in cl are not calculated */
                unsigned int size;

                size = ud_obj.operand[0].size;

                if (ud_obj.operand[1].type == UD_OP_REG &&
                    (flags_to_write & (FL_CARRY | FL_OVERFLOW | (((ud_obj.mnemonic == UD_Irol) || (ud_obj.mnemonic == UD_Iror)) ? 0 : (FL_SIGN | FL_ZERO | FL_PARITY)))) &&
                    (size == 32 || size == 16 || size == 8) &&
                    (ud_obj.operand[0].type == UD_OP_REG || ud_obj.operand[0].type == UD_OP_MEM))
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        SR_llasm_helper_get_reg(ud_obj.operand[0].base, LR_TMP1);
                    }
                    else
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);
                        SR_llasm_helper_read_mem(&memadr, size, LR_TMP1);
                    }

                    SR_llasm_helper_shift_cl(ud_obj.mnemonic, size);

                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        SR_llasm_helper_set_reg(ud_obj.operand[0].base, LR_TMP1);
                    }
                    else
                    {
                        SR_llasm_helper_write_mem(&memadr, size, LR_TMP1);
                    }
                    break;
                }

                if (ud_obj.mnemonic != UD_Irol && ud_obj.mnemonic != UD_Iror) goto shift_main;
            }
        // rol, ror: falls through
            {
                /* CF - modified, OF - modified for 1-bit shifts, else not modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            OUTPUT_STRING("and tmp1, ecx, 0x1f\n");
                            OUTPUT_STRING("sub tmp2, 32, ecx\n");
                            OUTPUT_STRING("and tmp2, tmp2, 0x1f\n");


                            if (ud_obj.mnemonic == UD_Irol)
                            {
                                OUTPUT_PARAMSTRING("shl tmp1, %s, tmp1\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("lshr tmp2, %s, tmp2\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("or %s, tmp1, tmp2\n", X86REGSTR(ud_obj.operand[0].base));
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("lshr tmp1, %s, tmp1\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("shl tmp2, %s, tmp2\n", X86REGSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("or %s, tmp1, tmp2\n", X86REGSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }
                            else
                            {
                                SR_llasm_helper_rol_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            OUTPUT_STRING("and tmp2, ecx, 0x0f\n");
                            OUTPUT_PARAMSTRING("and tmp1, %s, 0xffff\n", X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_STRING("sub tmp4, 16, tmp2\n");
                            OUTPUT_STRING("and tmp4, tmp4, 0x0f\n");

                            if (ud_obj.mnemonic == UD_Irol)
                            {
                                OUTPUT_STRING("shl tmp3, tmp1, tmp2\n");
                                OUTPUT_STRING("lshr tmp5, tmp1, tmp4\n");
                            }
                            else
                            {
                                OUTPUT_STRING("lshr tmp3, tmp1, tmp2\n");
                                OUTPUT_STRING("shl tmp5, tmp1, tmp4\n");
                            }

                            OUTPUT_STRING("or tmp3, tmp3, tmp5\n");
                            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = (SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 16;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }
                            else
                            {
                                SR_llasm_helper_rol_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            OUTPUT_STRING("and tmp2, ecx, 0x07\n");
                            OUTPUT_PARAMSTRING("and tmp1, %s, 0xff\n", X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_STRING("sub tmp4, 8, tmp2\n");
                            OUTPUT_STRING("and tmp4, tmp4, 0x07\n");

                            if (ud_obj.mnemonic == UD_Irol)
                            {
                                OUTPUT_STRING("shl tmp3, tmp1, tmp2\n");
                                OUTPUT_STRING("lshr tmp5, tmp1, tmp4\n");
                            }
                            else
                            {
                                OUTPUT_STRING("lshr tmp3, tmp1, tmp2\n");
                                OUTPUT_STRING("shl tmp5, tmp1, tmp4\n");
                            }

                            OUTPUT_STRING("or tmp3, tmp3, tmp5\n");
                            OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = (SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 8;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }
                            else
                            {
                                SR_llasm_helper_rol_8(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), 0, value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            OUTPUT_STRING("and tmp2, ecx, 0x07\n");
                            OUTPUT_PARAMSTRING("lshr tmp1, %s, 8\n", X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_STRING("and tmp1, tmp1, 0xff\n");
                            OUTPUT_STRING("sub tmp4, 8, tmp2\n");
                            OUTPUT_STRING("and tmp4, tmp4, 0x07\n");

                            if (ud_obj.mnemonic == UD_Irol)
                            {
                                OUTPUT_STRING("shl tmp3, tmp1, tmp2\n");
                                OUTPUT_STRING("lshr tmp5, tmp1, tmp4\n");
                            }
                            else
                            {
                                OUTPUT_STRING("lshr tmp3, tmp1, tmp2\n");
                                OUTPUT_STRING("shl tmp5, tmp1, tmp4\n");
                            }

                            OUTPUT_STRING("or tmp3, tmp3, tmp5\n");
                            OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp3\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = (SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f) % 8;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                            }
                            else
                            {
                                SR_llasm_helper_rol_8(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), 8, value);
                            }
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM &&
                         (ud_obj.operand[0].size == 32 || ud_obj.operand[0].size == 16 || ud_obj.operand[0].size == 8))
                {
                    unsigned int size;

                    size = ud_obj.operand[0].size;

                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        if (flags_to_write)
                        {
                            fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                        }

                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        if (size == 32) SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);
                        else if (size == 16) SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);
                        else SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                        // the count modulo the size: a count of 0 gives the value or-ed with itself
                        OUTPUT_PARAMSTRING("and tmp2, ecx, %i\n", size - 1);
                        OUTPUT_PARAMSTRING("sub tmp4, %i, tmp2\n", size);
                        OUTPUT_PARAMSTRING("and tmp4, tmp4, %i\n", size - 1);

                        if (ud_obj.mnemonic == UD_Irol)
                        {
                            OUTPUT_STRING("shl tmp3, tmp1, tmp2\n");
                            OUTPUT_STRING("lshr tmp5, tmp1, tmp4\n");
                        }
                        else
                        {
                            OUTPUT_STRING("lshr tmp3, tmp1, tmp2\n");
                            OUTPUT_STRING("shl tmp5, tmp1, tmp4\n");
                        }

                        OUTPUT_STRING("or tmp1, tmp3, tmp5\n");

                        if (size == 32) SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        else if (size == 16) SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        else SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                    }
                    else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                    {
                        uint32_t value;

                        if (ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            value = 1;
                        }
                        else
                        {
                            value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                        }

                        if (value == 0)
                        {
                            flags_write = 0;
                            OUTPUT_STRING("; rotate by 0: no operation\n");
                        }
                        else
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            if (size == 32)
                            {
                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);
                                SR_llasm_helper_rol_32(ud_obj.mnemonic, LR_TMP1, value);
                                SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                            }
                            else if (size == 16)
                            {
                                SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);
                                SR_llasm_helper_rol_16(ud_obj.mnemonic, LR_TMP1, value);
                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                            }
                            else
                            {
                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);
                                SR_llasm_helper_rol_8(ud_obj.mnemonic, LR_TMP1, 0, value);
                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                            }
                        }
                    }
                }

            }
            break;
        case UD_Isahf:
            {
                /* OF - not modified, CF,SF,ZF,AF,PF - modified */

                OUTPUT_STRING("lshr tmp1, eax, 8\n");
                OUTPUT_STRING("and tmp1, tmp1, (CF | SF | ZF | AF | PF)\n");
                OUTPUT_STRING("and eflags, eflags, ~(CF | SF | ZF | AF | PF)\n");
                OUTPUT_STRING("or eflags, eflags, tmp1\n");

            }
            break;
        shift_main:
            {
                /* SF,ZF,PF,CF - modified, AF - undefined, OF - modified for 1-bit shifts, else undefined */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
                            if (ud_obj.mnemonic == UD_Isar)
                            {
                                OUTPUT_PARAMSTRING("ashr %s, %s, tmp2\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                            }
                            else if (ud_obj.mnemonic == UD_Ishr)
                            {
                                OUTPUT_PARAMSTRING("lshr %s, %s, tmp2\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("shl %s, %s, tmp2\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                                OUTPUT_STRING("; shift by 0: no operation\n");
                            }
                            else
                            {
                                SR_llasm_helper_sal_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
                            if (ud_obj.mnemonic == UD_Isar)
                            {
                                OUTPUT_PARAMSTRING("ext16s tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("ashr tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else if (ud_obj.mnemonic == UD_Ishr)
                            {
                                OUTPUT_PARAMSTRING("and tmp1, %s, 0xffff\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("lshr tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("shl tmp1, %s, tmp2\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                                OUTPUT_STRING("; shift by 0: no operation\n");
                            }
                            else
                            {
                                SR_llasm_helper_sal_16(ud_obj.mnemonic, X86162LLREG(ud_obj.operand[0].base), value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
                            if (ud_obj.mnemonic == UD_Isar)
                            {
                                OUTPUT_PARAMSTRING("ext8s tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("ashr tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else if (ud_obj.mnemonic == UD_Ishr)
                            {
                                OUTPUT_PARAMSTRING("and tmp1, %s, 0xff\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("lshr tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("shl tmp1, %s, tmp2\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                                OUTPUT_STRING("; shift by 0: no operation\n");
                            }
                            else
                            {
                                SR_llasm_helper_sal_8(ud_obj.mnemonic, X868L2LLREG(ud_obj.operand[0].base), 0, value);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
                            if (ud_obj.mnemonic == UD_Isar)
                            {
                                OUTPUT_PARAMSTRING("ext16s tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("ashr tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else if (ud_obj.mnemonic == UD_Ishr)
                            {
                                OUTPUT_PARAMSTRING("and tmp1, %s, 0xff00\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("lshr tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                            else
                            {
                                OUTPUT_PARAMSTRING("and tmp1, %s, 0xff00\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_STRING("shl tmp1, tmp1, tmp2\n");
                                OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                                OUTPUT_STRING("; shift by 0: no operation\n");
                            }
                            else
                            {
                                SR_llasm_helper_sal_8(ud_obj.mnemonic, X868H2LLREG(ud_obj.operand[0].base), 8, value);
                            }
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
                            if (ud_obj.mnemonic == UD_Isar)
                            {
                                OUTPUT_STRING("ashr tmp1, tmp1, tmp2\n");
                            }
                            else if (ud_obj.mnemonic == UD_Ishr)
                            {
                                OUTPUT_STRING("lshr tmp1, tmp1, tmp2\n");
                            }
                            else
                            {
                                OUTPUT_STRING("shl tmp1, tmp1, tmp2\n");
                            }

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                                OUTPUT_STRING("; shift by 0: no operation\n");
                            }
                            else
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                SR_llasm_helper_sal_32(ud_obj.mnemonic, LR_TMP1, value);

                                SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, (ud_obj.mnemonic == UD_Isar) ? READ16TO32SIGN : READ16TO32ZERO);

                            OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
                            OUTPUT_PARAMSTRING("%s tmp1, tmp1, tmp2\n", (ud_obj.mnemonic == UD_Isar) ? "ashr" : ((ud_obj.mnemonic == UD_Ishr) ? "lshr" : "shl"));

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                                OUTPUT_STRING("; shift by 0: no operation\n");
                            }
                            else
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                                SR_llasm_helper_sal_16(ud_obj.mnemonic, LR_TMP1, value);

                                SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (flags_to_write)
                            {
                                fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);
                            }

                            if (ud_obj.mnemonic == UD_Isar)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, SIGN_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32SIGN);
                            }
                            else
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);
                            }

                            OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
                            if (ud_obj.mnemonic == UD_Isar)
                            {
                                OUTPUT_STRING("ashr tmp1, tmp1, tmp2\n");
                            }
                            else if (ud_obj.mnemonic == UD_Ishr)
                            {
                                OUTPUT_STRING("lshr tmp1, tmp1, tmp2\n");
                            }
                            else
                            {
                                OUTPUT_STRING("shl tmp1, tmp1, tmp2\n");
                            }

                            SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM || ud_obj.operand[1].type == UD_OP_CONST)
                        {
                            uint32_t value;

                            if (ud_obj.operand[1].type == UD_OP_CONST)
                            {
                                value = 1;
                            }
                            else
                            {
                                value = SR_disassemble_get_value(&(ud_obj.operand[1]), ZERO_EXTEND) & 0x1f;
                            }

                            if (value == 0)
                            {
                                flags_write = 0;
                                OUTPUT_STRING("; shift by 0: no operation\n");
                            }
                            else
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_llasm_helper_sal_8(ud_obj.mnemonic, LR_TMP1, 0, value);

                                SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                            }
                        }
                    }

                }

            }
            break;
        case UD_Iscasb:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("ifnz ecx\n");

                    if (ud_obj.pfx_repne)
                    {
                        OUTPUT_STRING("REPNE_SCASB\n");
                    }
                    else
                    {
                        OUTPUT_STRING("REPE_SCASB\n");
                    }

                    if (flags_to_write)
                    {
                        SR_llasm_helper_add_8l(UD_Icmp, LR_TMP1, LR_EAX, LR_TMP0, 0);
                    }

                    OUTPUT_STRING("endif\n");
                }
                else
                {
                    if (flags_to_write)
                    {
                        OUTPUT_STRING("load8z tmp1, edi, 1\n");
                        OUTPUT_STRING("and tmp2, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp2, tmp2, 1, -1\n");
                        OUTPUT_STRING("add edi, edi, tmp2\n");

                        SR_llasm_helper_add_8l(UD_Icmp, LR_TMP2, LR_EAX, LR_TMP1, 0);
                    }
                    else
                    {
                        OUTPUT_STRING("and tmp2, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp2, tmp2, 1, -1\n");
                        OUTPUT_STRING("add edi, edi, tmp2\n");
                    }
                }

            }
            break;
        case UD_Iscasd:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("ifnz ecx\n");

                    if (ud_obj.pfx_repne)
                    {
                        OUTPUT_STRING("REPNE_SCASD\n");
                    }
                    else
                    {
                        OUTPUT_STRING("REPE_SCASD\n");
                    }

                    if (flags_to_write)
                    {
                        SR_llasm_helper_add_32(UD_Icmp, LR_TMP1, LR_EAX, LR_TMP0, 0);
                    }

                    OUTPUT_STRING("endif\n");
                }
                else
                {
                    if (flags_to_write)
                    {
                        OUTPUT_STRING("load tmp1, edi, 1\n");
                        OUTPUT_STRING("and tmp2, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp2, tmp2, 4, -4\n");
                        OUTPUT_STRING("add edi, edi, tmp2\n");

                        SR_llasm_helper_add_32(UD_Icmp, LR_TMP2, LR_EAX, LR_TMP1, 0);
                    }
                    else
                    {
                        OUTPUT_STRING("and tmp2, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp2, tmp2, 4, -4\n");
                        OUTPUT_STRING("add edi, edi, tmp2\n");
                    }
                }
            }
            break;
        case UD_Iscasw:
            {
                /* OS,SF,ZF,AF,PF,CF - modified */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("ifnz ecx\n");

                    if (ud_obj.pfx_repne)
                    {
                        OUTPUT_STRING("REPNE_SCASW\n");
                    }
                    else
                    {
                        OUTPUT_STRING("REPE_SCASW\n");
                    }

                    if (flags_to_write)
                    {
                        SR_llasm_helper_add_16(UD_Icmp, LR_TMP1, LR_EAX, LR_TMP0, 0);
                    }

                    OUTPUT_STRING("endif\n");
                }
                else
                {
                    if (flags_to_write)
                    {
                        OUTPUT_STRING("load16z tmp1, edi, 1\n");
                        OUTPUT_STRING("and tmp2, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp2, tmp2, 2, -2\n");
                        OUTPUT_STRING("add edi, edi, tmp2\n");

                        SR_llasm_helper_add_16(UD_Icmp, LR_TMP2, LR_EAX, LR_TMP1, 0);
                    }
                    else
                    {
                        OUTPUT_STRING("and tmp2, eflags, DF\n");
                        OUTPUT_STRING("cmovz tmp2, tmp2, 2, -2\n");
                        OUTPUT_STRING("add edi, edi, tmp2\n");
                    }
                }
            }
            break;
        case UD_Icmovo:
        case UD_Icmovno:
        case UD_Icmovb:
        case UD_Icmovae:
        case UD_Icmovz:
        case UD_Icmovnz:
        case UD_Icmovbe:
        case UD_Icmova:
        case UD_Icmovs:
        case UD_Icmovns:
        case UD_Icmovp:
        case UD_Icmovnp:
        case UD_Icmovl:
        case UD_Icmovge:
        case UD_Icmovle:
        case UD_Icmovg:
            {
                /* no flags affected; the source is read whatever the condition
                 * (a memory operand faults even when the move does not happen) */

                int moveifzero;
                const char *dst;

                if (ud_obj.operand[0].type != UD_OP_REG) break;

                // the source into tmp2: for a 16-bit destination with the upper half of the register
                if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                {
                    dst = X86REGSTR(ud_obj.operand[0].base);

                    if (ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI)
                    {
                        OUTPUT_PARAMSTRING("mov tmp2, %s\n", X86REGSTR(ud_obj.operand[1].base));
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);
                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP2);
                    }
                    else break;
                }
                else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                {
                    dst = X862LLSTR(ud_obj.operand[0].base);

                    if (ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                    {
                        OUTPUT_PARAMSTRING("and tmp2, %s, 0xffff\n", X862LLSTR(ud_obj.operand[1].base));
                    }
                    else if (ud_obj.operand[1].type == UD_OP_MEM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[1]), fixup[1], extrn[1], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);
                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP2, READ16TO32ZERO);
                    }
                    else break;

                    OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff0000\n", dst);
                    OUTPUT_STRING("or tmp2, tmp2, tmp3\n");
                }
                else break;

                // the condition into tmp1 (nonzero: the flag or flags set)
                switch (ud_obj.mnemonic)
                {
                    case UD_Icmovo:
                    case UD_Icmovno:
                        OUTPUT_STRING("and tmp1, eflags, OF\n");
                        moveifzero = (ud_obj.mnemonic == UD_Icmovno);
                        break;
                    case UD_Icmovb:
                    case UD_Icmovae:
                        OUTPUT_STRING("and tmp1, eflags, CF\n");
                        moveifzero = (ud_obj.mnemonic == UD_Icmovae);
                        break;
                    case UD_Icmovz:
                    case UD_Icmovnz:
                        OUTPUT_STRING("and tmp1, eflags, ZF\n");
                        moveifzero = (ud_obj.mnemonic == UD_Icmovnz);
                        break;
                    case UD_Icmovbe:
                    case UD_Icmova:
                        OUTPUT_STRING("and tmp1, eflags, ZF | CF\n");
                        moveifzero = (ud_obj.mnemonic == UD_Icmova);
                        break;
                    case UD_Icmovs:
                    case UD_Icmovns:
                        OUTPUT_STRING("and tmp1, eflags, SF\n");
                        moveifzero = (ud_obj.mnemonic == UD_Icmovns);
                        break;
                    case UD_Icmovp:
                    case UD_Icmovnp:
                        OUTPUT_STRING("and tmp1, eflags, PF\n");
                        moveifzero = (ud_obj.mnemonic == UD_Icmovnp);
                        break;
                    case UD_Icmovl:
                    case UD_Icmovge:
                        // SF != OF
                        OUTPUT_STRING("lshr tmp1, eflags, OF_SHIFT - SF_SHIFT\n");
                        OUTPUT_STRING("xor tmp1, tmp1, eflags\n");
                        OUTPUT_STRING("and tmp1, tmp1, SF\n");
                        moveifzero = (ud_obj.mnemonic == UD_Icmovge);
                        break;
                    default: // UD_Icmovle, UD_Icmovg
                        // ZF or SF != OF
                        OUTPUT_STRING("lshr tmp1, eflags, SF_SHIFT - ZF_SHIFT\n");
                        OUTPUT_STRING("lshr tmp3, eflags, OF_SHIFT - ZF_SHIFT\n");
                        OUTPUT_STRING("xor tmp1, tmp1, tmp3\n");
                        OUTPUT_STRING("or tmp1, tmp1, eflags\n");
                        OUTPUT_STRING("and tmp1, tmp1, ZF\n");
                        moveifzero = (ud_obj.mnemonic == UD_Icmovg);
                        break;
                }

                if (moveifzero)
                {
                    OUTPUT_PARAMSTRING("cmovz tmp1, %s, tmp2, %s\n", dst, dst);
                }
                else
                {
                    OUTPUT_PARAMSTRING("cmovz tmp1, %s, %s, tmp2\n", dst, dst);
                }
            }
            break;
        case UD_Iseto:
        case UD_Isetno:
        case UD_Isetp:
        case UD_Isetnp:
        case UD_Iseta:
        case UD_Isetb:
        case UD_Isetbe:
        case UD_Isetae:
        case UD_Isetg:
        case UD_Isetge:
        case UD_Isetl:
        case UD_Isetle:
        case UD_Isetns:
        case UD_Isetnz:
        case UD_Isets:
        case UD_Isetz:
            {
                /* no flags affected */

                int setifzero;

                if ((ud_obj.mnemonic == UD_Isetz) || (ud_obj.mnemonic == UD_Isetnz))
                {
                    OUTPUT_STRING("and tmp1, eflags, ZF\n");
                    setifzero = (ud_obj.mnemonic == UD_Isetz)?0:1;
                }
                else if ((ud_obj.mnemonic == UD_Iseto) || (ud_obj.mnemonic == UD_Isetno))
                {
                    OUTPUT_STRING("and tmp1, eflags, OF\n");
                    setifzero = (ud_obj.mnemonic == UD_Iseto)?0:1;
                }
                else if ((ud_obj.mnemonic == UD_Isetp) || (ud_obj.mnemonic == UD_Isetnp))
                {
                    OUTPUT_STRING("and tmp1, eflags, PF\n");
                    setifzero = (ud_obj.mnemonic == UD_Isetp)?0:1;
                }
                else if ((ud_obj.mnemonic == UD_Isets) || (ud_obj.mnemonic == UD_Isetns))
                {
                    OUTPUT_STRING("and tmp1, eflags, SF\n");
                    setifzero = (ud_obj.mnemonic == UD_Isets)?0:1;
                }
                else if ((ud_obj.mnemonic == UD_Isetb) || (ud_obj.mnemonic == UD_Isetae))
                {
                    OUTPUT_STRING("and tmp1, eflags, CF\n");
                    setifzero = (ud_obj.mnemonic == UD_Isetb)?0:1;
                }
                else if ((ud_obj.mnemonic == UD_Isetbe) || (ud_obj.mnemonic == UD_Iseta))
                {
                    OUTPUT_STRING("and tmp1, eflags, ZF | CF\n");
                    setifzero = (ud_obj.mnemonic == UD_Isetbe)?0:1;
                }
                else if ((ud_obj.mnemonic == UD_Isetl) || (ud_obj.mnemonic == UD_Isetge))
                {
                    OUTPUT_STRING("lshr tmp1, eflags, OF_SHIFT - SF_SHIFT\n");
                    OUTPUT_STRING("xor tmp1, tmp1, eflags\n");
                    OUTPUT_STRING("and tmp1, tmp1, SF\n");
                    setifzero = (ud_obj.mnemonic == UD_Isetl)?0:1;
                }
                else //if ((ud_obj.mnemonic == UD_Isetle) || (ud_obj.mnemonic == UD_Isetg))
                {
                    OUTPUT_STRING("lshr tmp1, eflags, SF_SHIFT - ZF_SHIFT\n");
                    OUTPUT_STRING("lshr tmp2, eflags, OF_SHIFT - ZF_SHIFT\n");
                    OUTPUT_STRING("xor tmp1, tmp1, tmp2\n");
                    OUTPUT_STRING("or tmp1, tmp1, eflags\n");
                    OUTPUT_STRING("and tmp1, tmp1, ZF\n");
                    setifzero = (ud_obj.mnemonic == UD_Isetle)?0:1;
                }


                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (setifzero)
                        {
                            OUTPUT_STRING("cmovz tmp1, tmp1, 1, 0\n");
                        }
                        else
                        {
                            OUTPUT_STRING("cmovz tmp1, tmp1, 0, 1\n");
                        }

                        OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (setifzero)
                        {
                            OUTPUT_STRING("cmovz tmp1, tmp1, 0x100, 0\n");
                        }
                        else
                        {
                            OUTPUT_STRING("cmovz tmp1, tmp1, 0, 0x100\n");
                        }

                        OUTPUT_PARAMSTRING("and %s, %s, 0xffff00ff\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                    if (setifzero)
                    {
                        OUTPUT_STRING("cmovz tmp1, tmp1, 1, 0\n");
                    }
                    else
                    {
                        OUTPUT_STRING("cmovz tmp1, tmp1, 0, 1\n");
                    }

                    SR_disassemble_write_mem_byte(cOutput, &memadr, LR_TMP1, WRITE8LOW);
                }
            }
            break;
        case UD_Ishld:
        case UD_Ishrd:
            {
                /* SF,ZF,PF,CF - modified, AF - undefined, OF - modified for 1-bit shifts, else undefined */

                if (((ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI) ||
                     (ud_obj.operand[0].type == UD_OP_MEM && ud_obj.operand[0].size == 16)) &&
                    ud_obj.operand[1].type == UD_OP_REG && ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI &&
                    (ud_obj.operand[2].type == UD_OP_IMM || ud_obj.operand[2].type == UD_OP_REG))
                {
                    /* 16 bits: the destination in tmp6, the source in tmp7, zero-extended */
                    uint32_t value;

                    value = (ud_obj.operand[2].type == UD_OP_IMM) ? (SR_disassemble_get_value(&(ud_obj.operand[2]), ZERO_EXTEND) & 0x1f) : 0;

                    if (ud_obj.operand[2].type == UD_OP_IMM && value == 0)
                    {
                        flags_write = 0;
                        OUTPUT_STRING("; shift by 0: no operation\n");
                        break;
                    }

                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        SR_llasm_helper_get_reg(ud_obj.operand[0].base, LR_TMP6);
                    }
                    else
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);
                        SR_llasm_helper_read_mem(&memadr, 16, LR_TMP6);
                    }
                    SR_llasm_helper_get_reg(ud_obj.operand[1].base, LR_TMP7);

                    if (ud_obj.operand[2].type == UD_OP_REG)
                    {
                        // a count of 0 (cl masked to 5 bits) changes neither the value nor the flags
                        OUTPUT_STRING("and tmp1, ecx, 0x1f\n");
                        OUTPUT_STRING("ifnz tmp1\n");
                    }

                    SR_llasm_helper_shxd_16(ud_obj.mnemonic, LR_TMP6, LR_TMP7, value);

                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        SR_llasm_helper_set_reg(ud_obj.operand[0].base, LR_TMP6);
                    }
                    else
                    {
                        SR_llasm_helper_write_mem(&memadr, 16, LR_TMP6);
                    }

                    if (ud_obj.operand[2].type == UD_OP_REG)
                    {
                        OUTPUT_STRING("endif\n");
                    }
                    break;
                }

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[2].type == UD_OP_REG)
                        {
                            // a count of 0 (cl masked to 5 bits) changes neither the register nor the flags
                            OUTPUT_STRING("and tmp1, ecx, 0x1f\n");
                            OUTPUT_STRING("ifnz tmp1\n");
                            SR_llasm_helper_shxd_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[1].base), 0);
                            OUTPUT_STRING("endif\n");
                        }
                        else if (ud_obj.operand[2].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = SR_disassemble_get_value(&(ud_obj.operand[2]), ZERO_EXTEND) & 0x1f;

                            if (value == 0)
                            {
                                flags_write = 0;
                                OUTPUT_STRING("; shift by 0: no operation\n");
                            }
                            else
                            {
                                SR_llasm_helper_shxd_32(ud_obj.mnemonic, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[1].base), value);
                            }
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM && ud_obj.operand[0].size == 32 &&
                         ud_obj.operand[1].type == UD_OP_REG &&
                         ud_obj.operand[1].base >= UD_R_EAX && ud_obj.operand[1].base <= UD_R_EDI)
                {
                    uint32_t value;

                    value = (ud_obj.operand[2].type == UD_OP_IMM) ? (SR_disassemble_get_value(&(ud_obj.operand[2]), ZERO_EXTEND) & 0x1f) : 0;

                    if (ud_obj.operand[2].type == UD_OP_IMM && value == 0)
                    {
                        flags_write = 0;
                        OUTPUT_STRING("; shift by 0: no operation\n");
                    }
                    else if (ud_obj.operand[2].type == UD_OP_REG || ud_obj.operand[2].type == UD_OP_IMM)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                        if (ud_obj.operand[2].type == UD_OP_REG)
                        {
                            // a count of 0 (cl masked to 5 bits) changes neither the memory nor the flags
                            OUTPUT_STRING("and tmp1, ecx, 0x1f\n");
                            OUTPUT_STRING("ifnz tmp1\n");
                        }

                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP4);
                        SR_llasm_helper_shxd_32(ud_obj.mnemonic, LR_TMP4, X86322LLREG(ud_obj.operand[1].base), value);
                        SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP4);

                        if (ud_obj.operand[2].type == UD_OP_REG)
                        {
                            OUTPUT_STRING("endif\n");
                        }
                    }
                }

            }
            break;
        case UD_Istc:
            {
                /* set carry flag */

                SR_disassemble_change_flags(cOutput, 0, FL_CARRY, 0);
            }
            break;
        case UD_Istd:
            {
                /* set direction flag */

                OUTPUT_STRING("or eflags, eflags, DF\n");
            }
            break;
        case UD_Isti:
            {
                /* set interrupt flag */

                OUTPUT_STRING("STI\n");
            }
            break;
        case UD_Istosb:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("REP_STOSB\n");
                }
                else
                {
                    OUTPUT_STRING("store8 eax, edi, 1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 1, -1\n");
                    OUTPUT_STRING("add edi, edi, tmp2\n");
                }
            }
            break;
        case UD_Istosd:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("REP_STOSD\n");
                }
                else
                {
                    OUTPUT_STRING("store eax, edi, 1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 4, -4\n");
                    OUTPUT_STRING("add edi, edi, tmp2\n");
                }
            }
            break;
        case UD_Istosw:
            {
                /* no flags affected */

                if (ud_obj.pfx_rep || ud_obj.pfx_repe || ud_obj.pfx_repne)
                {
                    OUTPUT_STRING("REP_STOSW\n");
                }
                else
                {
                    OUTPUT_STRING("store16 eax, edi, 1\n");
                    OUTPUT_STRING("and tmp2, eflags, DF\n");
                    OUTPUT_STRING("cmovz tmp2, tmp2, 2, -2\n");
                    OUTPUT_STRING("add edi, edi, tmp2\n");
                }
            }
            break;
        case UD_Itest:
            {
                /* CF,OF cleared, AF undefined, SF,ZF,PF - modified */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (SR_llasm_helper_and_32(ud_obj.mnemonic, LR_TMP1, X86322LLREG(ud_obj.operand[0].base), X86322LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                if (SR_llasm_helper_and_32(ud_obj.mnemonic, LR_TMP1, X86322LLREG(ud_obj.operand[0].base), LR_NONE, value))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (SR_llasm_helper_and_16(ud_obj.mnemonic, LR_TMP1, X86162LLREG(ud_obj.operand[0].base), X86162LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND) << 16;

                            if (SR_llasm_helper_and_16(ud_obj.mnemonic, LR_TMP1, X86162LLREG(ud_obj.operand[0].base), LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                if (SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, X868L2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                if (SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, X868L2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            if (SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, X868L2LLREG(ud_obj.operand[0].base), LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                if (SR_llasm_helper_and_8h(ud_obj.mnemonic, LR_TMP1, X868H2LLREG(ud_obj.operand[0].base), X868L2LLREG(ud_obj.operand[1].base), 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                if (SR_llasm_helper_and_8h(ud_obj.mnemonic, LR_TMP1, X868H2LLREG(ud_obj.operand[0].base), X868H2LLREG(ud_obj.operand[1].base), 8))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_MEM)
                        {
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            if (SR_llasm_helper_and_8h(ud_obj.mnemonic, LR_TMP1, X868H2LLREG(ud_obj.operand[0].base), LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            if (SR_llasm_helper_and_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X86322LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            if (fixup[1] == NULL)
                            {
                                int32_t value;

                                value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND);

                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                                if (SR_llasm_helper_and_32(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            if (SR_llasm_helper_and_16(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X86162LLREG(ud_obj.operand[1].base), 0))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            int32_t value;

                            value = (int32_t) SR_disassemble_get_value(&(ud_obj.operand[1]), SIGN_EXTEND) << 16;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            if (SR_llasm_helper_and_16(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                if (SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X868L2LLREG(ud_obj.operand[1].base), 0))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                if (SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, X868H2LLREG(ud_obj.operand[1].base), 8))
                                {
                                    flags_write = flags_to_write;
                                }
                            }
                        }
                        else if (ud_obj.operand[1].type == UD_OP_IMM)
                        {
                            uint32_t value;

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                            value = ((uint32_t) ud_obj.operand[1].lval.ubyte) << 24;

                            if (SR_llasm_helper_and_8l(ud_obj.mnemonic, LR_TMP1, LR_TMP1, LR_NONE, value))
                            {
                                flags_write = flags_to_write;
                            }
                        }
                    }
                }
            }
            break;
        case UD_Iverr:
            {
                /* ZF - modified */

                SR_disassemble_change_flags(cOutput, 0, FL_ZERO, 0);
            }
            break;
        case UD_Ilar:
            {
                /* ZF - modified */

                // the access rights of a descriptor, as the DOS extender gives them: LAR is a macro of the runtime
                if (ud_obj.operand[0].type == UD_OP_REG &&
                    ud_obj.operand[1].type == UD_OP_REG &&
                    ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI &&
                    ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                {
                    OUTPUT_PARAMSTRING("LAR %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));

                    if (flags_to_write & FL_ZERO)
                    {
                        SR_disassemble_change_flags(cOutput, 0, FL_ZERO, 0);
                    }
                }
                else
                {
                    fprintf(stderr, "Error: unsupported operands - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);

                    return 5;
                }
            }
            break;
        case UD_Ilsl:
            {
                /* ZF - modified */

                // the segment limit, as the DOS extender gives it: LSL is a macro of the runtime
                if (ud_obj.operand[0].type == UD_OP_REG &&
                    ud_obj.operand[1].type == UD_OP_REG &&
                    ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI &&
                    ud_obj.operand[1].base >= UD_R_AX && ud_obj.operand[1].base <= UD_R_DI)
                {
                    OUTPUT_PARAMSTRING("LSL %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));

                    if (flags_to_write & FL_ZERO)
                    {
                        SR_disassemble_change_flags(cOutput, 0, FL_ZERO, 0);
                    }
                }
            }
            break;
        case UD_Ismsw:
            {
                /* no flags affected */

                // the low word of CR0 (READ_CR0, a macro of the runtime)
                if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                    OUTPUT_STRING("READ_CR0 tmp1\n");

                    SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP1);
                }
                else if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                    {
                        OUTPUT_PARAMSTRING("READ_CR0 %s\n", X86REGSTR(ud_obj.operand[0].base));
                    }
                    else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        OUTPUT_STRING("READ_CR0 tmp1\n");
                        OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                }
            }
            break;
        case UD_Isidt:
            {
                /* no flags affected */

                // the 6 bytes of the IDT register, as the DOS extender gives them: SIDT is a macro of the runtime
                if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                    OUTPUT_STRING("SIDT tmpadr\n");
                }
            }
            break;
        case UD_Icmpxchg8b:
            {
                /* ZF - modified: edx:eax == m64 ? (m64 = ecx:ebx, ZF) : (edx:eax = m64, not ZF)
                 * (lock: one thread, nothing to lock) */

                if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    ud_operand_t op64;

                    // udis86 gives the operand no size
                    op64 = ud_obj.operand[0];
                    op64.size = 64;
                    SR_disassemble_get_madr(cOutput, &op64, fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                    // tmp1:tmp2 the old value (low, high)
                    SR_disassemble_read_mem_doubleword(cOutput, &memadr);
                    OUTPUT_STRING("xor tmp4, tmp1, eax\n");
                    OUTPUT_STRING("xor tmp5, tmp2, edx\n");
                    OUTPUT_STRING("or tmp4, tmp4, tmp5\n");

                    if (flags_to_write & FL_ZERO)
                    {
                        OUTPUT_STRING("and eflags, eflags, ~ZF\n");
                        OUTPUT_STRING("cmovz tmp4, tmp5, ZF, 0\n");
                        OUTPUT_STRING("or eflags, eflags, tmp5\n");
                    }

                    // the memory first (its address may use eax or edx), then edx:eax =
                    // the old value (when equal, it is edx:eax already)
                    OUTPUT_STRING("mov tmp6, tmp1\n");
                    OUTPUT_STRING("mov tmp7, tmp2\n");
                    OUTPUT_STRING("cmovz tmp4, tmp1, ebx, tmp1\n");
                    OUTPUT_STRING("cmovz tmp4, tmp2, ecx, tmp2\n");
                    SR_disassemble_write_mem_doubleword(cOutput, &memadr);
                    OUTPUT_STRING("mov eax, tmp6\n");
                    OUTPUT_STRING("mov edx, tmp7\n");
                }
            }
            break;
        case UD_Icmpxchg:
        case UD_Ixadd:
            {
                /* OF,SF,ZF,AF,PF,CF - modified: cmpxchg as cmp eax, dest; xadd as add dest, src
                 * a 32-bit destination (a register or memory) and a 32-bit source register
                 * (lock: one thread, nothing to lock) */
                enum ll_regs dstreg, srcreg;

                if (ud_obj.operand[1].type == UD_OP_REG && (ud_obj.operand[1].size == 16 || ud_obj.operand[1].size == 8))
                {
                    /* 16 and 8 bits: the destination in tmp2, the source in tmp7, al/ax in tmp6,
                     * each zero-extended */
                    unsigned int size;
                    enum ud_type acc;

                    size = ud_obj.operand[1].size;
                    acc = (size == 16) ? UD_R_AX : UD_R_AL;

                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        SR_llasm_helper_get_reg(ud_obj.operand[0].base, LR_TMP2);
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM && ud_obj.operand[0].size == size)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);
                        SR_llasm_helper_read_mem(&memadr, size, LR_TMP2);
                    }
                    else break;

                    SR_llasm_helper_get_reg(ud_obj.operand[1].base, LR_TMP7);

                    if (ud_obj.mnemonic == UD_Icmpxchg)
                    {
                        // the flags of cmp al/ax, dest; equal: dest = src, else al/ax = dest
                        SR_llasm_helper_get_reg(acc, LR_TMP6);
                        if (size == 16) SR_llasm_helper_add_16(UD_Icmp, LR_TMP1, LR_TMP6, LR_TMP2, 0);
                        else SR_llasm_helper_add_8l(UD_Icmp, LR_TMP1, LR_TMP6, LR_TMP2, 0);
                        OUTPUT_STRING("cmoveq tmp6, tmp2, tmp1, tmp7, tmp2\n");
                        OUTPUT_STRING("cmoveq tmp6, tmp2, tmp3, tmp6, tmp2\n");
                        SR_llasm_helper_set_reg(acc, LR_TMP3);
                    }
                    else
                    {
                        // tmp1 = dest + src with the flags of add; src = the old dest
                        if (size == 16) SR_llasm_helper_add_16(UD_Iadd, LR_TMP1, LR_TMP2, LR_TMP7, 0);
                        else SR_llasm_helper_add_8l(UD_Iadd, LR_TMP1, LR_TMP2, LR_TMP7, 0);
                        SR_llasm_helper_set_reg(ud_obj.operand[1].base, LR_TMP2);
                    }

                    // the destination last
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        SR_llasm_helper_set_reg(ud_obj.operand[0].base, LR_TMP1);
                    }
                    else
                    {
                        SR_llasm_helper_write_mem(&memadr, size, LR_TMP1);
                    }
                    break;
                }

                if (ud_obj.operand[1].type != UD_OP_REG || ud_obj.operand[1].base < UD_R_EAX || ud_obj.operand[1].base > UD_R_EDI) break;
                srcreg = X86322LLREG(ud_obj.operand[1].base);

                // the destination's value into tmp2
                if (ud_obj.operand[0].type == UD_OP_REG && ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                {
                    dstreg = X86322LLREG(ud_obj.operand[0].base);
                    OUTPUT_PARAMSTRING("mov tmp2, %s\n", LLREGSTR(dstreg));
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM && ud_obj.operand[0].size == 32)
                {
                    dstreg = LR_NONE;
                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);
                    SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP2);
                }
                else break;

                if (ud_obj.mnemonic == UD_Icmpxchg)
                {
                    // the flags of cmp eax, dest; equal: dest = src, else eax = dest
                    SR_llasm_helper_add_32(UD_Icmp, LR_TMP1, LR_EAX, LR_TMP2, 0);
                    OUTPUT_PARAMSTRING("cmoveq eax, tmp2, tmp1, %s, tmp2\n", LLREGSTR(srcreg));
                    OUTPUT_STRING("cmoveq eax, tmp2, eax, eax, tmp2\n");
                }
                else
                {
                    // tmp1 = dest + src with the flags of add; src = the old dest
                    SR_llasm_helper_add_32(UD_Iadd, LR_TMP1, LR_TMP2, srcreg, 0);
                    OUTPUT_PARAMSTRING("mov %s, tmp2\n", LLREGSTR(srcreg));
                }

                // the destination last (xadd eax, eax: the sum)
                if (dstreg != LR_NONE)
                {
                    OUTPUT_PARAMSTRING("mov %s, tmp1\n", LLREGSTR(dstreg));
                }
                else
                {
                    SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP1);
                }
            }
            break;
        case UD_Ixchg:
            {
                /* no flags affected */

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[1].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_EAX && ud_obj.operand[0].base <= UD_R_EDI)
                        {
                            OUTPUT_PARAMSTRING("mov tmp1, %s\n", X86REGSTR(ud_obj.operand[0].base));
                            OUTPUT_PARAMSTRING("mov %s, %s\n", X86REGSTR(ud_obj.operand[0].base), X86REGSTR(ud_obj.operand[1].base));
                            OUTPUT_PARAMSTRING("mov %s, tmp1\n", X86REGSTR(ud_obj.operand[1].base));
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                        {
                            OUTPUT_PARAMSTRING("mov tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                            OUTPUT_PARAMSTRING("ins16 %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AL && ud_obj.operand[0].base <= UD_R_BL)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                OUTPUT_PARAMSTRING("mov tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("ins8ll %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                OUTPUT_PARAMSTRING("mov tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("ins8lh %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                        }
                        else if (ud_obj.operand[0].base >= UD_R_AH && ud_obj.operand[0].base <= UD_R_BH)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                OUTPUT_PARAMSTRING("mov tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("ins8hl %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("ins8lh %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                OUTPUT_PARAMSTRING("mov tmp1, %s\n", X862LLSTR(ud_obj.operand[0].base));
                                OUTPUT_PARAMSTRING("ins8hh %s, %s, %s\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                        }
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 32)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            SR_disassemble_write_mem_word(cOutput, &memadr, X862LLREG(ud_obj.operand[1].base));

                            OUTPUT_PARAMSTRING("mov %s, tmp1\n", X86REGSTR(ud_obj.operand[1].base));
                        }
                    }
                    else if (ud_obj.operand[0].size == 16)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, X862LLREG(ud_obj.operand[1].base));

                            OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                            OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                        }
                    }
                    else if (ud_obj.operand[0].size == 8)
                    {
                        if (ud_obj.operand[1].type == UD_OP_REG)
                        {
                            if (ud_obj.operand[1].base >= UD_R_AL && ud_obj.operand[1].base <= UD_R_BL)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_disassemble_write_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[1].base), WRITE8LOW);

                                OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                                OUTPUT_PARAMSTRING("or %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                            }
                            else if (ud_obj.operand[1].base >= UD_R_AH && ud_obj.operand[1].base <= UD_R_BH)
                            {
                                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_RW, ZERO_EXTEND, &memadr);

                                SR_disassemble_read_mem_byte(cOutput, &memadr, LR_TMP1, READ8TO32ZERO);

                                SR_disassemble_write_mem_byte(cOutput, &memadr, X862LLREG(ud_obj.operand[1].base), WRITE8HIGH);

                                OUTPUT_PARAMSTRING("ins8hl %s, %s, tmp1\n", X862LLSTR(ud_obj.operand[1].base), X862LLSTR(ud_obj.operand[1].base));
                            }

                        }
                    }

                }
            }
            break;
        case UD_Ixlatb:
            {
                /* no flags affected */

                OUTPUT_STRING("and tmp1, eax, 0xff\n");
                OUTPUT_STRING("add tmp2, ebx, tmp1\n");
                OUTPUT_STRING("load8z tmp0, tmp2, 1\n");
                OUTPUT_STRING("and eax, eax, 0xffffff00\n");
                OUTPUT_STRING("or eax, eax, tmp0\n");
            }
            break;
        case UD_Ifadd:
        case UD_Ifdiv:
        case UD_Ifmul:
        case UD_Ifsub:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifadd) instr = "FADD";
                else if (ud_obj.mnemonic == UD_Ifdiv) instr = "FDIV";
                else if (ud_obj.mnemonic == UD_Ifmul) instr = "FMUL";
                else /*if (ud_obj.mnemonic == UD_Ifsub)*/ instr = "FSUB";

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 64)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_doubleword(cOutput, &memadr);

                            OUTPUT_PARAMSTRING("%s_DOUBLE tmp1, tmp2\n", instr);
                        }
                        else if (ud_obj.operand[0].size == 32)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            OUTPUT_PARAMSTRING("%s_FLOAT tmp1\n", instr);
                        }
                    }
                }
                else
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                if (ud_obj.operand[1].base >= UD_R_ST0 && ud_obj.operand[1].base <= UD_R_ST7)
                                {
                                    if (ud_obj.operand[0].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[1].base));
                                    }
                                    else if (ud_obj.operand[1].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("%s_TO_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                                    }
                                }
                            }
                        }
                    }
                }

            }
            break;
        case UD_Ifaddp:
        case UD_Ifdivp:
        case UD_Ifmulp:
        case UD_Ifsubp:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifaddp) instr = "FADDP";
                else if (ud_obj.mnemonic == UD_Ifdivp) instr = "FDIVP";
                else if (ud_obj.mnemonic == UD_Ifmulp) instr = "FMULP";
                else /*if (ud_obj.mnemonic == UD_Ifsubp)*/ instr = "FSUBP";

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                        }
                    }
                }
                else
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                if (ud_obj.operand[1].base >= UD_R_ST0 && ud_obj.operand[1].base <= UD_R_ST7)
                                {
                                    if (ud_obj.operand[1].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                                    }
                                }
                            }
                        }
                    }
                }

            }
            break;
        case UD_If2xm1:
        case UD_Ifldl2e:
        case UD_Ifldpi:
        case UD_Ifprem:
        case UD_Ifprem1:
        case UD_Ifscale:
        case UD_Iftst:
        case UD_Ifabs:
        case UD_Ifchs:
        case UD_Ifcompp:
        case UD_Ifcos:
        case UD_Ifld1:
        case UD_Ifldlg2:
        case UD_Ifldln2:
        case UD_Ifldz:
        case UD_Ifninit:
        case UD_Ifpatan:
        case UD_Ifptan:
        case UD_Ifrndint:
        case UD_Ifsincos:
        case UD_Ifsin:
        case UD_Ifsqrt:
        case UD_Ifucompp:
        case UD_Ifxam:
        case UD_Ifyl2x:
        case UD_Ifyl2xp1:
        case UD_Ifldl2t:
        case UD_Ifincstp:
        case UD_Ifdecstp:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifabs) instr = "FABS";
                else if (ud_obj.mnemonic == UD_If2xm1) instr = "F2XM1";
                else if (ud_obj.mnemonic == UD_Ifldl2e) instr = "FLDL2E";
                else if (ud_obj.mnemonic == UD_Ifldpi) instr = "FLDPI";
                else if (ud_obj.mnemonic == UD_Ifprem) instr = "FPREM";
                else if (ud_obj.mnemonic == UD_Ifprem1) instr = "FPREM1";
                else if (ud_obj.mnemonic == UD_Ifscale) instr = "FSCALE";
                else if (ud_obj.mnemonic == UD_Iftst) instr = "FTST";
                else if (ud_obj.mnemonic == UD_Ifchs) instr = "FCHS";
                else if (ud_obj.mnemonic == UD_Ifcompp) instr = "FCOMPP";
                else if (ud_obj.mnemonic == UD_Ifcos) instr = "FCOS";
                else if (ud_obj.mnemonic == UD_Ifld1) instr = "FLD1";
                else if (ud_obj.mnemonic == UD_Ifldlg2) instr = "FLDLG2";
                else if (ud_obj.mnemonic == UD_Ifldln2) instr = "FLDLN2";
                else if (ud_obj.mnemonic == UD_Ifldz) instr = "FLDZ";
                else if (ud_obj.mnemonic == UD_Ifninit) instr = "FNINIT";
                else if (ud_obj.mnemonic == UD_Ifpatan) instr = "FPATAN";
                else if (ud_obj.mnemonic == UD_Ifptan) instr = "FPTAN";
                else if (ud_obj.mnemonic == UD_Ifrndint) instr = "FRNDINT";
                else if (ud_obj.mnemonic == UD_Ifsincos) instr = "FSINCOS";
                else if (ud_obj.mnemonic == UD_Ifsin) instr = "FSIN";
                else if (ud_obj.mnemonic == UD_Ifsqrt) instr = "FSQRT";
                else if (ud_obj.mnemonic == UD_Ifucompp) instr = "FUCOMPP";
                else if (ud_obj.mnemonic == UD_Ifxam) instr = "FXAM";
                else if (ud_obj.mnemonic == UD_Ifyl2xp1) instr = "FYL2XP1";
                else if (ud_obj.mnemonic == UD_Ifldl2t) instr = "FLDL2T";
                else if (ud_obj.mnemonic == UD_Ifincstp) instr = "FINCSTP";
                else if (ud_obj.mnemonic == UD_Ifdecstp) instr = "FDECSTP";
                else /*if (ud_obj.mnemonic == UD_Ifyl2x)*/ instr = "FYL2X";

                if (ud_obj.operand[0].type == UD_NONE)
                {
                    OUTPUT_PARAMSTRING("%s_VOID\n", instr);
                }

            }
            break;
        case UD_Ifcom:
        case UD_Ifcomp:
        case UD_Ifucom:
        case UD_Ifucomp:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifcom) instr = "FCOM";
                else if (ud_obj.mnemonic == UD_Ifcomp) instr = "FCOMP";
                else if (ud_obj.mnemonic == UD_Ifucom) instr = "FUCOM";
                else /*if (ud_obj.mnemonic == UD_Ifucomp)*/ instr = "FUCOMP";

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 64)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_doubleword(cOutput, &memadr);

                            OUTPUT_PARAMSTRING("%s_DOUBLE tmp1, tmp2\n", instr);
                        }
                        else if (ud_obj.operand[0].size == 32)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            OUTPUT_PARAMSTRING("%s_FLOAT tmp1\n", instr);
                        }
                    }
                }
                else
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                if (ud_obj.operand[1].base >= UD_R_ST0 && ud_obj.operand[1].base <= UD_R_ST7)
                                {
                                    if (ud_obj.operand[0].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[1].base));
                                    }
                                }
                            }
                        }
                    }
                }

            }
            break;
        case UD_Ifcomi:
        case UD_Ifcomip:
        case UD_Ifucomi:
        case UD_Ifucomip:
            {
                /* ZF,PF,CF - modified from the compare (unordered: all three), OF,SF,AF - cleared;
                 * as fcom/fucom (FCOM_ST), whose C0, C2 and C3 (FNSTSW_VOID) are 8 bits above
                 * CF, PF and ZF; unlike the CPU's, they stay in the status word */
                const ud_operand_t *op;
                int pop;

                op = (ud_obj.operand[1].type != UD_NONE) ? &(ud_obj.operand[1]) : &(ud_obj.operand[0]);
                if (op->type != UD_OP_REG || op->base < UD_R_ST0 || op->base > UD_R_ST7) break;
                if (ud_obj.operand[1].type != UD_NONE && (ud_obj.operand[0].type != UD_OP_REG || ud_obj.operand[0].base != UD_R_ST0)) break;

                pop = (ud_obj.mnemonic == UD_Ifcomip) || (ud_obj.mnemonic == UD_Ifucomip);

                OUTPUT_PARAMSTRING("%s_ST %i\n", ((ud_obj.mnemonic == UD_Ifcomi) || (ud_obj.mnemonic == UD_Ifcomip)) ? (pop ? "FCOMP" : "FCOM") : (pop ? "FUCOMP" : "FUCOM"), X87REGNUM(op->base));
                OUTPUT_STRING("FNSTSW_VOID\n");
                OUTPUT_STRING("lshr tmp1, tmp0, 8\n");
                OUTPUT_STRING("and tmp1, tmp1, CF | PF | ZF\n");
                OUTPUT_STRING("and eflags, eflags, ~(CF|PF|AF|ZF|SF|OF)\n");
                OUTPUT_STRING("or eflags, eflags, tmp1\n");
            }
            break;
        case UD_Ifcmovb:
        case UD_Ifcmove:
        case UD_Ifcmovbe:
        case UD_Ifcmovu:
        case UD_Ifcmovnb:
        case UD_Ifcmovne:
        case UD_Ifcmovnbe:
        case UD_Ifcmovnu:
            {
                /* no flags affected; ST(0) = ST(i) when the condition holds */
                const ud_operand_t *op;

                op = (ud_obj.operand[1].type != UD_NONE) ? &(ud_obj.operand[1]) : &(ud_obj.operand[0]);
                if (op->type != UD_OP_REG || op->base < UD_R_ST0 || op->base > UD_R_ST7) break;

                switch (ud_obj.mnemonic)
                {
                    case UD_Ifcmovb:
                    case UD_Ifcmovnb:
                        OUTPUT_STRING("and tmp1, eflags, CF\n");
                        break;
                    case UD_Ifcmove:
                    case UD_Ifcmovne:
                        OUTPUT_STRING("and tmp1, eflags, ZF\n");
                        break;
                    case UD_Ifcmovbe:
                    case UD_Ifcmovnbe:
                        OUTPUT_STRING("and tmp1, eflags, CF | ZF\n");
                        break;
                    default: // UD_Ifcmovu, UD_Ifcmovnu
                        OUTPUT_STRING("and tmp1, eflags, PF\n");
                        break;
                }
                if ((ud_obj.mnemonic == UD_Ifcmovnb) || (ud_obj.mnemonic == UD_Ifcmovne) || (ud_obj.mnemonic == UD_Ifcmovnbe) || (ud_obj.mnemonic == UD_Ifcmovnu))
                {
                    OUTPUT_STRING("cmovz tmp1, tmp1, 1, 0\n");
                }

                OUTPUT_PARAMSTRING("FCMOV_ST tmp1, %i\n", X87REGNUM(op->base));
            }
            break;
        case UD_Ifdivr:
        case UD_Ifsubr:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifdivr) instr = "FDIVR";
                else /*if (ud_obj.mnemonic == UD_Ifsubr)*/ instr = "FSUBR";

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 64)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_doubleword(cOutput, &memadr);

                            OUTPUT_PARAMSTRING("%s_DOUBLE tmp1, tmp2\n", instr);
                        }
                        else if (ud_obj.operand[0].size == 32)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            OUTPUT_PARAMSTRING("%s_FLOAT tmp1\n", instr);
                        }
                    }
                }
                else
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                if (ud_obj.operand[1].base >= UD_R_ST0 && ud_obj.operand[1].base <= UD_R_ST7)
                                {
                                    if (ud_obj.operand[0].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[1].base));
                                    }
                                    else if (ud_obj.operand[1].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("%s_TO_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                                    }
                                }
                            }
                        }
                    }
                }

            }
            break;
        case UD_Ifdivrp:
        case UD_Ifsubrp:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifdivrp) instr = "FDIVRP";
                else /*if (ud_obj.mnemonic == UD_Ifsubrp)*/ instr = "FSUBRP";

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                        }
                    }
                }
                else
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                if (ud_obj.operand[1].base >= UD_R_ST0 && ud_obj.operand[1].base <= UD_R_ST7)
                                {
                                    if (ud_obj.operand[1].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                                    }
                                }
                            }
                        }
                    }
                }

            }
            break;
        case UD_Ifiadd:
        case UD_Ifidiv:
        case UD_Ifidivr:
        case UD_Ifimul:
        case UD_Ifisub:
        case UD_Ifisubr:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifiadd) instr = "FIADD";
                else if (ud_obj.mnemonic == UD_Ifidiv) instr = "FIDIV";
                else if (ud_obj.mnemonic == UD_Ifidivr) instr = "FIDIVR";
                else if (ud_obj.mnemonic == UD_Ifimul) instr = "FIMUL";
                else if (ud_obj.mnemonic == UD_Ifisub) instr = "FISUB";
                else /*if (ud_obj.mnemonic == UD_Ifisubr)*/ instr = "FISUBR";

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 32)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            OUTPUT_PARAMSTRING("%s_INT32 tmp1\n", instr);
                        }
                        else if (ud_obj.operand[0].size == 16)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32SIGN);

                            OUTPUT_PARAMSTRING("%s_INT32 tmp1\n", instr);
                        }
                    }
                }

            }
            break;
        case UD_Ifild:
            {
                /* no flags affected */

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 64)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_doubleword(cOutput, &memadr);

                            OUTPUT_STRING("FILD_INT64 tmp1, tmp2\n");
                        }
                        else if (ud_obj.operand[0].size == 32)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            OUTPUT_STRING("FILD_INT32 tmp1\n");
                        }
                        else if (ud_obj.operand[0].size == 16)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, SIGN_EXTEND, &memadr);

                            SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32SIGN);

                            OUTPUT_STRING("FILD_INT32 tmp1\n");
                        }
                    }
                }

            }
            break;
        case UD_Ifist:
            {
                /* no flags affected */

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 32)
                        {
                            OUTPUT_STRING("FIST_INT32\n");

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP0);
                        }
                        else if (ud_obj.operand[0].size == 16)
                        {
                            OUTPUT_STRING("FIST_INT16\n");

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP0);
                        }
                    }
                }

            }
            break;
        case UD_Ifistp:
        case UD_Ifisttp:
            {
                /* no flags affected; fisttp (SSE3) truncates, whatever the rounding control */
                const char *fistp;

                fistp = (ud_obj.mnemonic == UD_Ifisttp) ? "FISTTP" : "FISTP";

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 64)
                        {
                            OUTPUT_PARAMSTRING("%s_INT64\n", fistp);

                            OUTPUT_STRING("load tmp1, tmp0, 4\n");
                            OUTPUT_STRING("add tmpadr, tmp0, 4\n");
                            OUTPUT_STRING("load tmp2, tmpadr, 4\n");

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            SR_disassemble_write_mem_doubleword(cOutput, &memadr);
                        }
                        else if (ud_obj.operand[0].size == 32)
                        {
                            OUTPUT_PARAMSTRING("%s_INT32\n", fistp);

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP0);
                        }
                        else if (ud_obj.operand[0].size == 16)
                        {
                            OUTPUT_PARAMSTRING("%s_INT16\n", fistp);

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP0);
                        }
                    }
                }

            }
            break;
        case UD_Ifbld:
        case UD_Ifbstp:
            {
                /* no flags affected; 18-digit packed BCD, 10 bytes */

                if (ud_obj.operand[0].type == UD_OP_MEM && ud_obj.operand[1].type == UD_NONE)
                {
                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                    OUTPUT_PARAMSTRING("%s %s\n", (ud_obj.mnemonic == UD_Ifbld) ? "FBLD_BCD" : "FBSTP_BCD", memadr.madr);
                }
            }
            break;
        case UD_Ifld:
            {
                /* no flags affected */

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            OUTPUT_PARAMSTRING("FLD_ST %i\n", X87REGNUM(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 64)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_doubleword(cOutput, &memadr);

                            OUTPUT_STRING("FLD_DOUBLE tmp1, tmp2\n");
                        }
                        else if (ud_obj.operand[0].size == 32)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                            SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);

                            OUTPUT_STRING("FLD_FLOAT tmp1\n");
                        }
                        // 80-bit: the helper reads the 10 bytes itself
                        else if (ud_obj.operand[0].size == 80)
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                            OUTPUT_PARAMSTRING("FLD_LDOUBLE %s\n", memadr.madr);
                        }
                    }
                }
                else
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                if (ud_obj.operand[1].base >= UD_R_ST0 && ud_obj.operand[1].base <= UD_R_ST7)
                                {
                                    if (ud_obj.operand[0].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("FLD_ST %i\n", X87REGNUM(ud_obj.operand[1].base));
                                    }
                                }
                            }
                        }
                    }
                }

            }
            break;
        case UD_Ifldcw:
            {
                /* no flags affected */

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 16)
                    {
                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32ZERO);

                        OUTPUT_STRING("FLDCW_UINT16 tmp1\n");
                    }
                }
            }
            break;
        case UD_Ifldenv:
        case UD_Ifnstenv:
        case UD_Ifrstor:
        case UD_Ifnsave:
            {
                /* no flags affected */

                char *instr;

                SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                if (ud_obj.mnemonic == UD_Ifldenv) instr = "FLDENV";
                else if (ud_obj.mnemonic == UD_Ifnstenv) instr = "FNSTENV";
                else if (ud_obj.mnemonic == UD_Ifrstor) instr = "FRSTOR";
                else /*if (ud_obj.mnemonic == UD_Ifnsave)*/ instr = "FNSAVE";

                OUTPUT_PARAMSTRING("%s_MEM %s\n", instr, memadr.madr);
            }
            break;
        case UD_Ifnstcw:
        case UD_Ifnstsw:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifnstcw) instr = "FNSTCW";
                else /*if (ud_obj.mnemonic == UD_Ifnstsw)*/ instr = "FNSTSW";

                if (ud_obj.operand[0].type == UD_OP_REG)
                {
                    if (ud_obj.operand[0].base >= UD_R_AX && ud_obj.operand[0].base <= UD_R_DI)
                    {
                        OUTPUT_PARAMSTRING("%s_VOID\n", instr);
                        OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                        OUTPUT_PARAMSTRING("or %s, %s, tmp0\n", X862LLSTR(ud_obj.operand[0].base), X862LLSTR(ud_obj.operand[0].base));
                    }
                }
                else if (ud_obj.operand[0].type == UD_OP_MEM)
                {
                    if (ud_obj.operand[0].size == 16)
                    {
                        OUTPUT_PARAMSTRING("%s_VOID\n", instr);

                        SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                        SR_disassemble_write_mem_halfword(cOutput, &memadr, LR_TMP0);
                    }
                }
            }
            break;
        case UD_Ifst:
        case UD_Ifstp:
        case UD_Ifstp1:
            {
                /* no flags affected */

                char *instr;

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.mnemonic == UD_Ifst) instr = "FST";
                else /*if (ud_obj.mnemonic == UD_Ifstp or UD_Ifstp1: D9 D8+i, an alias of fstp st(i))*/ instr = "FSTP";

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            OUTPUT_PARAMSTRING("%s_ST %i\n", instr, X87REGNUM(ud_obj.operand[0].base));
                        }
                    }
                    else if (ud_obj.operand[0].type == UD_OP_MEM)
                    {
                        if (ud_obj.operand[0].size == 64)
                        {
                            OUTPUT_PARAMSTRING("%s_DOUBLE\n", instr);

                            OUTPUT_STRING("load tmp1, tmp0, 4\n");
                            OUTPUT_STRING("add tmpadr, tmp0, 4\n");
                            OUTPUT_STRING("load tmp2, tmpadr, 4\n");

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            SR_disassemble_write_mem_doubleword(cOutput, &memadr);
                        }
                        else if (ud_obj.operand[0].size == 32)
                        {
                            OUTPUT_PARAMSTRING("%s_FLOAT\n", instr);

                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_WRITE, ZERO_EXTEND, &memadr);

                            SR_disassemble_write_mem_word(cOutput, &memadr, LR_TMP0);
                        }
                        // 80-bit (fstp only, fst has no such form): the helper writes the 10 bytes itself
                        else if ((ud_obj.operand[0].size == 80) && (ud_obj.mnemonic == UD_Ifstp))
                        {
                            SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_REG, ZERO_EXTEND, &memadr);

                            OUTPUT_PARAMSTRING("FSTP_LDOUBLE %s\n", memadr.madr);
                        }
                    }
                }

            }
            break;
        case UD_Ifxch:
            {
                /* no flags affected */

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                if (ud_obj.operand[1].type == UD_NONE)
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            OUTPUT_PARAMSTRING("FXCH_ST %i\n", X87REGNUM(ud_obj.operand[0].base));
                        }
                    }
                }
                else
                {
                    if (ud_obj.operand[0].type == UD_OP_REG)
                    {
                        if (ud_obj.operand[0].base >= UD_R_ST0 && ud_obj.operand[0].base <= UD_R_ST7)
                        {
                            if (ud_obj.operand[1].type == UD_OP_REG)
                            {
                                if (ud_obj.operand[1].base >= UD_R_ST0 && ud_obj.operand[1].base <= UD_R_ST7)
                                {
                                    if (ud_obj.operand[0].base == UD_R_ST0)
                                    {
                                        OUTPUT_PARAMSTRING("FXCH_ST %i\n", X87REGNUM(ud_obj.operand[1].base));
                                    }
                                }
                            }
                        }
                    }
                }

            }
            break;
        case UD_Iwait:
            {
                /* no flags affected */

                //if (flags_to_write)
                //{
                //    fprintf(stderr, "Error: flags not calculated - %i - %i - %s\n", Entry, cur_ofs, output->str);
                //}

                OUTPUT_STRING("; wait\n");
            }
            break;
        case UD_Ifclex:
            {
                OUTPUT_STRING("; fclex\n");
            }
            break;
        case UD_Iffree:
        case UD_Iffreep:
        case UD_Ifnop:
            {
                /* no flags affected; the emulation keeps no tag word: ffree changes nothing,
                 * ffreep pops */
                if (ud_obj.mnemonic == UD_Iffreep)
                {
                    OUTPUT_STRING("FINCSTP_VOID\n");
                }
                else
                {
                    OUTPUT_PARAMSTRING("; %s\n", (ud_obj.mnemonic == UD_Ifnop) ? "fnop" : "ffree");
                }
            }
            break;
        case UD_Ificom:
        case UD_Ificomp:
            {
                /* no flags affected: the compare of st0 with an integer of 16 or 32 bits */
                if (ud_obj.operand[0].type == UD_OP_MEM && (ud_obj.operand[0].size == 32 || ud_obj.operand[0].size == 16))
                {
                    SR_disassemble_get_madr(cOutput, &(ud_obj.operand[0]), fixup[0], extrn[0], UD_NONE, MADR_READ, ZERO_EXTEND, &memadr);

                    if (ud_obj.operand[0].size == 32)
                    {
                        SR_disassemble_read_mem_word(cOutput, &memadr, LR_TMP1);
                    }
                    else
                    {
                        SR_disassemble_read_mem_halfword(cOutput, &memadr, LR_TMP1, READ16TO32SIGN);
                    }

                    OUTPUT_PARAMSTRING("%s_INT32 tmp1\n", (ud_obj.mnemonic == UD_Ificom) ? "FICOM" : "FICOMP");
                }
            }
            break;

        default:
            fprintf(stderr, "Error: unknown instruction - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);

            return 5;
    }
real16_done:

    if (llasm_register_error)
    {
            fprintf(stderr, "Error: llasm register error - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);

            return 8;
    }

    if (cOutput[0] == 0)
    {
            if (!real_mode)
            {
                fprintf(stderr, "Error: llasm instruction error - %i - %i - %s\n", Entry, (unsigned int)cur_ofs, output->str);

                return 7;
            }

            /* 16-bit code: often data that a wrong flow took for code, so SR goes on */
            if (!SR_llasm_dry_run)
            {
                fprintf(stderr, "Warning: untranslated instruction - 0x%x - %s\n", (unsigned int)(section[Entry].start + cur_ofs), output->str);
            }
            OUTPUT_STRING("; untranslated\n");
    }

    if (!SR_llasm_dry_run)
    {
        char *newstr, *pos;

        if ((last_instruction != 0) || ((last_instruction == 0) && (*plast_instruction != 0)))
        {
            if (last_instruction == 0)
            {
                SR_add_label(Entry, cur_ofs + decoded_length);
            }

            if (last_instruction >= 0)
            {
                SR_get_label(cLabel, section[Entry].start + cur_ofs + decoded_length);

                OUTPUT_PARAMSTRING("\ntcall %s\n", cLabel);
            }

            OUTPUT_STRING("endp\n");
        }

        newstr = (char *) malloc(strlen(cOutput) + strlen(output->str) + 3);
        if (newstr == NULL)
        {
            fprintf(stderr, "Error: not enough memory - %i - %i\n", Entry, (unsigned int)cur_ofs);

            return 3;
        }

        newstr[0] = ';';
        strcpy(&(newstr[1]), output->str);

        pos = strchr(newstr, '\n');
        if (pos == NULL)
        {
            if (newstr[1] != 0)
            {
                pos = newstr + strlen(newstr) - 1;
                while (*pos == ' ')
                {
                    *pos = 0;
                    pos--;
                }
            }
        }
        else
        {
            while (pos != NULL)
            {
                *pos = ';';

                pos = strchr(pos, '\n');
            }
        }

        strcat(newstr, "\n");
        strcat(newstr, cOutput);

        free(output->str);
        output->str = newstr;
    }


#ifdef DISPLAY_DISASSEMBLY
    printf("loc_%X: %s\n", section[Entry].start + cur_ofs, output->str);
#endif


    *pflags_write = flags_write;
    *pflags_read = flags_read;
    *plast_instruction = last_instruction;

    return 0;

#undef OUTPUT_PARAMSTRING
#undef OUTPUT_STRING
#undef OUTPUT_ACTION
}


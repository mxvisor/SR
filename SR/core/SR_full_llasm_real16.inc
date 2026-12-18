/**
 *
 *  Copyright (C) 2026 mxvisor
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

/* The llasm of 16-bit real-mode code (frontends/mz, core/SR_real16.c):
 * included by SR_full_llasm_instr.c, whose SR_disassemble_llasm_instruction
 * asks it first for every instruction of a real-mode input.  It takes the
 * instructions whose meaning differs from 32-bit code: the stack (SS:SP, 16
 * bits), calls and returns, jumps through memory, the segment registers, the
 * string instructions (DS:SI, ES:DI, CX), lea, xlat, lds/les, loop/jcxz.  The
 * rest (arithmetic, moves, flags) goes on to the 32-bit cases, whose memory
 * operands SR_disassemble_get_memory_address computes as segment base plus a
 * 16-bit offset for a real-mode input (a 32-bit one with the address-size
 * prefix 67, as the unreal mode has it).
 *
 * The run time (the SDK's DOS runtime, real mode):
 *   x86_cs, x86_ds, x86_es, x86_ss   the bases (segment << 4) of CS, DS, ES
 *                            and SS
 *   x86_dispatch16 $, linear the procedure of the code at a linear address
 *                            (a return address, a far pointer), from the
 *                            table SR writes (real16_targets)
 *   x86_string16 $, kind     a string instruction (kind: SR_STRING16_*)
 *   x86_bcd16 $, kind        daa, das, aaa, aas (kind 0-3) on AL, AH, the flags
 *   x86_int16 $, n           int n: the program's handler of the vector, or
 *                            the runtime's service
 * CS is a run-time value, as on the CPU: code is often reached by a near
 * call from a segment other than the one SR gives its address
 * (SR_real_mode_cs), so the offsets of its [cs:...] operands, near returns and
 * jump tables are from the CS of the caller.  A far call or jump, retf, iret
 * and the runtime (the entry, interrupts) set it.  SP is the esp register, a
 * 16-bit value.  A call pushes the return offset (the linear address of the
 * next instruction minus the base of CS, and CS for a far call) as the CPU
 * does, and a return goes to the procedure of CS << 4 plus the offset through
 * x86_dispatch16. */

#define SR_STRING16_MOVS 0
#define SR_STRING16_STOS 1
#define SR_STRING16_LODS 2
#define SR_STRING16_SCAS 3
#define SR_STRING16_CMPS 4
#define SR_STRING16_INS  5
#define SR_STRING16_OUTS 6

#define R16_OUT(...) do { char r16_part[256]; sprintf(r16_part, __VA_ARGS__); strcat(r16_out, r16_part); } while (0)

static const char *r16_segvar(enum ud_type seg)
{
    switch (seg)
    {
        case UD_R_CS: return "x86_cs";
        case UD_R_ES: return "x86_es";
        case UD_R_SS: return "x86_ss";
        case UD_R_FS: return "x86_fs";
        case UD_R_GS: return "x86_gs";
        default: return "x86_ds";
    }
}

// an NE (protected mode): the variable of the selector in a segment register
static const char *r16_selvar(enum ud_type seg)
{
    switch (seg)
    {
        case UD_R_CS: return "x86_cs_sel";
        case UD_R_ES: return "x86_es_sel";
        case UD_R_SS: return "x86_ss_sel";
        case UD_R_FS: return "x86_fs_sel";
        case UD_R_GS: return "x86_gs_sel";
        default: return "x86_ds_sel";
    }
}

// the number of a segment register for x86_segment16 (as the CPU numbers them)
static unsigned int r16_segnum(enum ud_type seg)
{
    switch (seg)
    {
        case UD_R_ES: return 0;
        case UD_R_CS: return 1;
        case UD_R_SS: return 2;
        case UD_R_FS: return 4;
        case UD_R_GS: return 5;
        default: return 3;
    }
}

// push of the 32-bit llasm register (or constant) src: its low 16 bits, or
// with o32 all of it; trashes tmpadr
static void r16_push_n(char *r16_out, const char *src, int o32)
{
    R16_OUT("sub esp, esp, %d\n", o32 ? 4 : 2);
    R16_OUT("and esp, esp, 0xffff\n");
    R16_OUT("load tmpadr, x86_ss, 4\n");
    R16_OUT("add tmpadr, tmpadr, esp\n");
    R16_OUT("%s %s, tmpadr, 1\n", o32 ? "store" : "store16", src);
}

static void r16_push(char *r16_out, const char *src)
{
    r16_push_n(r16_out, src, 0);
}

// pop into the 32-bit llasm register dst (zero-extended); trashes tmpadr
// o32 (the operand size prefix of a return): a dword, of which dst gets the low word
static void r16_pop_n(char *r16_out, const char *dst, int o32)
{
    R16_OUT("load tmpadr, x86_ss, 4\n");
    R16_OUT("add tmpadr, tmpadr, esp\n");
    R16_OUT("load16z %s, tmpadr, 1\n", dst);
    R16_OUT("add esp, esp, %d\n", o32 ? 4 : 2);
    R16_OUT("and esp, esp, 0xffff\n");
}

static void r16_pop(char *r16_out, const char *dst)
{
    r16_pop_n(r16_out, dst, 0);
}

// pop of a dword (the operand size prefix) into the 32-bit llasm register dst; trashes tmpadr
static void r16_pop32(char *r16_out, const char *dst)
{
    R16_OUT("load tmpadr, x86_ss, 4\n");
    R16_OUT("add tmpadr, tmpadr, esp\n");
    R16_OUT("load %s, tmpadr, 1\n", dst);
    R16_OUT("add esp, esp, 4\n");
    R16_OUT("and esp, esp, 0xffff\n");
}

// a jump to the code at the linear address in the register reg (not tmp0)
static void r16_dispatch(char *r16_out, const char *reg)
{
    R16_OUT("call x86_dispatch16 $, %s\n", reg);
    R16_OUT("tcall tmp0\n");
}

// a memory operand with a 32-bit address (the address-size prefix 67): a 32-bit
// register in it, or a 32-bit displacement alone
static int r16_address32(const ud_operand_t *op)
{
    if (op->base >= UD_R_EAX && op->base <= UD_R_EDI) return 1;
    if (op->index >= UD_R_EAX && op->index <= UD_R_EDI) return 1;
    return op->base == UD_NONE && op->index == UD_NONE && op->offset == 32;
}

// the offset of a memory operand into dst (not tmp5): 16 bits, or with a 32-bit
// address (67) all 32 bits, which the unreal mode reaches beyond 64 KiB with;
// trashes tmp5
static void r16_offset(char *r16_out, const char *dst, const ud_operand_t *op)
{
    int32_t disp;
    int first = 1;
    const int a32 = r16_address32(op);

    if (op->offset == 8) disp = op->lval.sbyte;
    else if (op->offset == 16) disp = op->lval.sword;
    else if (op->offset == 32) disp = (int32_t) op->lval.udword;
    else disp = 0;

    if (op->base != UD_NONE)
    {
        R16_OUT("mov tmp5, %s\n", X862LLSTR(op->base));
        first = 0;
    }
    if (op->index != UD_NONE)
    {
        if (op->scale > 1)
        {
            // a 32-bit address ([reg + reg*n], the address-size prefix)
            R16_OUT("shl tmpadr, %s, %u\n", X862LLSTR(op->index), (op->scale == 8) ? 3u : (op->scale == 4) ? 2u : 1u);
            if (first) R16_OUT("mov tmp5, tmpadr\n");
            else R16_OUT("add tmp5, tmp5, tmpadr\n");
        }
        else if (first) R16_OUT("mov tmp5, %s\n", X862LLSTR(op->index));
        else R16_OUT("add tmp5, tmp5, %s\n", X862LLSTR(op->index));
        first = 0;
    }
    if (first) R16_OUT("mov tmp5, %i\n", a32 ? disp : (disp & 0xffff));
    else if (disp != 0) R16_OUT("add tmp5, tmp5, %i\n", disp);
    if (a32)
    {
        if (strcmp(dst, "tmp5") != 0) R16_OUT("mov %s, tmp5\n", dst);
    }
    else R16_OUT("and %s, tmp5, 0xffff\n", dst);
}

// a memory operand at a fixed linear address (SR_llasm_real16_smc: the
// written immediate of the instruction), 0 for none; set for one instruction
static uint_fast32_t r16_linear_operand;

// the linear address of a memory operand into dst (not tmp5, tmpadr may be);
// the segment: the prefix, or SS with BP in the address, or DS
static void r16_address(char *r16_out, const char *dst, const ud_operand_t *op)
{
    enum ud_type seg;

    if (r16_linear_operand != 0)
    {
        R16_OUT("mov %s, 0x%x\n", dst, (unsigned int)r16_linear_operand);
        return;
    }

    r16_offset(r16_out, "tmp5", op);

    seg = (enum ud_type) ud_obj.pfx_seg;
    if (seg == UD_NONE) seg = (op->base == UD_R_BP || op->base == UD_R_EBP || op->base == UD_R_ESP) ? UD_R_SS : UD_R_DS;

    R16_OUT("load tmpadr, %s, 4\n", r16_segvar(seg));
    R16_OUT("add %s, tmpadr, tmp5\n", dst);
}

// the linear address in the register reg (not tmp5) of the offset in the register
// off within CS
static void r16_code_address(char *r16_out, const char *reg, const char *off)
{
    R16_OUT("load tmp5, x86_cs, 4\n");
    R16_OUT("add %s, %s, tmp5\n", reg, off);
}

// pushes the return offset of a call: the linear address next minus the base of CS;
// o32 (the operand size prefix: 66 E8, 66 FF /2, 66 9A, 66 FF /3) as a dword, which ret with 66 pops
static void r16_push_return(char *r16_out, uint_fast32_t next, int o32)
{
    R16_OUT("load tmp5, x86_cs, 4\n");
    R16_OUT("mov tmp6, 0x%x\n", (unsigned int)next);
    R16_OUT("sub tmp6, tmp6, tmp5\n");
    R16_OUT("and tmp6, tmp6, 0xffff\n");
    r16_push_n(r16_out, "tmp6", o32);
}

// pushes CS (a far call)
static void r16_push_cs(char *r16_out, int o32)
{
    if (ne_mode)
    {
        R16_OUT("load tmp5, x86_cs_sel, 4\n");
    }
    else if (real_mode_unreal)
    {
        R16_OUT("call x86_segment_value16 $, 1\n");
        R16_OUT("mov tmp5, tmp0\n");
    }
    else
    {
        R16_OUT("load tmp5, x86_cs, 4\n");
        R16_OUT("lshr tmp5, tmp5, 4\n");
    }
    r16_push_n(r16_out, "tmp5", o32);
}

// the value of a 16-bit operand (register, segment register, immediate,
// memory) into the llasm register dst (not tmpadr, tmp5)
static int r16_read(char *r16_out, const char *dst, const ud_operand_t *op)
{
    if (op->type == UD_OP_REG)
    {
        if (op->base >= UD_R_AX && op->base <= UD_R_DI)
        {
            R16_OUT("and %s, %s, 0xffff\n", dst, X862LLSTR(op->base));
        }
        else if (op->base >= UD_R_EAX && op->base <= UD_R_EDI)
        {
            /* a 32-bit register (the operand-size prefix): its full value */
            R16_OUT("mov %s, %s\n", dst, X862LLSTR(op->base));
        }
        else if (op->base == UD_R_CS || op->base == UD_R_DS || op->base == UD_R_ES || op->base == UD_R_SS || op->base == UD_R_FS || op->base == UD_R_GS)
        {
            if (ne_mode)
            {
                R16_OUT("load %s, %s, 4\n", dst, r16_selvar(op->base));
            }
            else if (real_mode_unreal)
            {
                // the value loaded last (a selector), while the base is the one of that load
                R16_OUT("call x86_segment_value16 $, %u\n", r16_segnum(op->base));
                R16_OUT("mov %s, tmp0\n", dst);
            }
            else
            {
                R16_OUT("load %s, %s, 4\n", dst, r16_segvar(op->base));
                R16_OUT("lshr %s, %s, 4\n", dst, dst);
            }
        }
        else return 0;
    }
    else if (op->type == UD_OP_IMM)
    {
        R16_OUT("mov %s, 0x%x\n", dst, (unsigned int)(SR_disassemble_get_value(op, SIGN_EXTEND) & 0xffff));
    }
    else if (op->type == UD_OP_MEM)
    {
        r16_address(r16_out, "tmpadr", op);
        R16_OUT("load16z %s, tmpadr, 1\n", dst);
    }
    else return 0;
    return 1;
}

/* a segment register gets the value in the llasm register src; is16: src holds
 * a zero-extended 16-bit value already (else its low word is taken) */
static void r16_set_segment(char *r16_out, enum ud_type seg, const char *src, int is16)
{
    if (ne_mode)
    {
        // the selector and its base, from the runtime's LDT (the runtime takes the low word)
        R16_OUT("call x86_segment16 $, %u, %s\n", r16_segnum(seg), src);
        return;
    }
    if (real_mode_unreal)
    {
        // the unreal mode: the base from the GDT while PE is on, else segment << 4
        R16_OUT("call x86_segment_unreal16 $, %u, %s\n", r16_segnum(seg), src);
        return;
    }
    if (is16)
    {
        R16_OUT("shl tmp5, %s, 4\n", src);
    }
    else
    {
        R16_OUT("and tmp5, %s, 0xffff\n", src);
        R16_OUT("shl tmp5, tmp5, 4\n");
    }
    R16_OUT("store tmp5, %s, 4\n", r16_segvar(seg));
}

/* a far transfer through memory or the stack: CS gets the selector (segment)
 * in the register sel (trashed), dst the linear address of the offset in the
 * register off */
static void r16_far_target(char *r16_out, const char *sel, const char *off, const char *dst)
{
    if (ne_mode)
    {
        R16_OUT("call x86_segment16 $, 1, %s\n", sel);
        R16_OUT("load %s, x86_cs, 4\n", sel);
        R16_OUT("add %s, %s, %s\n", dst, sel, off);
        return;
    }
    if (real_mode_unreal)
    {
        // the base from the GDT while PE is on, else segment << 4
        R16_OUT("call x86_segment_unreal16 $, 1, %s\n", sel);
        R16_OUT("load %s, x86_cs, 4\n", sel);
        R16_OUT("add %s, %s, %s\n", dst, sel, off);
        return;
    }
    R16_OUT("shl %s, %s, 4\n", sel, sel);
    R16_OUT("add %s, %s, %s\n", dst, sel, off);
    R16_OUT("store %s, x86_cs, 4\n", sel);
}

// CS of a far call or jump to a constant selector (segment)
static void r16_far_cs_const(char *r16_out, uint_fast32_t seg)
{
    if (real_mode_unreal && !ne_mode)
    {
        /* the base from the GDT while PE is on (the analysis took the base of
         * real_mode_selector of SR.cfg), else segment << 4 */
        R16_OUT("mov tmp1, 0x%x\n", (unsigned int)(seg & 0xffff));
        R16_OUT("call x86_segment_unreal16 $, 1, tmp1\n");
        return;
    }
    R16_OUT("mov tmp1, 0x%x\n", (unsigned int)SR_seg_base(seg));
    R16_OUT("store tmp1, x86_cs, 4\n");
    if (ne_mode)
    {
        R16_OUT("mov tmp1, 0x%x\n", (unsigned int)(seg & 0xffff));
        R16_OUT("store tmp1, x86_cs_sel, 4\n");
    }
}

// the value of an operand with the operand size prefix into the llasm register dst
// (not tmpadr, tmp5): a 32-bit register, an immediate (sign-extended), a dword in
// memory, or a segment register (zero-extended)
static int r16_read32(char *r16_out, const char *dst, const ud_operand_t *op)
{
    if (op->type == UD_OP_REG && op->base >= UD_R_EAX && op->base <= UD_R_EDI)
    {
        R16_OUT("mov %s, %s\n", dst, X862LLSTR(op->base));
    }
    else if (op->type == UD_OP_IMM)
    {
        R16_OUT("mov %s, 0x%x\n", dst, (unsigned int)SR_disassemble_get_value(op, SIGN_EXTEND));
    }
    else if (op->type == UD_OP_MEM)
    {
        r16_address(r16_out, "tmpadr", op);
        R16_OUT("load %s, tmpadr, 1\n", dst);
    }
    else return r16_read(r16_out, dst, op);
    return 1;
}

// op, or for a 32-bit register (with the operand size prefix) its low word in *low
static const ud_operand_t *r16_low_word(const ud_operand_t *op, ud_operand_t *low)
{
    if (op->type != UD_OP_REG || op->base < UD_R_EAX || op->base > UD_R_EDI) return op;
    *low = *op;
    low->base = (enum ud_type)(op->base - UD_R_EAX + UD_R_AX);
    low->size = 16;
    return low;
}

static int r16_is_segment(const ud_operand_t *op)
{
    return op->type == UD_OP_REG && (op->base == UD_R_ES || op->base == UD_R_CS || op->base == UD_R_SS || op->base == UD_R_DS || op->base == UD_R_FS || op->base == UD_R_GS);
}

/* Self-modifying code (SR_real16_smc_written): the program writes bytes of
 * this instruction.  The image is in the guest's memory at its linear
 * address, so the instruction reads the written bytes from there:
 *   clc/stc (the program turns one into the other): CF is bit 0 of the opcode;
 *   a written immediate of mov, add, sub, adc, sbb, and, or, xor, cmp, test
 *     with a register of the immediate's size: the immediate becomes the
 *     memory operand at the immediate's linear address, and the instruction goes on
 *     to its usual translation (returns 0);
 *   mov to memory with a written immediate: the value read from there.
 * Any other written byte is an error (-1).  1: done. */
static int SR_llasm_real16_smc(unsigned int Entry, uint_fast32_t cur_ofs, unsigned int decoded_length, char *r16_out)
{
    const uint_fast32_t at = section[Entry].start + cur_ofs;
    uint_fast32_t imm_at;
    unsigned int imm_bytes = 0;
    int imm_op = -1, k;
    ud_operand_t *op0 = &(ud_obj.operand[0]);

    if ((ud_obj.mnemonic == UD_Iclc || ud_obj.mnemonic == UD_Istc) && decoded_length == 1)
    {
        R16_OUT("mov tmpadr, 0x%x\n", (unsigned int)at);
        R16_OUT("load8z tmp1, tmpadr, 1\n");
        R16_OUT("and tmp1, tmp1, 1\n");
        R16_OUT("and eflags, eflags, ~CF\n");
        R16_OUT("or eflags, eflags, tmp1\n");
        return 1;
    }

    for (k = 0; k < 3; k++)
    {
        if (ud_obj.operand[k].type != UD_OP_IMM) continue;
        if (imm_op >= 0) return -1;     // two immediates (enter)
        imm_op = k;
        imm_bytes = ud_obj.operand[k].size / 8;
    }
    if (imm_op != 1 || imm_bytes == 0 || imm_bytes >= decoded_length) return -1;
    // only the immediate (the last bytes of the instruction) may be written
    if (SR_real16_smc_written(at, decoded_length - imm_bytes)) return -1;
    imm_at = at + decoded_length - imm_bytes;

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
            if (op0->type == UD_OP_REG && SR_smc_reg_size(op0->base) == ud_obj.operand[1].size)
            {
                ud_obj.operand[1].type = UD_OP_MEM;
                ud_obj.operand[1].base = UD_NONE;
                ud_obj.operand[1].index = UD_NONE;
                ud_obj.operand[1].scale = 0;
                ud_obj.operand[1].offset = 16;
                ud_obj.operand[1].lval.uword = 0;
                r16_linear_operand = imm_at;
                return 0;
            }
            if (ud_obj.mnemonic == UD_Imov && op0->type == UD_OP_MEM && (op0->size == 8 || op0->size == 16) && op0->size == ud_obj.operand[1].size)
            {
                r16_address(r16_out, "tmp2", op0);
                R16_OUT("mov tmpadr, 0x%x\n", (unsigned int)imm_at);
                R16_OUT("%s tmp1, tmpadr, 1\n", (op0->size == 8) ? "load8z" : "load16z");
                R16_OUT("%s tmp1, tmp2, 1\n", (op0->size == 8) ? "store8" : "store16");
                return 1;
            }
            break;
        default:
            break;
    }
    return -1;
}

/* An 8-, 16- or 32-bit register or memory operand into the llasm register dst
 * (zero-extended), and back from src; the address of a memory operand is in
 * tmp3 (r16_operand_load computes it).  0: an operand of another kind. */
static int r16_operand_load(char *r16_out, const char *dst, const ud_operand_t *op)
{
    if (op->type == UD_OP_MEM)
    {
        r16_address(r16_out, "tmp3", op);
        R16_OUT("%s %s, tmp3, 1\n", (op->size == 8) ? "load8z" : (op->size == 16) ? "load16z" : "load", dst);
        return 1;
    }
    if (op->type != UD_OP_REG) return 0;
    if (op->base >= UD_R_EAX && op->base <= UD_R_EDI) R16_OUT("mov %s, %s\n", dst, X862LLSTR(op->base));
    else if (op->base >= UD_R_AX && op->base <= UD_R_DI) R16_OUT("and %s, %s, 0xffff\n", dst, X862LLSTR(op->base));
    else if (op->base >= UD_R_AL && op->base <= UD_R_BL) R16_OUT("and %s, %s, 0xff\n", dst, X862LLSTR(op->base));
    else if (op->base >= UD_R_AH && op->base <= UD_R_BH)
    {
        R16_OUT("lshr %s, %s, 8\n", dst, X862LLSTR(op->base));
        R16_OUT("and %s, %s, 0xff\n", dst, dst);
    }
    else return 0;
    return 1;
}

static void r16_operand_store(char *r16_out, const char *src, const ud_operand_t *op)
{
    if (op->type == UD_OP_MEM)
    {
        R16_OUT("%s %s, tmp3, 1\n", (op->size == 8) ? "store8" : (op->size == 16) ? "store16" : "store", src);
    }
    else if (op->base >= UD_R_EAX && op->base <= UD_R_EDI) R16_OUT("mov %s, %s\n", X862LLSTR(op->base), src);
    else if (op->base >= UD_R_AX && op->base <= UD_R_DI) R16_OUT("ins16 %s, %s, %s\n", X862LLSTR(op->base), X862LLSTR(op->base), src);
    else if (op->base >= UD_R_AL && op->base <= UD_R_BL) R16_OUT("ins8ll %s, %s, %s\n", X862LLSTR(op->base), X862LLSTR(op->base), src);
    else R16_OUT("ins8hl %s, %s, %s\n", X862LLSTR(op->base), X862LLSTR(op->base), src);
}

/* A shift or rotation whose flags the code after it reads and the 32-bit
 * cases do not compute (a count in CL; shld, shrd): x86_shift16 of the
 * runtime does it, flags and all (a count of 0 leaves them).  kind: the
 * operation (SR_SHIFT16_*) | the operand's bytes << 4 | the count << 8.
 * 0: not such an instruction, or no flag of it is needed. */
#define SR_SHIFT16_ROL  0
#define SR_SHIFT16_ROR  1
#define SR_SHIFT16_RCL  2
#define SR_SHIFT16_RCR  3
#define SR_SHIFT16_SHL  4
#define SR_SHIFT16_SHR  5
#define SR_SHIFT16_SAR  7
#define SR_SHIFT16_SHLD 8
#define SR_SHIFT16_SHRD 9

static int r16_shift(char *r16_out, uint_fast32_t flags_needed)
{
    const ud_operand_t *op0 = &(ud_obj.operand[0]);
    const ud_operand_t *op1 = &(ud_obj.operand[1]);
    const ud_operand_t *opc;
    unsigned int kind;

    switch (ud_obj.mnemonic)
    {
        case UD_Irol: kind = SR_SHIFT16_ROL; break;
        case UD_Iror: kind = SR_SHIFT16_ROR; break;
        case UD_Ircl: kind = SR_SHIFT16_RCL; break;
        case UD_Ircr: kind = SR_SHIFT16_RCR; break;
        case UD_Ishl: kind = SR_SHIFT16_SHL; break;
        case UD_Ishr: kind = SR_SHIFT16_SHR; break;
        case UD_Isar: kind = SR_SHIFT16_SAR; break;
        case UD_Ishld: kind = SR_SHIFT16_SHLD; break;
        case UD_Ishrd: kind = SR_SHIFT16_SHRD; break;
        default: return 0;
    }
    if (!(flags_needed & (FL_CARRY | FL_PARITY | FL_ZERO | FL_SIGN | FL_OVERFLOW))) return 0;
    opc = (kind >= SR_SHIFT16_SHLD) ? &(ud_obj.operand[2]) : op1;
    // the 32-bit cases compute the flags of a constant count of the simple shifts and rotations
    if (kind < SR_SHIFT16_SHLD && !(opc->type == UD_OP_REG && opc->base == UD_R_CL)) return 0;
    if (op0->size != 8 && op0->size != 16 && op0->size != 32) return 0;

    if (!r16_operand_load(r16_out, "tmp1", op0)) return 0;
    if (kind >= SR_SHIFT16_SHLD)
    {
        if (op1->type != UD_OP_REG || !r16_operand_load(r16_out, "tmp2", op1)) return 0;
    }
    else R16_OUT("mov tmp2, 0\n");
    kind |= (op0->size / 8) << 4;
    if (opc->type == UD_OP_REG && opc->base == UD_R_CL)
    {
        R16_OUT("and tmp4, ecx, 0xff\n");
        R16_OUT("shl tmp4, tmp4, 8\n");
        R16_OUT("or tmp4, tmp4, 0x%x\n", kind);
    }
    else if (opc->type == UD_OP_IMM)
    {
        R16_OUT("mov tmp4, 0x%x\n", kind | ((opc->lval.ubyte & 0xff) << 8));
    }
    else return 0;
    R16_OUT("call x86_shift16 $, tmp1, tmp2, tmp4\n");
    r16_operand_store(r16_out, "tmp0", op0);
    return 1;
}

/* Returns 1 when the instruction is translated into r16_out, 0 when the
 * 32-bit cases translate it, -1 on an error.  *plast is the
 * last_instruction of SR_disassemble_llasm_instruction. */
static int SR_llasm_real16(unsigned int Entry, uint_fast32_t cur_ofs, unsigned int decoded_length, char *r16_out, int *plast, uint_fast32_t flags_needed)
{
    uint_fast32_t linear = section[Entry].start + cur_ofs;
    uint_fast32_t next = linear + decoded_length;
    uint_fast32_t address;
    const ud_operand_t *op0 = &(ud_obj.operand[0]);
    const ud_operand_t *op1 = &(ud_obj.operand[1]);
    ud_operand_t low;
    // the operand size prefix: calls and returns push and pop dwords
    int o32 = (ud_obj.opr_mode == 32);
    char cLabel[64];

    switch (ud_obj.mnemonic)
    {
        case UD_Ipush:
            if (o32)
            {
                // a dword (66 50+r, 66 68, 66 6A, 66 FF /6, 66 0E...)
                if (op0->type == UD_OP_REG && op0->base == UD_R_ESP) R16_OUT("mov tmp1, esp\n");
                else if (!r16_read32(r16_out, "tmp1", op0)) return -1;
                r16_push_n(r16_out, "tmp1", 1);
                return 1;
            }
            if (op0->type == UD_OP_REG && op0->base == UD_R_SP)
            {
                // the 80286 pushes SP as it was before the push
                R16_OUT("mov tmp1, esp\n");
            }
            else if (!r16_read(r16_out, "tmp1", op0)) return -1;
            r16_push(r16_out, "tmp1");
            return 1;

        case UD_Ipop:
            if (o32)
            {
                // a dword (66 58+r, 66 8F /0, 66 1F...); a segment register gets its low word
                r16_pop32(r16_out, "tmp1");
                if (op0->type == UD_OP_REG && op0->base >= UD_R_EAX && op0->base <= UD_R_EDI)
                {
                    if (op0->base == UD_R_ESP) R16_OUT("and esp, tmp1, 0xffff\n");
                    else R16_OUT("mov %s, tmp1\n", X862LLSTR(op0->base));
                }
                else if (r16_is_segment(op0) && op0->base != UD_R_CS)
                {
                    r16_set_segment(r16_out, op0->base, "tmp1", 0);
                }
                else if (op0->type == UD_OP_MEM)
                {
                    r16_address(r16_out, "tmpadr", op0);
                    R16_OUT("store tmp1, tmpadr, 1\n");
                }
                else return -1;
                return 1;
            }
            r16_pop(r16_out, "tmp1");
            if (op0->type == UD_OP_REG && op0->base >= UD_R_AX && op0->base <= UD_R_DI)
            {
                if (op0->base == UD_R_SP) R16_OUT("mov esp, tmp1\n");
                else R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
            }
            else if (r16_is_segment(op0) && op0->base != UD_R_CS)
            {
                r16_set_segment(r16_out, op0->base, "tmp1", 1);
            }
            else if (op0->type == UD_OP_MEM)
            {
                r16_address(r16_out, "tmpadr", op0);
                R16_OUT("store16 tmp1, tmpadr, 1\n");
            }
            else return -1;
            return 1;

        case UD_Ipusha:
            R16_OUT("mov tmp2, esp\n");
            r16_push(r16_out, "eax"); r16_push(r16_out, "ecx"); r16_push(r16_out, "edx"); r16_push(r16_out, "ebx");
            r16_push(r16_out, "tmp2"); r16_push(r16_out, "ebp"); r16_push(r16_out, "esi"); r16_push(r16_out, "edi");
            return 1;

        case UD_Ipopa:
            r16_pop(r16_out, "tmp1"); R16_OUT("ins16 edi, edi, tmp1\n");
            r16_pop(r16_out, "tmp1"); R16_OUT("ins16 esi, esi, tmp1\n");
            r16_pop(r16_out, "tmp1"); R16_OUT("ins16 ebp, ebp, tmp1\n");
            r16_pop(r16_out, "tmp1");
            r16_pop(r16_out, "tmp1"); R16_OUT("ins16 ebx, ebx, tmp1\n");
            r16_pop(r16_out, "tmp1"); R16_OUT("ins16 edx, edx, tmp1\n");
            r16_pop(r16_out, "tmp1"); R16_OUT("ins16 ecx, ecx, tmp1\n");
            r16_pop(r16_out, "tmp1"); R16_OUT("ins16 eax, eax, tmp1\n");
            return 1;

        case UD_Ipushad:
            // the registers as dwords (66 60)
            R16_OUT("mov tmp2, esp\n");
            r16_push_n(r16_out, "eax", 1); r16_push_n(r16_out, "ecx", 1); r16_push_n(r16_out, "edx", 1); r16_push_n(r16_out, "ebx", 1);
            r16_push_n(r16_out, "tmp2", 1); r16_push_n(r16_out, "ebp", 1); r16_push_n(r16_out, "esi", 1); r16_push_n(r16_out, "edi", 1);
            return 1;

        case UD_Ipopad:
            r16_pop32(r16_out, "edi");
            r16_pop32(r16_out, "esi");
            r16_pop32(r16_out, "ebp");
            r16_pop32(r16_out, "tmp1");
            r16_pop32(r16_out, "ebx");
            r16_pop32(r16_out, "edx");
            r16_pop32(r16_out, "ecx");
            r16_pop32(r16_out, "eax");
            return 1;

        case UD_Ipushfw:
        case UD_Ipushfd:
            // the flags the CPU keeps; bit 1 is always set, IF as the program sees it;
            // pushfd (66 9C) as a dword with the upper word 0 (no AC or ID: a 386 without CPUID)
            R16_OUT("and tmp1, eflags, 0x0ed5\n");
            R16_OUT("or tmp1, tmp1, 0x0202\n");
            r16_push_n(r16_out, "tmp1", ud_obj.mnemonic == UD_Ipushfd);
            return 1;

        case UD_Ipopfw:
        case UD_Ipopfd:
            // popfd (66 9D): of the dword the low word
            r16_pop_n(r16_out, "tmp1", ud_obj.mnemonic == UD_Ipopfd);
            R16_OUT("and tmp1, tmp1, 0x0dd5\n");
            R16_OUT("and eflags, eflags, 0xfffff22a\n");
            R16_OUT("or eflags, eflags, tmp1\n");
            return 1;

        case UD_Ienter:
            {
                // o32 (66 C8): EBP is pushed as a dword and gets SP zero-extended.
                // A nesting level L (mod 32): L-1 frame pointers of the enclosing
                // frames (words or dwords from BP down, on the 16-bit stack) and
                // the new frame pointer are pushed too.
                unsigned int level = op1->lval.ubyte & 31, i;

                r16_push_n(r16_out, "ebp", o32);
                if (level > 0)
                {
                    R16_OUT("mov tmp2, esp\n");
                    if (level > 1) R16_OUT("and tmp3, ebp, 0xffff\n");
                    for (i = 1; i < level; i++)
                    {
                        R16_OUT("sub tmp3, tmp3, %d\n", o32 ? 4 : 2);
                        R16_OUT("and tmp3, tmp3, 0xffff\n");
                        R16_OUT("load tmpadr, x86_ss, 4\n");
                        R16_OUT("add tmpadr, tmpadr, tmp3\n");
                        R16_OUT("%s tmp1, tmpadr, 1\n", o32 ? "load" : "load16z");
                        r16_push_n(r16_out, "tmp1", o32);
                    }
                    r16_push_n(r16_out, "tmp2", o32);
                    R16_OUT(o32 ? "mov ebp, tmp2\n" : "ins16 ebp, ebp, tmp2\n");
                }
                else R16_OUT(o32 ? "mov ebp, esp\n" : "ins16 ebp, ebp, esp\n");
            }
            if (op0->lval.uword != 0)
            {
                R16_OUT("sub esp, esp, %u\n", (unsigned int)op0->lval.uword);
                R16_OUT("and esp, esp, 0xffff\n");
            }
            return 1;

        case UD_Ileave:
            R16_OUT("and esp, ebp, 0xffff\n");
            if (o32)
            {
                // 66 C9: EBP is popped as a dword
                r16_pop32(r16_out, "ebp");
                return 1;
            }
            r16_pop(r16_out, "tmp1");
            R16_OUT("ins16 ebp, ebp, tmp1\n");
            return 1;

        case UD_Icall:
            *plast = -1;
            if (op0->type == UD_OP_JIMM || op0->type == UD_OP_PTR)
            {
                if (op0->type == UD_OP_JIMM)
                {
                    address = SR_real16_near_target((uint_fast32_t) ud_obj.pc, SR_real16_rel(op0));
                }
                else
                {
                    address = SR_seg_base(op0->lval.ptr.seg) + op0->lval.ptr.off;
                    r16_push_cs(r16_out, o32);
                }
                r16_push_return(r16_out, next, o32);
                if (op0->type == UD_OP_PTR) r16_far_cs_const(r16_out, op0->lval.ptr.seg);
                SR_add_label(Entry, cur_ofs + decoded_length);
                if (action_macros) R16_OUT("ACTION_CALL\n");
                if (ne_mode && SR_ne_is_import(address))
                {
                    // an import (frontends/ne): the runtime's dispatcher serves it
                    R16_OUT("mov tmp4, 0x%x\n", (unsigned int)address);
                    r16_dispatch(r16_out, "tmp4");
                    return 1;
                }
                SR_get_label(cLabel, address);
                R16_OUT("tcall %s\n", cLabel);
                return 1;
            }
            // through a register or memory: the target first, the operand may use SP
            if (ud_obj.br_far)
            {
                if (op0->type != UD_OP_MEM) return -1;
                r16_address(r16_out, "tmp3", op0);
                R16_OUT("load16z tmp1, tmp3, 1\n");
                R16_OUT("add tmp3, tmp3, %d\n", o32 ? 4 : 2);
                R16_OUT("load16z tmp2, tmp3, 1\n");
                if (ne_mode || real_mode_unreal)
                {
                    // the pushes before CS changes (x86_segment16, x86_segment_unreal16 set it)
                    r16_push_cs(r16_out, o32);
                    r16_push_return(r16_out, next, o32);
                    r16_far_target(r16_out, "tmp2", "tmp1", "tmp4");
                }
                else
                {
                    R16_OUT("shl tmp2, tmp2, 4\n");
                    R16_OUT("add tmp4, tmp2, tmp1\n");
                    r16_push_cs(r16_out, o32);
                    r16_push_return(r16_out, next, o32);
                    R16_OUT("store tmp2, x86_cs, 4\n");
                }
            }
            else
            {
                if (!r16_read(r16_out, "tmp1", r16_low_word(op0, &low))) return -1;
                r16_code_address(r16_out, "tmp4", "tmp1");
                r16_push_return(r16_out, next, o32);
            }
            SR_add_label(Entry, cur_ofs + decoded_length);
            if (action_macros) R16_OUT("ACTION_CALL\n");
            r16_dispatch(r16_out, "tmp4");
            return 1;

        case UD_Ijmp:
            *plast = -1;
            if (op0->type == UD_OP_JIMM || op0->type == UD_OP_PTR)
            {
                int backward;

                if (op0->type == UD_OP_JIMM)
                {
                    int32_t rel = SR_real16_rel(op0);
                    address = SR_real16_near_target((uint_fast32_t) ud_obj.pc, rel);
                    backward = rel < 0;
                }
                else
                {
                    address = SR_seg_base(op0->lval.ptr.seg) + op0->lval.ptr.off;
                    backward = address <= linear;
                    r16_far_cs_const(r16_out, op0->lval.ptr.seg);
                }
                if (backward && action_macros) R16_OUT("ACTION_UNCONDITIONAL_JUMP\n");
                if (ne_mode && SR_ne_is_import(address))
                {
                    R16_OUT("mov tmp4, 0x%x\n", (unsigned int)address);
                    r16_dispatch(r16_out, "tmp4");
                    return 1;
                }
                SR_get_label(cLabel, address);
                R16_OUT("tcall %s\n", cLabel);
                return 1;
            }
            if (ud_obj.br_far)
            {
                if (op0->type != UD_OP_MEM) return -1;
                r16_address(r16_out, "tmp3", op0);
                R16_OUT("load16z tmp1, tmp3, 1\n");
                R16_OUT("add tmp3, tmp3, %d\n", o32 ? 4 : 2);
                R16_OUT("load16z tmp2, tmp3, 1\n");
                r16_far_target(r16_out, "tmp2", "tmp1", "tmp4");
            }
            else
            {
                if (!r16_read(r16_out, "tmp1", r16_low_word(op0, &low))) return -1;
                r16_code_address(r16_out, "tmp4", "tmp1");
            }
            if (action_macros) R16_OUT("ACTION_UNCONDITIONAL_JUMP\n");
            r16_dispatch(r16_out, "tmp4");
            return 1;

        case UD_Iret:
        case UD_Iretf:
        case UD_Iiretw:
        case UD_Iiretd:
            *plast = -1;
            r16_pop_n(r16_out, "tmp1", o32);
            if (ud_obj.mnemonic == UD_Iret)
            {
                r16_code_address(r16_out, "tmp4", "tmp1");
            }
            else
            {
                r16_pop_n(r16_out, "tmp2", o32);
                r16_far_target(r16_out, "tmp2", "tmp1", "tmp4");
            }
            if (ud_obj.mnemonic == UD_Iiretw || ud_obj.mnemonic == UD_Iiretd)
            {
                r16_pop_n(r16_out, "tmp1", o32);
                R16_OUT("and tmp1, tmp1, 0x0dd5\n");
                R16_OUT("and eflags, eflags, 0xfffff22a\n");
                R16_OUT("or eflags, eflags, tmp1\n");
            }
            else if (op0->type == UD_OP_IMM && op0->lval.uword != 0)
            {
                R16_OUT("add esp, esp, %u\n", (unsigned int)op0->lval.uword);
                R16_OUT("and esp, esp, 0xffff\n");
            }
            r16_dispatch(r16_out, "tmp4");
            return 1;

        case UD_Iloop:
        case UD_Iloope:
        case UD_Iloopne:
        case UD_Ijcxz:
        case UD_Ijecxz:
            // the counter: CX, or ECX with the address-size prefix (67 E2, jecxz 67 E3)
            address = SR_real16_near_target((uint_fast32_t) ud_obj.pc, op0->lval.sbyte);
            SR_get_label(cLabel, address);
            *plast = 1;
            if (ud_obj.mnemonic == UD_Ijcxz || ud_obj.mnemonic == UD_Ijecxz)
            {
                if (ud_obj.adr_mode == 32) R16_OUT("mov tmp1, ecx\n");
                else R16_OUT("and tmp1, ecx, 0xffff\n");
                R16_OUT("ctcallz tmp1, %s\n", cLabel);
                return 1;
            }
            if (ud_obj.adr_mode == 32)
            {
                R16_OUT("sub ecx, ecx, 1\n");
                R16_OUT("mov tmp1, ecx\n");
            }
            else
            {
                R16_OUT("sub tmp1, ecx, 1\n");
                R16_OUT("and tmp1, tmp1, 0xffff\n");
                R16_OUT("ins16 ecx, ecx, tmp1\n");
            }
            if (ud_obj.mnemonic == UD_Iloope)
            {
                R16_OUT("and tmp2, eflags, ZF\n");
                R16_OUT("cmovz tmp2, tmp2, 0, tmp1\n");
                R16_OUT("mov tmp1, tmp2\n");
            }
            else if (ud_obj.mnemonic == UD_Iloopne)
            {
                R16_OUT("and tmp2, eflags, ZF\n");
                R16_OUT("cmovz tmp2, tmp2, tmp1, 0\n");
                R16_OUT("mov tmp1, tmp2\n");
            }
            if (op0->lval.sbyte < 0 && action_macros) R16_OUT("ACTION_LOOP_BACKWARD\n");
            R16_OUT("ctcallnz tmp1, %s\n", cLabel);
            return 1;

        case UD_Idaa:
        case UD_Idas:
        case UD_Iaaa:
        case UD_Iaas:
            // the decimal adjustments: x86_bcd16 (0 daa, 1 das, 2 aaa, 3 aas)
            R16_OUT("call x86_bcd16 $, %u\n", (ud_obj.mnemonic == UD_Idaa) ? 0u : (ud_obj.mnemonic == UD_Idas) ? 1u : (ud_obj.mnemonic == UD_Iaaa) ? 2u : 3u);
            return 1;

        case UD_Iverr:
        case UD_Iverw:
            // an NE: whether the selector is one to read (write) through, in
            // ZF, from the runtime's descriptors (x86_verify16 $, selector,
            // 0 verr | 1 verw)
            if (!ne_mode) return 0;
            if (!r16_read(r16_out, "tmp1", op0)) return -1;
            R16_OUT("call x86_verify16 $, tmp1, %u\n", (ud_obj.mnemonic == UD_Iverw) ? 1u : 0u);
            return 1;

        case UD_Iint:
        case UD_Iint3:
            R16_OUT("call x86_int16 $, %u\n", (ud_obj.mnemonic == UD_Iint3) ? 3u : (unsigned int)op0->lval.ubyte);
            return 1;

        case UD_Imov:
            if (r16_is_segment(op0))
            {
                // mov sreg, r32 (66 8E): the segment register gets the low word of the register
                if (!r16_read(r16_out, "tmp1", r16_low_word(op1, &low))) return -1;
                r16_set_segment(r16_out, op0->base, "tmp1", 1);
                return 1;
            }
            if (!ne_mode && op0->type == UD_OP_REG && op1->type == UD_OP_REG && (op0->base == UD_R_CR0 || op1->base == UD_R_CR0))
            {
                // CR0 of the runtime (x86_cr0): PE of the way to the unreal mode
                if (op0->base == UD_R_CR0) R16_OUT("store %s, x86_cr0, 4\n", X862LLSTR(op1->base));
                else R16_OUT("load %s, x86_cr0, 4\n", X862LLSTR(op0->base));
                return 1;
            }
            if (r16_is_segment(op1))
            {
                r16_read(r16_out, "tmp1", op1);
                if (op0->type == UD_OP_REG && op0->base >= UD_R_EAX && op0->base <= UD_R_EDI)
                {
                    // mov r32, sreg (66 8C): zero-extended
                    R16_OUT("mov %s, tmp1\n", X862LLSTR(op0->base));
                }
                else if (op0->type == UD_OP_REG)
                {
                    R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
                }
                else if (op0->type == UD_OP_MEM)
                {
                    // a word, with the operand size prefix too
                    r16_address(r16_out, "tmpadr", op0);
                    R16_OUT("store16 tmp1, tmpadr, 1\n");
                }
                else return -1;
                return 1;
            }
            return 0;

        case UD_Ilds:
        case UD_Iles:
        case UD_Ilfs:
        case UD_Ilgs:
        case UD_Ilss:
            if (op0->type != UD_OP_REG || op1->type != UD_OP_MEM) return -1;
            if (op0->base >= UD_R_EAX && op0->base <= UD_R_EDI)
            {
                // 66 C5 etc.: a far pointer m16:32, the register gets the dword offset
                r16_address(r16_out, "tmp3", op1);
                R16_OUT("load tmp1, tmp3, 1\n");
                R16_OUT("add tmp3, tmp3, 4\n");
                R16_OUT("load16z tmp2, tmp3, 1\n");
                if (op0->base == UD_R_ESP) R16_OUT("and esp, tmp1, 0xffff\n");
                else R16_OUT("mov %s, tmp1\n", X862LLSTR(op0->base));
            }
            else
            {
                if (op0->base < UD_R_AX || op0->base > UD_R_DI) return -1;
                r16_address(r16_out, "tmp3", op1);
                R16_OUT("load16z tmp1, tmp3, 1\n");
                R16_OUT("add tmp3, tmp3, 2\n");
                R16_OUT("load16z tmp2, tmp3, 1\n");
                if (op0->base == UD_R_SP) R16_OUT("mov esp, tmp1\n");
                else R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
            }
            r16_set_segment(r16_out, (ud_obj.mnemonic == UD_Ilds) ? UD_R_DS : (ud_obj.mnemonic == UD_Iles) ? UD_R_ES :
                            (ud_obj.mnemonic == UD_Ilfs) ? UD_R_FS : (ud_obj.mnemonic == UD_Ilgs) ? UD_R_GS : UD_R_SS, "tmp2", 1);
            return 1;

        case UD_Ilgdt:
            // the GDT of the way to the unreal mode: x86_lgdt16 $, linear, o32 (a 32-bit base)
            if (ne_mode || op0->type != UD_OP_MEM) return 0;
            r16_address(r16_out, "tmp1", op0);
            R16_OUT("call x86_lgdt16 $, tmp1, %d\n", o32);
            return 1;

        case UD_Ismsw:
            // the low word of CR0
            if (ne_mode) return 0;
            R16_OUT("load tmp1, x86_cr0, 4\n");
            if (op0->type == UD_OP_REG && op0->base >= UD_R_EAX && op0->base <= UD_R_EDI) R16_OUT("mov %s, tmp1\n", X862LLSTR(op0->base));
            else if (op0->type == UD_OP_REG && op0->base >= UD_R_AX && op0->base <= UD_R_DI) R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
            else if (op0->type == UD_OP_MEM)
            {
                r16_address(r16_out, "tmpadr", op0);
                R16_OUT("store16 tmp1, tmpadr, 1\n");
            }
            else return -1;
            return 1;

        case UD_Ilmsw:
            // PE, MP, EM and TS of CR0; PE is not cleared
            if (ne_mode) return 0;
            if (!r16_read(r16_out, "tmp1", op0)) return -1;
            R16_OUT("and tmp1, tmp1, 0xf\n");
            R16_OUT("load tmp2, x86_cr0, 4\n");
            R16_OUT("and tmp2, tmp2, 0xfffffff1\n");
            R16_OUT("or tmp2, tmp2, tmp1\n");
            R16_OUT("store tmp2, x86_cr0, 4\n");
            return 1;

        case UD_Ilea:
            if (op0->type != UD_OP_REG || op1->type != UD_OP_MEM) return -1;
            r16_offset(r16_out, "tmp1", op1);
            // lea r32 (66 8D): the 16-bit offset zero-extended
            if (op0->base >= UD_R_EAX && op0->base <= UD_R_EDI) R16_OUT("mov %s, tmp1\n", X862LLSTR(op0->base));
            else R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
            return 1;

        case UD_Ixlatb:
            // [BX + AL], or [EBX + AL] with the address-size prefix
            R16_OUT("and tmp1, eax, 0xff\n");
            R16_OUT("add tmp1, tmp1, ebx\n");
            if (ud_obj.adr_mode != 32) R16_OUT("and tmp1, tmp1, 0xffff\n");
            R16_OUT("load tmpadr, %s, 4\n", r16_segvar((ud_obj.pfx_seg == UD_NONE) ? UD_R_DS : (enum ud_type) ud_obj.pfx_seg));
            R16_OUT("add tmpadr, tmpadr, tmp1\n");
            R16_OUT("load8z tmp1, tmpadr, 1\n");
            R16_OUT("ins8ll eax, eax, tmp1\n");
            return 1;

        case UD_Imovsb: case UD_Imovsw: case UD_Imovsd:
        case UD_Istosb: case UD_Istosw: case UD_Istosd:
        case UD_Ilodsb: case UD_Ilodsw: case UD_Ilodsd:
        case UD_Iscasb: case UD_Iscasw: case UD_Iscasd:
        case UD_Icmpsb: case UD_Icmpsw: case UD_Icmpsd:
        case UD_Iinsb:  case UD_Iinsw:  case UD_Iinsd:
        case UD_Ioutsb: case UD_Ioutsw: case UD_Ioutsd:
            {
                unsigned int kind, size, rep, seg;

                switch (ud_obj.mnemonic)
                {
                    case UD_Imovsb: case UD_Imovsw: case UD_Imovsd: kind = SR_STRING16_MOVS; break;
                    case UD_Istosb: case UD_Istosw: case UD_Istosd: kind = SR_STRING16_STOS; break;
                    case UD_Ilodsb: case UD_Ilodsw: case UD_Ilodsd: kind = SR_STRING16_LODS; break;
                    case UD_Iscasb: case UD_Iscasw: case UD_Iscasd: kind = SR_STRING16_SCAS; break;
                    case UD_Icmpsb: case UD_Icmpsw: case UD_Icmpsd: kind = SR_STRING16_CMPS; break;
                    case UD_Iinsb:  case UD_Iinsw:  case UD_Iinsd:  kind = SR_STRING16_INS; break;
                    default: kind = SR_STRING16_OUTS; break;
                }
                switch (ud_obj.mnemonic)
                {
                    case UD_Imovsw: case UD_Istosw: case UD_Ilodsw: case UD_Iscasw: case UD_Icmpsw: case UD_Iinsw: case UD_Ioutsw: size = 2; break;
                    case UD_Imovsd: case UD_Istosd: case UD_Ilodsd: case UD_Iscasd: case UD_Icmpsd: case UD_Iinsd: case UD_Ioutsd: size = 4; break;
                    default: size = 1; break;
                }
                rep = ud_obj.pfx_repne ? 2 : ((ud_obj.pfx_rep || ud_obj.pfx_repe) ? 1 : 0);
                // the segment of DS:SI (ES:DI cannot be overridden)
                switch (ud_obj.pfx_seg)
                {
                    case UD_R_ES: seg = 1; break;
                    case UD_R_CS: seg = 2; break;
                    case UD_R_SS: seg = 3; break;
                    case UD_R_FS: seg = 4; break;
                    case UD_R_GS: seg = 5; break;
                    default: seg = 0; break;
                }
                // bit 16: the address-size prefix (ESI, EDI, ECX)
                R16_OUT("call x86_string16 $, 0x%x\n", (unsigned int)(kind | (size << 4) | (rep << 8) | (seg << 12) | ((ud_obj.adr_mode == 32) ? 0x10000u : 0u)));
                return 1;
            }

        case UD_Irol: case UD_Iror: case UD_Ircl: case UD_Ircr:
        case UD_Ishl: case UD_Ishr: case UD_Isar:
        case UD_Ishld: case UD_Ishrd:
            return r16_shift(r16_out, flags_needed);

        case UD_Isalc:
            /* AL = CF ? 0xff : 0x00 (salc, opcode D6); CF is bit 0 of eflags */
            R16_OUT("and tmp1, eflags, CF\n");
            R16_OUT("sub tmp1, 0, tmp1\n");
            R16_OUT("ins8ll eax, eax, tmp1\n");
            return 1;

        case UD_Ibound:
            /* the bounds check (INT 5) is not made; it has no other effect */
            if (!SR_llasm_dry_run)
            {
                fprintf(stderr, "Warning: the bounds check of bound is left out - 0x%x\n", (unsigned int)(section[Entry].start + cur_ofs));
            }
            R16_OUT("; bound: not checked\n");
            return 1;

        default:
            return 0;
    }
}

#undef R16_OUT

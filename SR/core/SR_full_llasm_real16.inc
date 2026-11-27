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
 * 16-bit offset for a real-mode input.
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
        default: return "x86_ds";
    }
}

// push of the 32-bit llasm register (or constant) src (its low 16 bits);
// trashes tmpadr
static void r16_push(char *r16_out, const char *src)
{
    R16_OUT("sub esp, esp, 2\n");
    R16_OUT("and esp, esp, 0xffff\n");
    R16_OUT("load tmpadr, x86_ss, 4\n");
    R16_OUT("add tmpadr, tmpadr, esp\n");
    R16_OUT("store16 %s, tmpadr, 1\n", src);
}

// pop into the 32-bit llasm register dst (zero-extended); trashes tmpadr
static void r16_pop(char *r16_out, const char *dst)
{
    R16_OUT("load tmpadr, x86_ss, 4\n");
    R16_OUT("add tmpadr, tmpadr, esp\n");
    R16_OUT("load16z %s, tmpadr, 1\n", dst);
    R16_OUT("add esp, esp, 2\n");
    R16_OUT("and esp, esp, 0xffff\n");
}

// a jump to the code at the linear address in the register reg (not tmp0)
static void r16_dispatch(char *r16_out, const char *reg)
{
    R16_OUT("call x86_dispatch16 $, %s\n", reg);
    R16_OUT("tcall tmp0\n");
}

// the 16-bit offset of a memory operand into dst (not tmp5); trashes tmp5
static void r16_offset(char *r16_out, const char *dst, const ud_operand_t *op)
{
    int32_t disp;
    int first = 1;

    if (op->offset == 8) disp = op->lval.sbyte;
    else if (op->offset == 16) disp = op->lval.sword;
    else disp = 0;

    if (op->base != UD_NONE)
    {
        R16_OUT("mov tmp5, %s\n", X862LLSTR(op->base));
        first = 0;
    }
    if (op->index != UD_NONE)
    {
        if (first) R16_OUT("mov tmp5, %s\n", X862LLSTR(op->index));
        else R16_OUT("add tmp5, tmp5, %s\n", X862LLSTR(op->index));
        first = 0;
    }
    if (first) R16_OUT("mov tmp5, %i\n", disp & 0xffff);
    else if (disp != 0) R16_OUT("add tmp5, tmp5, %i\n", disp);
    R16_OUT("and %s, tmp5, 0xffff\n", dst);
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
    if (seg == UD_NONE) seg = (op->base == UD_R_BP) ? UD_R_SS : UD_R_DS;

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

// pushes the return offset of a call: the linear address next minus the base of CS
static void r16_push_return(char *r16_out, uint_fast32_t next)
{
    R16_OUT("load tmp5, x86_cs, 4\n");
    R16_OUT("mov tmp6, 0x%x\n", (unsigned int)next);
    R16_OUT("sub tmp6, tmp6, tmp5\n");
    R16_OUT("and tmp6, tmp6, 0xffff\n");
    r16_push(r16_out, "tmp6");
}

// pushes CS (a far call)
static void r16_push_cs(char *r16_out)
{
    R16_OUT("load tmp5, x86_cs, 4\n");
    R16_OUT("lshr tmp5, tmp5, 4\n");
    r16_push(r16_out, "tmp5");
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
        else if (op->base == UD_R_CS || op->base == UD_R_DS || op->base == UD_R_ES || op->base == UD_R_SS)
        {
            R16_OUT("load %s, %s, 4\n", dst, r16_segvar(op->base));
            R16_OUT("lshr %s, %s, 4\n", dst, dst);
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

// a segment register gets the 16-bit value in the llasm register src
static void r16_set_segment(char *r16_out, enum ud_type seg, const char *src)
{
    R16_OUT("and tmp5, %s, 0xffff\n", src);
    R16_OUT("shl tmp5, tmp5, 4\n");
    R16_OUT("store tmp5, %s, 4\n", r16_segvar(seg));
}

static int r16_is_segment(const ud_operand_t *op)
{
    return op->type == UD_OP_REG && (op->base == UD_R_ES || op->base == UD_R_CS || op->base == UD_R_SS || op->base == UD_R_DS);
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

/* Returns 1 when the instruction is translated into r16_out, 0 when the
 * 32-bit cases translate it, -1 on an error.  *plast is the
 * last_instruction of SR_disassemble_llasm_instruction. */
static int SR_llasm_real16(unsigned int Entry, uint_fast32_t cur_ofs, unsigned int decoded_length, char *r16_out, int *plast)
{
    uint_fast32_t linear = section[Entry].start + cur_ofs;
    uint_fast32_t next = linear + decoded_length;
    uint_fast32_t address;
    const ud_operand_t *op0 = &(ud_obj.operand[0]);
    const ud_operand_t *op1 = &(ud_obj.operand[1]);
    char cLabel[64];

    switch (ud_obj.mnemonic)
    {
        case UD_Ipush:
            if (op0->type == UD_OP_REG && op0->base == UD_R_SP)
            {
                // the 80286 pushes SP as it was before the push
                R16_OUT("mov tmp1, esp\n");
            }
            else if (!r16_read(r16_out, "tmp1", op0)) return -1;
            r16_push(r16_out, "tmp1");
            return 1;

        case UD_Ipop:
            r16_pop(r16_out, "tmp1");
            if (op0->type == UD_OP_REG && op0->base >= UD_R_AX && op0->base <= UD_R_DI)
            {
                if (op0->base == UD_R_SP) R16_OUT("mov esp, tmp1\n");
                else R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
            }
            else if (r16_is_segment(op0) && op0->base != UD_R_CS)
            {
                r16_set_segment(r16_out, op0->base, "tmp1");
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

        case UD_Ipushfw:
            // the flags the CPU keeps; bit 1 is always set, IF as the program sees it
            R16_OUT("and tmp1, eflags, 0x0ed5\n");
            R16_OUT("or tmp1, tmp1, 0x0202\n");
            r16_push(r16_out, "tmp1");
            return 1;

        case UD_Ipopfw:
            r16_pop(r16_out, "tmp1");
            R16_OUT("and tmp1, tmp1, 0x0dd5\n");
            R16_OUT("and eflags, eflags, 0xfffff22a\n");
            R16_OUT("or eflags, eflags, tmp1\n");
            return 1;

        case UD_Ienter:
            if (op1->lval.ubyte != 0) return -1;
            r16_push(r16_out, "ebp");
            R16_OUT("ins16 ebp, ebp, esp\n");
            if (op0->lval.uword != 0)
            {
                R16_OUT("sub esp, esp, %u\n", (unsigned int)op0->lval.uword);
                R16_OUT("and esp, esp, 0xffff\n");
            }
            return 1;

        case UD_Ileave:
            R16_OUT("and esp, ebp, 0xffff\n");
            r16_pop(r16_out, "tmp1");
            R16_OUT("ins16 ebp, ebp, tmp1\n");
            return 1;

        case UD_Icall:
            *plast = -1;
            if (op0->type == UD_OP_JIMM || op0->type == UD_OP_PTR)
            {
                if (op0->type == UD_OP_JIMM)
                {
                    address = (uint_fast32_t) ud_obj.pc + ((op0->size == 8) ? op0->lval.sbyte : op0->lval.sword);
                }
                else
                {
                    address = ((uint_fast32_t) op0->lval.ptr.seg << 4) + op0->lval.ptr.off;
                    r16_push_cs(r16_out);
                }
                r16_push_return(r16_out, next);
                if (op0->type == UD_OP_PTR)
                {
                    R16_OUT("mov tmp1, 0x%x\n", (unsigned int)op0->lval.ptr.seg << 4);
                    R16_OUT("store tmp1, x86_cs, 4\n");
                }
                SR_add_label(Entry, cur_ofs + decoded_length);
                if (action_macros) R16_OUT("ACTION_CALL\n");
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
                R16_OUT("add tmp3, tmp3, 2\n");
                R16_OUT("load16z tmp2, tmp3, 1\n");
                R16_OUT("shl tmp2, tmp2, 4\n");
                R16_OUT("add tmp4, tmp2, tmp1\n");
                r16_push_cs(r16_out);
            }
            else
            {
                if (!r16_read(r16_out, "tmp1", op0)) return -1;
                r16_code_address(r16_out, "tmp4", "tmp1");
            }
            r16_push_return(r16_out, next);
            if (ud_obj.br_far) R16_OUT("store tmp2, x86_cs, 4\n");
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
                    int32_t rel = (op0->size == 8) ? op0->lval.sbyte : op0->lval.sword;
                    address = (uint_fast32_t) ud_obj.pc + rel;
                    backward = rel < 0;
                }
                else
                {
                    address = ((uint_fast32_t) op0->lval.ptr.seg << 4) + op0->lval.ptr.off;
                    backward = address <= linear;
                    R16_OUT("mov tmp1, 0x%x\n", (unsigned int)op0->lval.ptr.seg << 4);
                    R16_OUT("store tmp1, x86_cs, 4\n");
                }
                if (backward && action_macros) R16_OUT("ACTION_UNCONDITIONAL_JUMP\n");
                SR_get_label(cLabel, address);
                R16_OUT("tcall %s\n", cLabel);
                return 1;
            }
            if (ud_obj.br_far)
            {
                if (op0->type != UD_OP_MEM) return -1;
                r16_address(r16_out, "tmp3", op0);
                R16_OUT("load16z tmp1, tmp3, 1\n");
                R16_OUT("add tmp3, tmp3, 2\n");
                R16_OUT("load16z tmp2, tmp3, 1\n");
                R16_OUT("shl tmp2, tmp2, 4\n");
                R16_OUT("add tmp4, tmp2, tmp1\n");
                R16_OUT("store tmp2, x86_cs, 4\n");
            }
            else
            {
                if (!r16_read(r16_out, "tmp1", op0)) return -1;
                r16_code_address(r16_out, "tmp4", "tmp1");
            }
            if (action_macros) R16_OUT("ACTION_UNCONDITIONAL_JUMP\n");
            r16_dispatch(r16_out, "tmp4");
            return 1;

        case UD_Iret:
        case UD_Iretf:
        case UD_Iiretw:
            *plast = -1;
            r16_pop(r16_out, "tmp1");
            if (ud_obj.mnemonic == UD_Iret)
            {
                r16_code_address(r16_out, "tmp4", "tmp1");
            }
            else
            {
                r16_pop(r16_out, "tmp2");
                R16_OUT("shl tmp2, tmp2, 4\n");
                R16_OUT("add tmp4, tmp2, tmp1\n");
                R16_OUT("store tmp2, x86_cs, 4\n");
            }
            if (ud_obj.mnemonic == UD_Iiretw)
            {
                r16_pop(r16_out, "tmp1");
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
            address = (uint_fast32_t) ud_obj.pc + op0->lval.sbyte;
            SR_get_label(cLabel, address);
            *plast = 1;
            if (ud_obj.mnemonic == UD_Ijcxz)
            {
                R16_OUT("and tmp1, ecx, 0xffff\n");
                R16_OUT("ctcallz tmp1, %s\n", cLabel);
                return 1;
            }
            R16_OUT("sub tmp1, ecx, 1\n");
            R16_OUT("and tmp1, tmp1, 0xffff\n");
            R16_OUT("ins16 ecx, ecx, tmp1\n");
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

        case UD_Iint:
        case UD_Iint3:
            R16_OUT("call x86_int16 $, %u\n", (ud_obj.mnemonic == UD_Iint3) ? 3u : (unsigned int)op0->lval.ubyte);
            return 1;

        case UD_Imov:
            if (r16_is_segment(op0))
            {
                if (!r16_read(r16_out, "tmp1", op1)) return -1;
                r16_set_segment(r16_out, op0->base, "tmp1");
                return 1;
            }
            if (r16_is_segment(op1))
            {
                r16_read(r16_out, "tmp1", op1);
                if (op0->type == UD_OP_REG)
                {
                    R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
                }
                else if (op0->type == UD_OP_MEM)
                {
                    r16_address(r16_out, "tmpadr", op0);
                    R16_OUT("store16 tmp1, tmpadr, 1\n");
                }
                else return -1;
                return 1;
            }
            return 0;

        case UD_Ilds:
        case UD_Iles:
            if (op0->type != UD_OP_REG || op1->type != UD_OP_MEM) return -1;
            r16_address(r16_out, "tmp3", op1);
            R16_OUT("load16z tmp1, tmp3, 1\n");
            R16_OUT("add tmp3, tmp3, 2\n");
            R16_OUT("load16z tmp2, tmp3, 1\n");
            R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
            r16_set_segment(r16_out, (ud_obj.mnemonic == UD_Ilds) ? UD_R_DS : UD_R_ES, "tmp2");
            return 1;

        case UD_Ilea:
            if (op0->type != UD_OP_REG || op1->type != UD_OP_MEM) return -1;
            r16_offset(r16_out, "tmp1", op1);
            R16_OUT("ins16 %s, %s, tmp1\n", X862LLSTR(op0->base), X862LLSTR(op0->base));
            return 1;

        case UD_Ixlatb:
            R16_OUT("and tmp1, eax, 0xff\n");
            R16_OUT("add tmp1, tmp1, ebx\n");
            R16_OUT("and tmp1, tmp1, 0xffff\n");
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
                    default: seg = 0; break;
                }
                R16_OUT("call x86_string16 $, 0x%x\n", (unsigned int)(kind | (size << 4) | (rep << 8) | (seg << 12)));
                return 1;
            }

        default:
            return 0;
    }
}

#undef R16_OUT

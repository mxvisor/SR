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

/* The first pass over 16-bit real-mode code (frontends/mz): what
 * SR_disassemble_offset_win32 does for 32-bit code.  It follows the flow from
 * an entry, gives every instruction its output (the text of the instruction,
 * a jump's target as a label), the bounds of the regions, and the entries of
 * the targets.  A target is a linear address (segment << 4 plus offset): the
 * pc of udis86 is the linear address of the instruction, and a near jump
 * stays in its segment.  A far call or jump names its segment, which becomes
 * a code segment (SR_real_mode_cs).  A jump through memory or a register, a
 * return and an iret end the flow: their targets are found at run time. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "SR_defs.h"
#include "SR_vars.h"

/* the CS the region being disassembled (or translated) is entered with: a
 * CS-qualified hint from section_cs_list (a far target's segment, propagated
 * to the near targets of the region), else the SR_real_mode_cs heuristic;
 * 0 until the first region sets it */
static uint_fast32_t real16_region_cs;

void SR_real16_set_region_cs(unsigned int Entry, uint_fast32_t offset)
{
    real16_region_cs = section_cs_list_Get(Entry, offset);
    if (!real16_region_cs) real16_region_cs = SR_real_mode_cs(section[Entry].start + offset);
}

/* the target of a near jump from pc (the address of the next instruction) by
 * rel.  A code segment holds offset 0 at its own base, and the offset wraps in
 * its 64 KiB: a program that keeps its code in more than one segment (the far
 * calls name the segment, real16_region_cs) reaches an offset that a flat
 * pc + rel would put in a different image offset.  An NE segment is the same,
 * its 64 KiB from the loader. */
// the displacement of a relative jump or call: rel8, rel16, or rel32 (the operand size prefix)
int32_t SR_real16_rel(const ud_operand_t *op)
{
    if (op->size == 8) return op->lval.sbyte;
    if (op->size == 32) return op->lval.sdword;
    return op->lval.sword;
}

uint_fast32_t SR_real16_near_target(uint_fast32_t pc, int32_t rel)
{
    uint_fast32_t base, target;

    if (!ne_mode && real16_region_cs)
    {
        base = SR_seg_base(real16_region_cs);
        return base + ((pc - base + rel) & 0xffff);
    }
    base = SR_seg_base(SR_real_mode_cs(pc - 1));
    if (!ne_mode)
    {
        // an MZ: the segment is the highest code segment known at or below the
        // instruction; a target in its 64 KiB is taken as it is, and when the
        // instruction is not in them, the segment is not known.  Nor does it wrap
        // when a lower code segment has both (segments overlap: a far call may
        // name a procedure's own segment, and a jump back leaves it)
        target = pc + rel;
        if (pc - 1 - base > 0xffff) return target;
        if (target >= base && target - base <= 0xffff) return target;
        if (SR_real_mode_one_code_segment(pc - 1, target)) return target;
    }
    target = base + ((pc - base + rel) & 0xffff);
    return target;
}

static uint_fast32_t real16_jump_target(void)
{
    const ud_operand_t *op = &(ud_obj.operand[0]);

    return SR_real16_near_target((uint_fast32_t) ud_obj.pc, SR_real16_rel(op));
}

static uint_fast32_t real16_far_target(void)
{
    const ud_operand_t *op = &(ud_obj.operand[0]);

    SR_real_mode_add_segment(op->lval.ptr.seg);
    return SR_seg_base(op->lval.ptr.seg) + op->lval.ptr.off;
}

/* Self-modifying code: the program writes its own instructions through
 * [cs:disp] (an immediate it patches before a loop, clc turned into stc).
 * The first pass keeps every such write; once the code segments are known,
 * SR_real16_smc_collect marks the bytes they write (the base is the CS of the
 * writer), and the translation reads those bytes from the guest's memory,
 * where the image is (SR_llasm_real16_smc). */
typedef struct {
    uint_fast32_t at;       // the linear address of the writing instruction
    uint_fast32_t disp;     // its 16-bit displacement
    unsigned int size;      // the bytes it writes
} real16_smc_write;

static real16_smc_write *smc_writes;
static unsigned int smc_writes_count, smc_writes_capacity;
static uint8_t *smc_bits;   // a bit per linear address below 1 MiB: written by the program

static void real16_smc_record(void)
{
    const ud_operand_t *op = &(ud_obj.operand[0]);
    unsigned int size;

    if (ud_obj.pfx_seg != UD_R_CS || op->type != UD_OP_MEM || op->base != UD_NONE || op->index != UD_NONE || op->offset != 16) return;

    switch (ud_obj.mnemonic)
    {
        case UD_Imov: case UD_Iadd: case UD_Isub: case UD_Iadc: case UD_Isbb:
        case UD_Iand: case UD_Ior: case UD_Ixor: case UD_Iinc: case UD_Idec:
        case UD_Inot: case UD_Ineg: case UD_Ixchg: case UD_Ishl: case UD_Ishr:
        case UD_Isar: case UD_Irol: case UD_Iror: case UD_Ircl: case UD_Ircr:
        case UD_Ipop:
            break;
        default:
            return;
    }

    size = op->size / 8;
    if (size == 0) size = ud_obj.operand[1].size / 8;
    if (size == 0) size = 2;

    if (smc_writes_count == smc_writes_capacity)
    {
        real16_smc_write *list;

        smc_writes_capacity = smc_writes_capacity ? 2 * smc_writes_capacity : 64;
        list = (real16_smc_write *) realloc(smc_writes, smc_writes_capacity * sizeof(real16_smc_write));
        if (list == NULL) return;
        smc_writes = list;
    }
    smc_writes[smc_writes_count].at = (uint_fast32_t) ud_obj.pc - SR_ud_len(&ud_obj);
    smc_writes[smc_writes_count].disp = op->lval.uword;
    smc_writes[smc_writes_count].size = size;
    smc_writes_count++;
}

static int real16_smc_bit(uint_fast32_t linear)
{
    return linear < 0x100000 && (smc_bits[linear >> 3] & (1u << (linear & 7)));
}

/* after the analysis: the bytes of the code the program writes, and the
 * instructions they belong to on stderr */
void SR_real16_smc_collect(void)
{
    unsigned int index, i, written;
    uint_fast32_t linear;
    output_data *output;
    char label[32];

    free(smc_bits);
    smc_bits = (uint8_t *) calloc(0x100000 / 8, 1);
    if (smc_bits == NULL) return;

    for (i = 0; i < smc_writes_count; i++)
    {
        const uint_fast32_t base = SR_seg_base(SR_real_mode_cs(smc_writes[i].at));
        unsigned int j;

        for (j = 0; j < smc_writes[i].size; j++)
        {
            linear = base + ((smc_writes[i].disp + j) & 0xffff);
            if (linear < 0x100000) smc_bits[linear >> 3] |= (uint8_t)(1u << (linear & 7));
        }
    }

    for (index = 0; index < num_sections; index++)
    {
        uint_fast32_t ofs;

        if (section[index].type != ST_CODE) continue;
        for (ofs = 0; ofs < section[index].size; ofs++)
        {
            linear = section[index].start + ofs;
            if (!real16_smc_bit(linear)) continue;
            output = section_output_list_FindEntryEqualOrLower(index, ofs);
            // output->len is the length of the instruction less one
            if (output == NULL || output->type != OT_INSTRUCTION || ofs > output->ofs + output->len) continue;
            written = 0;
            for (i = 0; i <= output->len && i < 32; i++)
            {
                if (real16_smc_bit(section[index].start + output->ofs + i)) written |= 1u << i;
            }
            SR_get_label(label, section[index].start + output->ofs);
            fprintf(stderr, "Self-modifying code: %s, bytes 0x%x written\n", label, written);
            ofs = output->ofs + output->len;
        }
    }
}

/* whether the program writes any of the length bytes at the linear address */
int SR_real16_smc_written(uint_fast32_t linear, unsigned int length)
{
    unsigned int i;

    if (smc_bits == NULL) return 0;
    for (i = 0; i < length; i++)
    {
        if (real16_smc_bit(linear + i)) return 1;
    }
    return 0;
}

static void real16_add(unsigned int Entry, uint_fast32_t from, uint_fast32_t address)
{
    if (address >= section[Entry].start && address <= section[Entry].start + section[Entry].size)
    {
        uint_fast32_t off = address - section[Entry].start;
        output_data *low;

        /* a target in the middle of an already decoded instruction (overlapping
         * code the linear disassembler cannot represent): not a separate entry */
        if (section_output_list_FindEntryEqual(Entry, off) == NULL)
        {
            low = section_output_list_FindEntryEqualOrLower(Entry, off);
            if (low != NULL && low->type == OT_INSTRUCTION && low->ofs < off &&
                off <= low->ofs + low->len)
                return;
        }

        if (real16_region_cs && !section_cs_list_Get(Entry, off))
            section_cs_list_Set(Entry, off, real16_region_cs);
    }
    if (getenv("SR_REAL16_TRACE") != NULL) fprintf(stderr, "real16: 0x%x -> 0x%x\n", (unsigned int)from, (unsigned int)address);
    SR_disassemble_add_address(Entry, address);
}

/* a far target: the CS it is entered with is the target's segment, not the
 * current region's (a CS-qualified hint for the region at the target) */
static void real16_add_cs(unsigned int Entry, uint_fast32_t from, uint_fast32_t address, uint_fast32_t cs)
{
    if (cs && address >= section[Entry].start &&
        address <= section[Entry].start + section[Entry].size)
    {
        section_cs_list_Set(Entry, address - section[Entry].start, cs);
    }
    real16_add(Entry, from, address);
}

static void real16_bound(unsigned int Entry, uint_fast32_t offset, int begin, int end)
{
    bound_data *bound = section_bound_list_Insert(Entry, offset);
    if (bound != NULL)
    {
        if (begin) bound->begin = 1;
        if (end) bound->end = 1;
    }
}

/* A switch of 16-bit code: jmp word [cs:reg + table], or jmp word [cs:reg]
 * after add reg, table (or call: a table of procedures): a table of near
 * targets in the code segment.  Its
 * length is N + 1 of a cmp reg, N in the five instructions before (cmp bx, N
 * / ja default / shl bx, 1 / jmp ...); without one, the entries up to the
 * first that is not code of the segment (at most 256).  The targets become
 * entries. */
static void real16_switch_table(unsigned int Entry, uint_fast32_t offset)
{
    const ud_operand_t *op = &(ud_obj.operand[0]);
    output_data *prev;
    uint_fast32_t cs, table, index, count = 0, at = offset, lowest;
    long base = -1;
    unsigned int value;
    int back, bounded = 0;

    if (op->type != UD_OP_MEM || ud_obj.pfx_seg != UD_R_CS || op->base == UD_NONE || op->index != UD_NONE) return;
    if (op->offset == 16) base = op->lval.uword;
    else if (op->offset == 8) base = (uint16_t)(int16_t) op->lval.sbyte;

    for (back = 0; back < 5; back++)
    {
        ud_t ud;

        prev = section_output_list_FindEntryLower(Entry, at);
        if (prev == NULL || prev->type != OT_INSTRUCTION || prev->str == NULL) break;
        at = prev->ofs;
        if (!bounded && sscanf(prev->str, "cmp %*[abcd]x, 0x%x", &value) == 1)
        {
            count = value + 1;
            bounded = 1;
        }
        if (base < 0)
        {
            SR_ud_init(&ud, 16);
            SR_ud_set_input(&ud, &(section[Entry].adr[at]), prev->len + 1, 0);
            if (SR_ud_decode(&ud) != 0 && ud.mnemonic == UD_Iadd && ud.operand[0].type == UD_OP_REG &&
                ud.operand[0].base == op->base && ud.operand[1].type == UD_OP_IMM)
            {
                base = ud.operand[1].lval.uword;
            }
        }
    }
    if (base < 0) return;
    if (!bounded) count = 256;
    if (count > 256) return;

    cs = real16_region_cs;
    table = SR_seg_base(cs) + (uint_fast32_t) base;
    lowest = 0xffffffffu;
    for (index = 0; index < count; index++)
    {
        uint_fast32_t entry = table + 2 * index - section[Entry].start;
        uint_fast32_t target;

        if (entry + 2 > section[Entry].size) break;
        target = SR_seg_base(cs) + (section[Entry].adr[entry] | (section[Entry].adr[entry + 1] << 8));
        if (!bounded)
        {
            // a table after its jump ends where the code it jumps to begins
            if (table > section[Entry].start + offset && table + 2 * index >= lowest) break;
            if (target < section[Entry].start || target >= section[Entry].start + section[Entry].size) break;
            if (SR_real_mode_cs(target) != cs || !SR_real_mode_looks_like_code(target - section[Entry].start, cs)) break;
            if (target > table && target < lowest) lowest = target;
        }
        real16_add(Entry, section[Entry].start + offset, target);
    }
}

/* A far pointer to code the code makes itself: mov [m], reg after reg got an
 * offset (mov reg, imm or lea reg, [imm]), or mov word [m], imm, then
 * mov [m + 2], cs.  The offset in CS becomes an entry (a callback, a default
 * handler, Borland's ExitProc). */
// the displacement of a 16-bit memory operand
static uint_fast32_t real16_disp(const ud_operand_t *op)
{
    if (op->offset == 8) return (uint16_t)(int16_t) op->lval.sbyte;
    if (op->offset == 16) return op->lval.uword;
    return 0;
}

// the operand is [m - 2] of the memory operand of mov [m], cs: the same
// address registers (in real mode none), the displacement 2 lower
static int real16_cs_pointer_low(const ud_operand_t *low, const ud_operand_t *op)
{
    if (low->type != UD_OP_MEM || low->base != op->base || low->index != op->index) return 0;
    if (!ne_mode && (low->base != UD_NONE || low->index != UD_NONE || low->offset != 16)) return 0;
    return real16_disp(low) == ((real16_disp(op) - 2) & 0xffff);
}

static void real16_cs_pointer(unsigned int Entry, uint_fast32_t offset)
{
    const ud_operand_t *op = &(ud_obj.operand[0]);
    uint_fast32_t at = offset, cs;
    enum ud_type reg = UD_NONE;
    int back;

    if (op->type != UD_OP_MEM || ud_obj.operand[1].type != UD_OP_REG || ud_obj.operand[1].base != UD_R_CS) return;
    // an NE: also [bx/bp/si/di + disp] (a record of Pascal's, as a text
    // file's functions)
    if (op->index != UD_NONE || (op->base != UD_NONE && !ne_mode) || (op->base == UD_NONE && op->offset != 16)) return;
    cs = real16_region_cs;

    for (back = 0; back < 4; back++)
    {
        output_data *prev = section_output_list_FindEntryLower(Entry, at);
        ud_t ud;

        if (prev == NULL || prev->type != OT_INSTRUCTION) return;
        at = prev->ofs;
        SR_ud_init(&ud, 16);
        SR_ud_set_input(&ud, &(section[Entry].adr[at]), prev->len + 1, 0);
        if (SR_ud_decode(&ud) == 0) return;

        if (reg == UD_NONE)
        {
            // mov [m], reg
            if (ud.mnemonic == UD_Imov && real16_cs_pointer_low(&ud.operand[0], op) &&
                ud.operand[1].type == UD_OP_REG && ud.operand[1].base >= UD_R_AX && ud.operand[1].base <= UD_R_DI)
            {
                reg = ud.operand[1].base;
            }
            // mov word [m], imm (an NE; in real mode this was never seen)
            else if (ne_mode && ud.mnemonic == UD_Imov && real16_cs_pointer_low(&ud.operand[0], op) &&
                     ud.operand[0].size == 16 && ud.operand[1].type == UD_OP_IMM)
            {
                real16_add(Entry, section[Entry].start + offset, SR_seg_base(cs) + ud.operand[1].lval.uword);
                return;
            }
            continue;
        }
        // reg = an offset
        if (ud.operand[0].type == UD_OP_REG && ud.operand[0].base == reg)
        {
            uint_fast32_t value;

            if (ud.mnemonic == UD_Imov && ud.operand[1].type == UD_OP_IMM) value = ud.operand[1].lval.uword;
            else if (ud.mnemonic == UD_Ilea && ud.operand[1].type == UD_OP_MEM && ud.operand[1].base == UD_NONE &&
                     ud.operand[1].index == UD_NONE) value = (ud.operand[1].offset == 16) ? ud.operand[1].lval.uword : (uint16_t)(int16_t) ud.operand[1].lval.sbyte;
            else return;
            real16_add(Entry, section[Entry].start + offset, SR_seg_base(cs) + value);
            return;
        }
    }
}

/* An interrupt handler the code installs: int 21h with AH = 25h (mov ax,
 * 25xxh or mov ah, 25h), DX an offset (mov dx, imm) and DS a segment (mov ds,
 * reg after mov reg, cs or mov reg, imm; push cs / pop ds), in the eight
 * instructions before.  DS:DX becomes an entry. */
/* An NE: a handler the code gives DPMI (int 31h: AX = 0203h an exception,
 * 0205h an interrupt), CX:DX with mov cx, cs and mov dx, imm in the eight
 * instructions before.  CS:DX becomes an entry. */
static void real16_dpmi_vector(unsigned int Entry, uint_fast32_t offset)
{
    uint_fast32_t at = offset, cs = real16_region_cs;
    long dx = -1;
    int cx_cs = 0, back;

    for (back = 0; back < 8 && (dx < 0 || !cx_cs); back++)
    {
        output_data *prev = section_output_list_FindEntryLower(Entry, at);
        ud_t ud;

        if (prev == NULL || prev->type != OT_INSTRUCTION) break;
        at = prev->ofs;
        SR_ud_init(&ud, 16);
        SR_ud_set_input(&ud, &(section[Entry].adr[at]), prev->len + 1, 0);
        if (SR_ud_decode(&ud) == 0) break;
        if (ud.mnemonic == UD_Icall || ud.mnemonic == UD_Iint || ud.mnemonic == UD_Iret || ud.mnemonic == UD_Iretf || ud.mnemonic == UD_Ijmp) break;
        if (ud.mnemonic != UD_Imov || ud.operand[0].type != UD_OP_REG) continue;
        if (ud.operand[0].base == UD_R_DX && dx < 0 && ud.operand[1].type == UD_OP_IMM) dx = ud.operand[1].lval.uword;
        else if (ud.operand[0].base == UD_R_CX && ud.operand[1].type == UD_OP_REG && ud.operand[1].base == UD_R_CS) cx_cs = 1;
    }
    if (dx < 0 || !cx_cs) return;
    real16_add(Entry, section[Entry].start + offset, SR_seg_base(cs) + (uint_fast32_t) dx);
}

static void real16_set_vector(unsigned int Entry, uint_fast32_t offset)
{
    uint_fast32_t at = offset, cs = real16_region_cs;
    long dx = -1, ds = -1;
    int ah25 = 0, back, ds_from = 0;   /* 1: mov ds, ax; 2: pop ds */
    enum ud_type ds_reg = UD_NONE;

    if (ne_mode && ud_obj.operand[0].lval.ubyte == 0x31)
    {
        real16_dpmi_vector(Entry, offset);
        return;
    }
    if (ud_obj.operand[0].lval.ubyte != 0x21) return;

    for (back = 0; back < 8 && (dx < 0 || ds < 0 || !ah25); back++)
    {
        output_data *prev = section_output_list_FindEntryLower(Entry, at);
        ud_t ud;

        if (prev == NULL || prev->type != OT_INSTRUCTION) break;
        at = prev->ofs;
        SR_ud_init(&ud, 16);
        SR_ud_set_input(&ud, &(section[Entry].adr[at]), prev->len + 1, 0);
        if (SR_ud_decode(&ud) == 0) break;
        if (ud.mnemonic == UD_Icall || ud.mnemonic == UD_Iint || ud.mnemonic == UD_Iret || ud.mnemonic == UD_Iretf || ud.mnemonic == UD_Ijmp) break;

        if (ud.mnemonic == UD_Imov && ud.operand[0].type == UD_OP_REG)
        {
            enum ud_type dst = ud.operand[0].base;
            if (dst == UD_R_DX && dx < 0 && ud.operand[1].type == UD_OP_IMM) dx = ud.operand[1].lval.uword;
            else if (dst == UD_R_AX && !ah25 && ud.operand[1].type == UD_OP_IMM && (ud.operand[1].lval.uword >> 8) == 0x25) ah25 = 1;
            else if (dst == UD_R_AH && ud.operand[1].type == UD_OP_IMM && ud.operand[1].lval.ubyte == 0x25) ah25 = 1;
            else if (dst == UD_R_DS && ds_from == 0 && ud.operand[1].type == UD_OP_REG) { ds_from = 1; ds_reg = ud.operand[1].base; }
            else if (ds_from == 1 && dst == ds_reg && ds < 0)
            {
                if (ud.operand[1].type == UD_OP_REG && ud.operand[1].base == UD_R_CS) ds = cs;
                else if (ud.operand[1].type == UD_OP_IMM) ds = ud.operand[1].lval.uword;
            }
        }
        else if (ud.mnemonic == UD_Ipop && ud.operand[0].type == UD_OP_REG && ud.operand[0].base == UD_R_DS && ds_from == 0) ds_from = 2;
        else if (ud.mnemonic == UD_Ipush && ds_from == 2 && ds < 0 && ud.operand[0].type == UD_OP_REG && ud.operand[0].base == UD_R_CS) ds = cs;
    }
    if (dx < 0 || ds < 0 || !ah25) return;
    real16_add(Entry, section[Entry].start + offset, SR_seg_base((uint_fast32_t) ds) + (uint_fast32_t) dx);
}

/* The GDT of lgdt [m] (the way to the unreal mode): the bases of its code
 * descriptors become the selectors' bases for the analysis (SR_seg_base) of a
 * far jump or call while PE is on, as real_mode_selector of SR.cfg, which
 * wins.  The segment of m is CS (an override) or DS (mov ds, reg after mov
 * reg, imm or mov reg, cs; push cs / pop ds); the base of the GDT is what the
 * code stores in [m + 2] before (mov [m + 2], e32 after shl e32, 4 of DS and
 * add e32, imm: DS * 16 + imm; or mov dword [m + 2], imm), else the one of
 * the image; in the sixteen instructions before.  A descriptor the code
 * builds at run time is not seen: its base in the image is taken only when
 * it is in the image, else real_mode_selector is still needed. */
static int real16_read_linear(uint_fast32_t linear, uint8_t *dst, unsigned int length)
{
    uint_fast32_t secnum, reladr;

    if (!SR_get_section_reladr(linear, &secnum, &reladr)) return 0;
    if (reladr + length > section[secnum].size) return 0;
    memcpy(dst, &(section[secnum].adr[reladr]), length);
    return 1;
}

static int real16_in_image(uint_fast32_t linear)
{
    uint_fast32_t secnum, reladr;

    return SR_get_section_reladr(linear, &secnum, &reladr) && reladr < section[secnum].size;
}

static void real16_gdt(unsigned int Entry, uint_fast32_t offset)
{
    const ud_operand_t *op = &(ud_obj.operand[0]);
    uint_fast32_t at = offset, cs = SR_real_mode_cs(section[Entry].start + offset);
    uint_fast32_t disp, gdt_base = 0, gdt_limit, index;
    long ds = -1, add = -1;
    int back, ds_from = 0, base_from = 0, shl = 0;  /* base_from 1: a register, 2: an immediate */
    enum ud_type ds_reg = UD_NONE, base_reg = UD_NONE;
    uint8_t pseudo[6];

    if (op->type != UD_OP_MEM || op->base != UD_NONE || op->index != UD_NONE || op->offset != 16) return;
    disp = op->lval.uword;
    if (ud_obj.pfx_seg == UD_R_CS) ds = cs;
    else if (ud_obj.pfx_seg != UD_NONE && ud_obj.pfx_seg != UD_R_DS) return;

    for (back = 0; back < 16; back++)
    {
        output_data *prev = section_output_list_FindEntryLower(Entry, at);
        ud_t ud;

        if (prev == NULL || prev->type != OT_INSTRUCTION) break;
        at = prev->ofs;
        SR_ud_init(&ud, 16);
        SR_ud_set_input(&ud, &(section[Entry].adr[at]), prev->len + 1, 0);
        if (SR_ud_decode(&ud) == 0) break;
        if (ud.mnemonic == UD_Icall || ud.mnemonic == UD_Iint || ud.mnemonic == UD_Iret || ud.mnemonic == UD_Iretf || ud.mnemonic == UD_Ijmp) break;

        // the base of the GDT stored in [m + 2]
        if (base_from == 0 && ud.mnemonic == UD_Imov && ud.operand[0].type == UD_OP_MEM && ud.operand[0].base == UD_NONE &&
            ud.operand[0].index == UD_NONE && ud.operand[0].offset == 16 && ud.operand[0].lval.uword == ((disp + 2) & 0xffff) &&
            ud.pfx_seg == ud_obj.pfx_seg)
        {
            if (ud.operand[1].type == UD_OP_REG && ud.operand[1].base >= UD_R_EAX && ud.operand[1].base <= UD_R_EDI)
            {
                base_from = 1;
                base_reg = ud.operand[1].base;
            }
            else if (ud.operand[1].type == UD_OP_IMM && ud.operand[0].size == 32)
            {
                base_from = 2;
                gdt_base = ud.operand[1].lval.udword;
            }
            else break;
            continue;
        }
        if (base_from == 1 && ud.operand[0].type == UD_OP_REG && ud.operand[0].base == base_reg)
        {
            if (ud.mnemonic == UD_Iadd && ud.operand[1].type == UD_OP_IMM && add < 0 && !shl) add = (long)(ud.operand[1].lval.udword & 0xffffffff);
            else if (ud.mnemonic == UD_Ishl && ud.operand[1].type == UD_OP_IMM && ud.operand[1].lval.ubyte == 4 && !shl) shl = 1;
            else if (!shl) base_from = -1;  /* something else: not DS * 16 + imm */
        }

        // DS
        if (ud.mnemonic == UD_Imov && ud.operand[0].type == UD_OP_REG)
        {
            enum ud_type dst = ud.operand[0].base;

            if (dst == UD_R_DS && ds_from == 0 && ds < 0 && ud.operand[1].type == UD_OP_REG) { ds_from = 1; ds_reg = ud.operand[1].base; }
            else if (ds_from == 1 && dst == ds_reg && ds < 0)
            {
                if (ud.operand[1].type == UD_OP_REG && ud.operand[1].base == UD_R_CS) ds = cs;
                else if (ud.operand[1].type == UD_OP_IMM) ds = ud.operand[1].lval.uword;
            }
        }
        else if (ud.mnemonic == UD_Ipop && ud.operand[0].type == UD_OP_REG && ud.operand[0].base == UD_R_DS && ds_from == 0 && ds < 0) ds_from = 2;
        else if (ud.mnemonic == UD_Ipush && ds_from == 2 && ds < 0 && ud.operand[0].type == UD_OP_REG && ud.operand[0].base == UD_R_CS) ds = cs;
    }
    if (ds < 0) return;

    if (!real16_read_linear(SR_seg_base((uint_fast32_t) ds) + disp, pseudo, 6)) return;
    gdt_limit = pseudo[0] | (pseudo[1] << 8);
    if (base_from == 1)
    {
        if (!shl || add < 0) return;
        gdt_base = (SR_seg_base((uint_fast32_t) ds) + (uint_fast32_t) add) & 0xffffffff;
    }
    else if (base_from == 0)
    {
        gdt_base = pseudo[2] | (pseudo[3] << 8) | ((uint_fast32_t) pseudo[4] << 16) | ((uint_fast32_t) pseudo[5] << 24);
    }
    else if (base_from != 2) return;
    // a 24-bit base, or a 32-bit one with o32 (66)
    if (ud_obj.opr_mode != 32) gdt_base &= 0xffffff;

    for (index = 8; index + 7 <= gdt_limit; index += 8)
    {
        uint8_t descriptor[8];
        uint_fast32_t base;
        unsigned int known;

        if (!real16_read_linear(gdt_base + index, descriptor, 8)) break;
        // present, a code segment
        if ((descriptor[5] & 0x98) != 0x98) continue;
        base = descriptor[2] | (descriptor[3] << 8) | ((uint_fast32_t) descriptor[4] << 16) | ((uint_fast32_t) descriptor[7] << 24);

        for (known = 0; known < real_mode_num_selectors && real_mode_selectors[known][0] != index; known++);
        if (known < real_mode_num_selectors) continue;
        if (!real16_in_image(base))
        {
            fprintf(stderr, "Warning: the GDT of lgdt at 0x%x: selector %04X has base 0x%x, outside the program: real_mode_selector is needed\n",
                    (unsigned int)(section[Entry].start + offset), (unsigned int)index, (unsigned int)base);
            continue;
        }
        if (real_mode_num_selectors == SR_MAX_REAL_MODE_SELECTORS) break;
        real_mode_selectors[real_mode_num_selectors][0] = index;
        real_mode_selectors[real_mode_num_selectors][1] = base;
        real_mode_num_selectors++;
        fprintf(stderr, "real16: the GDT of lgdt at 0x%x: selector %04X, base 0x%x\n",
                (unsigned int)(section[Entry].start + offset), (unsigned int)index, (unsigned int)base);
    }
}

int SR_disassemble_offset_real16(unsigned int Entry, uint_fast32_t offset)
{
    uint_fast32_t first_offset = offset;
    output_data *output;
    int finished, decoded_length, ret;
    uint_fast32_t address;
    char cLabel[32];
    char cResult[256];

    /* the CS this region is entered with: a hint recorded for the entry (a far
     * target's segment), else the heuristic (the nearest segment base) */
    SR_real16_set_region_cs(Entry, offset);

    SR_ud_set_input(&ud_obj, &(section[Entry].adr[offset]), section[Entry].size - offset, section[Entry].start + offset);

    finished = 0;

    while (!finished)
    {
        output = section_output_list_FindEntryEqual(Entry, offset);

        if (output == NULL)
        {
            // a jump into the middle of an already decoded instruction
            output_data *prev = section_output_list_FindEntryEqualOrLower(Entry, offset);
            if (prev != NULL && prev->type == OT_INSTRUCTION && prev->ofs + prev->len >= offset)
            {
                uint_fast32_t after = prev->ofs + prev->len + 1;

                output = section_output_list_Insert(Entry, offset);
                if (output != NULL)
                {
                    output->has_label = 1;
                    real16_bound(Entry, offset, 1, 0);
                    real16_bound(Entry, after, 1, 0);
                    prev = section_output_list_FindEntryEqual(Entry, after);
                    if (prev != NULL) prev->has_label = 1;
                }
            }
        }

        if (output == NULL)
        {
            /* a gap (the next byte was decoded as part of another entry's
             * instruction, or is data): the procedure ends here */
            break;
        }

        // an entry is a procedure the run time finds by its address (x86_dispatch16)
        if (offset == first_offset) output->has_label = 1;

        if (output->type > 0) break;

        decoded_length = SR_ud_decode(&ud_obj);
        if (decoded_length == 0) break;

        output = SR_disassemble_offset_init_output(Entry, offset, decoded_length);
        if (output == NULL) return 1;

        real16_smc_record();

        cResult[0] = 0;

        switch (ud_obj.mnemonic)
        {
            case UD_Icall:
                real16_bound(Entry, offset, 0, 1);

                if (ud_obj.operand[0].type == UD_OP_JIMM || ud_obj.operand[0].type == UD_OP_PTR)
                {
                    address = (ud_obj.operand[0].type == UD_OP_JIMM) ? real16_jump_target() : real16_far_target();
                    if (ne_mode && SR_ne_is_import(address))
                    {
                        // an import (frontends/ne): the runtime's
                        sprintf(cResult, "call far 0x%x", (unsigned int)address);
                        real16_bound(Entry, offset + decoded_length, 1, 0);
                        break;
                    }
                    if (ud_obj.operand[0].type == UD_OP_PTR)
                        real16_add_cs(Entry, section[Entry].start + offset, address, ud_obj.operand[0].lval.ptr.seg);
                    else
                        real16_add(Entry, section[Entry].start + offset, address);
                    SR_get_label(cLabel, address);
                    sprintf(cResult, "call %s%s", (ud_obj.operand[0].type == UD_OP_PTR) ? "far " : "", cLabel);
                }
                else if (!ud_obj.br_far)
                {
                    // a table of near procedures (call word [cs:reg + table])
                    real16_switch_table(Entry, offset);
                }

                real16_bound(Entry, offset + decoded_length, 1, 0);
                break;

            case UD_Ijo: case UD_Ijno: case UD_Ijb: case UD_Ijae: case UD_Ijz: case UD_Ijnz: case UD_Ijbe: case UD_Ija:
            case UD_Ijs: case UD_Ijns: case UD_Ijp: case UD_Ijnp: case UD_Ijl: case UD_Ijge: case UD_Ijle: case UD_Ijg:
            case UD_Ijcxz: case UD_Ijecxz:
            case UD_Iloop: case UD_Iloope: case UD_Iloopne:
                real16_bound(Entry, offset, 0, 1);
                real16_bound(Entry, offset + decoded_length, 1, 0);

                if (ud_obj.operand[0].type != UD_OP_JIMM)
                {
                    fprintf(stderr, "Error: conditional jump without a target - 0x%x\n", (unsigned int)(section[Entry].start + offset));
                    return -20;
                }
                address = real16_jump_target();
                real16_add(Entry, section[Entry].start + offset, address);
                ret = SR_disassemble_convert_cjump(cResult, (ud_obj.operand[0].size == 8) ? " short" : " near", address, NULL);
                if (ret) return ret;
                break;

            case UD_Ijmp:
                real16_bound(Entry, offset, 0, 1);

                if (ud_obj.operand[0].type == UD_OP_JIMM || ud_obj.operand[0].type == UD_OP_PTR)
                {
                    address = (ud_obj.operand[0].type == UD_OP_JIMM) ? real16_jump_target() : real16_far_target();
                    if (ne_mode && SR_ne_is_import(address))
                    {
                        sprintf(cResult, "jmp far 0x%x", (unsigned int)address);
                        finished = 1;
                        break;
                    }
                    if (ud_obj.operand[0].type == UD_OP_PTR)
                        real16_add_cs(Entry, section[Entry].start + offset, address, ud_obj.operand[0].lval.ptr.seg);
                    else
                        real16_add(Entry, section[Entry].start + offset, address);
                    SR_get_label(cLabel, address);
                    sprintf(cResult, "jmp %s%s", (ud_obj.operand[0].type == UD_OP_PTR) ? "far " : "", cLabel);
                }
                else if (!ud_obj.br_far)
                {
                    real16_switch_table(Entry, offset);
                }

                finished = 1;
                break;

            case UD_Iret:
            case UD_Iretf:
            case UD_Iiretw:
            case UD_Iiretd:
                real16_bound(Entry, offset, 0, 1);
                finished = 1;
                break;

            case UD_Iinvalid:
                /* not code (data reached by a bad flow): the procedure ends */
                section_output_list_Delete(Entry, offset);
                finished = 1;
                break;

            case UD_Imov:
                real16_cs_pointer(Entry, offset);
                break;

            case UD_Iint:
                real16_set_vector(Entry, offset);
                break;

            case UD_Ilgdt:
                if (!ne_mode) real16_gdt(Entry, offset);
                break;

            default:
                break;
        }

        output->str = strdup((cResult[0] != 0) ? cResult : SR_ud_text(&ud_obj));
        if (output->str == NULL) return 1;

        offset += decoded_length;
    }

    return 0;
}

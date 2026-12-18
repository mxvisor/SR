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

/* The loader of a real-mode MZ executable of DOS: 16-bit code, no extender
 * (frontends/le reads an LE behind a DOS stub, frontends/pe a PE).
 *
 * The image is loaded the way DOS loads it, at a fixed segment
 * (real_mode_load_segment, SR.cfg; the default 1020h is where the SDK's DOS
 * runtime has it: after its PSP at 1000h and the environment behind it), and its relocations are
 * applied here: every segment value of the code and the data is then the one
 * the program sees when it runs.  The whole image is one code section at its
 * linear address (segment << 4), with no fixups: the runtime loads the same
 * file at the same segment, so the data needs no labels; only the code is
 * translated, and an address the code jumps to through memory (a return
 * address, a far pointer) is found at run time by its linear address.
 *
 * The code segments, which a near call and a return need (the IP on the stack
 * is an offset in CS), are the segments of the entry and of the far calls and
 * jumps (core/SR_real16.c): the segment of an address is the highest of them
 * at or below it (SR_real_mode_cs).  The segment values of the relocations
 * are no guide: they are data segments too, and normalized far pointers. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "SR_defs.h"
#include "SR_vars.h"

static uint_fast32_t *segments;
static unsigned int num_segments, max_segments;
/* the relocations' sites, offsets in the image */
static uint_fast32_t *reloc_sites;
static unsigned int num_reloc_sites;

static unsigned int rd16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

/* the base of a segment value: segment << 4 in real mode (or the base
 * real_mode_selector of SR.cfg gives a selector), the base of the
 * selector for an NE (frontends/ne; 0xffffffff for a selector it has not) */
uint_fast32_t SR_seg_base(uint_fast32_t segment)
{
    unsigned int index;

    if (ne_mode) return SR_ne_selector_base(segment);
    // a selector of the unreal mode (real_mode_selector of SR.cfg)
    for (index = 0; index < real_mode_num_selectors; index++)
    {
        if (real_mode_selectors[index][0] == (segment & 0xffff)) return real_mode_selectors[index][1];
    }
    return (segment & 0xffff) << 4;
}

/* a code segment the far calls and jumps name; an NE has its code segments
 * from the loader, and a far call names an import as well */
int SR_real_mode_add_segment(uint_fast32_t segment)
{
    if (ne_mode) return 0;
    return SR_real_mode_add_code_segment(segment);
}

int SR_real_mode_add_code_segment(uint_fast32_t segment)
{
    unsigned int index, pos;

    segment &= 0xffff;
    for (pos = 0; pos < num_segments && segments[pos] < segment; pos++);
    if (pos < num_segments && segments[pos] == segment) return 0;

    if (num_segments == max_segments)
    {
        uint_fast32_t *bigger;

        max_segments = max_segments ? 2 * max_segments : 64;
        bigger = (uint_fast32_t *) realloc(segments, max_segments * sizeof(uint_fast32_t));
        if (bigger == NULL) return -1;
        segments = bigger;
    }

    for (index = num_segments; index > pos; index--) segments[index] = segments[index - 1];
    segments[pos] = segment;
    num_segments++;
    return 0;
}

uint_fast32_t SR_real_mode_cs(uint_fast32_t address)
{
    unsigned int index;

    for (index = num_segments; index != 0; index--)
    {
        if (SR_seg_base(segments[index - 1]) <= address) return segments[index - 1];
    }
    return real_mode_load_segment;
}

/* whether one code segment has both addresses in its 64 KiB: the segments of
 * a program overlap (a far call may name the segment of a single procedure in
 * the middle of a bigger one), and a near jump may stay in a lower segment that
 * holds the instruction too */
int SR_real_mode_one_code_segment(uint_fast32_t a, uint_fast32_t b)
{
    unsigned int index;
    uint_fast32_t base;

    for (index = 0; index <= num_segments; index++)
    {
        base = SR_seg_base((index < num_segments) ? segments[index] : real_mode_load_segment);
        if (a >= base && a - base <= 0xffff && b >= base && b - base <= 0xffff) return 1;
    }
    return 0;
}

// a real-mode MZ: the MZ signature, and nothing after the image that the LE
// loader would follow (another MZ or a BW header) or a new-format header (LE,
// LX, NE, PE at e_lfanew)
int SR_is_real_mode_file(const char *fname)
{
    FILE *f;
    uint8_t mz[0x40], sig[2];
    long image_end, lfanew;
    int ret;

    if (fname == NULL) return 0;
    f = fopen(fname, "rb");
    if (f == NULL) return 0;

    ret = 0;
    if ((fread(mz, 1, sizeof(mz), f) == sizeof(mz)) && (mz[0] == 'M') && (mz[1] == 'Z'))
    {
        ret = 1;

        image_end = (long)rd16(mz + 4) * 512 - ((rd16(mz + 2) != 0) ? (512 - (long)rd16(mz + 2)) : 0);
        if ((fseek(f, image_end, SEEK_SET) == 0) && (fread(sig, 1, 2, f) == 2))
        {
            if ((sig[0] == 'M' && sig[1] == 'Z') || (sig[0] == 'B' && sig[1] == 'W')) ret = 0;
        }

        if (ret && rd16(mz + 0x18) >= 0x40)
        {
            lfanew = mz[0x3c] | (mz[0x3d] << 8) | (mz[0x3e] << 16) | ((long)mz[0x3f] << 24);
            if ((lfanew != 0) && (fseek(f, lfanew, SEEK_SET) == 0) && (fread(sig, 1, 2, f) == 2))
            {
                if ((sig[0] == 'L' && (sig[1] == 'E' || sig[1] == 'X')) || (sig[0] == 'N' && sig[1] == 'E') || (sig[0] == 'P' && sig[1] == 'E')) ret = 0;
            }
        }
    }

    fclose(f);
    return ret;
}

int SR_LoadFile_MZ(const char *fname)
{
    FILE *f;
    long file_size;
    uint8_t *file;
    unsigned int header_size, num_relocs, reloc_offset, index;
    uint_fast32_t image_size, alloc_size;

    f = fopen(fname, "rb");
    if (f == NULL)
    {
        fprintf(stderr, "Error: Unable to load file: %s\n", fname);
        return -1;
    }
    fseek(f, 0, SEEK_END);
    file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    file = (file_size > 0x1c) ? (uint8_t *) malloc(file_size) : NULL;
    if (file == NULL || fread(file, 1, file_size, f) != (size_t)file_size)
    {
        fclose(f);
        free(file);
        fprintf(stderr, "Error: Unable to read file: %s\n", fname);
        return -1;
    }
    fclose(f);

    header_size = rd16(file + 8) * 16;
    image_size = (uint_fast32_t)rd16(file + 4) * 512 - ((rd16(file + 2) != 0) ? (512 - rd16(file + 2)) : 0) - header_size;
    num_relocs = rd16(file + 6);
    reloc_offset = rd16(file + 0x18);

    if (header_size + image_size > (uint_fast32_t)file_size || reloc_offset + 4 * num_relocs > (uint_fast32_t)file_size)
    {
        free(file);
        fprintf(stderr, "Error: Invalid MZ file\n");
        return -1;
    }

    // the image and room for the words a relocation at its end may touch
    alloc_size = image_size + 16;
    SR_CodeBase = (uint8_t *) calloc(1, alloc_size);
    if (SR_CodeBase == NULL)
    {
        free(file);
        fprintf(stderr, "Error: Not enough memory\n");
        return -1;
    }
    memcpy(SR_CodeBase, file + header_size, image_size);

    free(reloc_sites);
    reloc_sites = (uint_fast32_t *) malloc((num_relocs + 1) * sizeof(uint_fast32_t));
    num_reloc_sites = 0;
    if (reloc_sites == NULL)
    {
        free(file);
        fprintf(stderr, "Error: Not enough memory\n");
        return -1;
    }

    for (index = 0; index < num_relocs; index++)
    {
        uint_fast32_t site;
        unsigned int value;

        site = ((uint_fast32_t)rd16(file + reloc_offset + 4 * index + 2) << 4) + rd16(file + reloc_offset + 4 * index);
        if (site + 2 > image_size)
        {
            free(file);
            fprintf(stderr, "Error: relocation outside the image: 0x%x\n", (unsigned int)site);
            return -1;
        }
        reloc_sites[num_reloc_sites++] = site;
        value = (rd16(SR_CodeBase + site) + real_mode_load_segment) & 0xffff;
        SR_CodeBase[site] = value & 0xff;
        SR_CodeBase[site + 1] = value >> 8;
    }

    EIPObjectNum = 0;
    EIP = ((rd16(file + 0x16) + real_mode_load_segment) << 4) + rd16(file + 0x14);
    ESPObjectNum = 0;
    ESP = ((rd16(file + 0x0e) + real_mode_load_segment) << 4) + rd16(file + 0x10);
    if (SR_real_mode_add_segment(rd16(file + 0x16) + real_mode_load_segment)) { free(file); return -1; }

    fprintf(stderr, "\tReal mode: image 0x%x bytes at %04X:0000, CS:IP %04X:%04X, SS:SP %04X:%04X, %u relocations, %u segments\n",
            (unsigned int)image_size, (unsigned int)real_mode_load_segment,
            (unsigned int)((rd16(file + 0x16) + real_mode_load_segment) & 0xffff), rd16(file + 0x14),
            (unsigned int)((rd16(file + 0x0e) + real_mode_load_segment) & 0xffff), rd16(file + 0x10),
            num_relocs, num_segments);

    free(file);

    num_sections = 1;
    memset(&section[0], 0, sizeof(section[0]));
    section[0].adr = SR_CodeBase;
    section[0].size = image_size;
    section[0].size_in_file = image_size;
    section[0].start = real_mode_load_segment << 4;
    section[0].virtaddr = section[0].start;
    section[0].type = ST_CODE;
    strcpy(section[0].name, "cseg01");

    // EIP and ESP are offsets in the section
    EIP -= section[0].start;
    ESP -= section[0].start;

    return 0;
}

/* The far pointers of the image to code: a relocated segment word whose
 * value is a code segment (one a far call or jump named), with the offset
 * word before it, is the address of a procedure the program calls through
 * memory (Borland's table of start-up procedures, a table of handlers).  It
 * becomes an entry when it is in the image and in its segment (before the
 * next code segment), not inside an instruction
 * already decoded, and decodes as code: eight instructions, none invalid.
 * Returns the number of entries added. */
int SR_real_mode_far_pointer_entries(void)
{
    unsigned int index, count, added = 0;
    uint_fast32_t start = section[0].start, size = section[0].size;

    if (ne_mode) return SR_ne_far_pointer_entries();
    for (index = 0; index < num_reloc_sites; index++)
    {
        uint_fast32_t site = reloc_sites[index], segment, target, ofs;
        unsigned int pos;
        output_data *output;
        ud_t ud;

        if (site < 2) continue;
        segment = rd16(SR_CodeBase + site);
        for (pos = 0; pos < num_segments && segments[pos] != segment; pos++);
        if (pos == num_segments) continue;

        target = (segment << 4) + rd16(SR_CodeBase + site - 2);
        if (target < start || target >= start + size) continue;
        // in that segment: before the next code segment
        if (SR_real_mode_cs(target) != segment) continue;
        ofs = target - start;

        output = section_output_list_FindEntryEqual(0, ofs);
        if (output == NULL || output->type == OT_INSTRUCTION) continue;
        output = section_output_list_FindEntryEqualOrLower(0, ofs);
        if (output != NULL && output->type == OT_INSTRUCTION && output->ofs + output->len >= ofs) continue;

        SR_ud_init(&ud, 16);
        SR_ud_set_input(&ud, SR_CodeBase + ofs, size - ofs, 0);
        for (count = 0; count < 8; count++)
        {
            if (SR_ud_decode(&ud) == 0 || ud.mnemonic == UD_Iinvalid) break;
        }
        if (count < 8) continue;

        if (getenv("SR_REAL16_TRACE") != NULL) fprintf(stderr, "real16: far pointer at 0x%x -> %04X:%04X\n", (unsigned int)(start + site - 2), (unsigned int)segment, (unsigned int)(target - (segment << 4)));
        SR_disassemble_add_address(0, target);
        added++;
    }
    return added;
}

/* Whether the code from ofs looks like a procedure: it runs (in a straight
 * line, conditional jumps not taken) to a ret, retf, iret or jmp within 200
 * instructions, without an invalid one, a halt or a jump out of its segment,
 * before it meets code already decoded. */
int SR_real_mode_looks_like_code(uint_fast32_t ofs, uint_fast32_t segment)
{
    ud_t ud;
    unsigned int count;
    uint_fast32_t end = section[0].size, start = section[0].start;
    output_data *output;

    SR_ud_init(&ud, 16);
    SR_ud_set_input(&ud, SR_CodeBase + ofs, end - ofs, start + ofs);
    for (count = 0; count < 200; count++)
    {
        uint_fast32_t at = (uint_fast32_t) ud.pc - start;

        if (count != 0)
        {
            output = section_output_list_FindEntryEqual(0, at);
            if (output != NULL && output->type == OT_INSTRUCTION) return 1;
        }
        if (SR_ud_decode(&ud) == 0) return 0;
        switch (ud.mnemonic)
        {
            case UD_Iinvalid:
            case UD_Ihlt:
                return 0;
            case UD_Iret:
            case UD_Iretf:
            case UD_Iiretw:
                return 1;
            case UD_Ijmp:
                if (ud.operand[0].type == UD_OP_JIMM)
                {
                    uint_fast32_t target = (uint_fast32_t) ud.pc + ((ud.operand[0].size == 8) ? ud.operand[0].lval.sbyte : ud.operand[0].lval.sword);
                    return SR_real_mode_cs(target) == segment;
                }
                return 1;
            default:
                if (SR_real_mode_cs((uint_fast32_t) ud.pc) != segment) return 0;
                break;
        }
    }
    return 0;
}

/* The procedures no flow reaches and no far pointer names (called through a
 * near pointer, a pointer the code makes): in a code segment, before the end
 * of the last instruction decoded in it, a prologue of Borland's compiler,
 * push bp / mov bp, sp (55 8B EC or 55 89 E5) or enter n, 0 (C8 n n 00), not
 * inside an instruction, that looks like a procedure, and not one of
 * fixup_do_not_interpret_as_code.sci (data that only looks like it).  Returns
 * the number of entries added. */
int SR_real_mode_prologue_entries(void)
{
    unsigned int index, added = 0;
    uint_fast32_t start = section[0].start, size = section[0].size, ofs;

    for (index = 0; index < num_segments; index++)
    {
        uint_fast32_t first = SR_seg_base(segments[index]), last = 0;
        output_data *output;

        if (first < start) continue;
        first -= start;
        // the end of the last instruction decoded in this segment
        for (ofs = first; ofs < size && SR_real_mode_cs(start + ofs) == segments[index]; ofs++)
        {
            output = section_output_list_FindEntryEqual(0, ofs);
            if (output != NULL && output->type == OT_INSTRUCTION) last = ofs + output->len + 1;
        }

        for (ofs = first; ofs + 4 <= last; ofs++)
        {
            const uint8_t *code = SR_CodeBase + ofs;

            if (!((code[0] == 0x55 && ((code[1] == 0x8b && code[2] == 0xec) || (code[1] == 0x89 && code[2] == 0xe5))) ||
                  (code[0] == 0xc8 && code[3] == 0x00))) continue;
            if (section_nocode_list_CanFindEntryEqual(0, ofs)) continue;
            output = section_output_list_FindEntryEqual(0, ofs);
            if (output == NULL || output->type == OT_INSTRUCTION) continue;
            output = section_output_list_FindEntryEqualOrLower(0, ofs);
            if (output != NULL && output->type == OT_INSTRUCTION && output->ofs + output->len >= ofs) continue;
            if (!SR_real_mode_looks_like_code(ofs, segments[index])) continue;

            if (getenv("SR_REAL16_TRACE") != NULL) fprintf(stderr, "real16: prologue at %04X:%04X\n", (unsigned int)segments[index], (unsigned int)(start + ofs - SR_seg_base(segments[index])));
            SR_disassemble_add_address(0, start + ofs);
            added++;
        }
    }
    return added;
}

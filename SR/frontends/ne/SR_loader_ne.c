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

/* The loader of an NE executable for DOS: a 16-bit protected-mode program of
 * Borland's RTM (Borland Pascal 7, BC++ for DPMI16), which imports a KERNEL
 * of Windows 3.x that the extender emulates (frontends/mz reads a real-mode
 * MZ, frontends/le an LE, frontends/pe a PE).
 *
 * SR is the program's loader here: it places the segments, applies the
 * relocations and gives the runtime the result (seg_real16_ne.llinc), so the
 * runtime has no loader of its own and never reads the file.
 *   - Segment n (1-based) gets the LDT selector (2n << 3) | 7 and the linear
 *     base ne_load_base + (n - 1) * 0x10000 (ne_load_base of SR.cfg, default
 *     0x110000, above the real-mode megabyte and its HMA): each segment has
 *     64 KiB of its own, and the image of all of them is one code section.
 *     The next selector (+ __AHINCR) is an alias of it for data, as RTM has
 *     one: Borland's System writes its variables in a code segment, and Dos's
 *     Intr the number of its int, through CS + __AHINCR.
 *   - The absolute imports of KERNEL (__A000H, __0040H, ...) are selectors of
 *     their own, with the real-mode base of their name; __AHSHIFT is 3 and
 *     __AHINCR 8, as in Windows.
 *   - A module SR imports functions from (KERNEL, RTM) gets a selector whose
 *     base is outside the image (NE_THUNK_BASE + module * 0x10000), and an
 *     import is the far pointer to that selector and the ordinal: a far call
 *     there reaches the runtime's dispatcher, which serves the ordinal.
 *   - The selectors from NE_DYNAMIC_INDEX up are the runtime's
 *     (GlobalAlloc, AllocSelector).
 * The translated code of a segment register keeps the selector and the base
 * (core/SR_full_llasm_real16.inc); the analysis takes the base of a selector
 * from this table (SR_seg_base). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "SR_defs.h"
#include "SR_vars.h"

#define NE_THUNK_BASE 0xff000000u
#define NE_CONST_INDEX 0x40u
#define NE_THUNK_INDEX 0x60u
#define NE_DYNAMIC_INDEX 0x80u

#define NE_KIND_SEGMENT 0
#define NE_KIND_CONST 1
#define NE_KIND_THUNK 2
#define NE_KIND_ALIAS 3

// the LDT index of segment n (1-based); its alias is the next
#define NE_SEG(n) (2u * (unsigned int)(n))

#define NE_SEL(index) ((((uint_fast32_t)(index)) << 3) | 7)

typedef struct {
    uint_fast32_t selector, base, limit, init_size;
    unsigned int kind, data;    // kind: NE_KIND_*; data: a segment's flags (1: data), a thunk's module
    const char *name;
} ne_ldt_entry;

static ne_ldt_entry ne_ldt[NE_DYNAMIC_INDEX];
static unsigned int ne_num_segments, ne_autodata;
static char *ne_module_names[NE_DYNAMIC_INDEX - NE_THUNK_INDEX];
static unsigned int ne_num_modules;
static unsigned int ne_entry_cs, ne_entry_ip, ne_entry_ss, ne_entry_sp;

/* the code addresses of the relocations: (place, target), linear; a far
 * pointer, or a selector with the offset its record names */
static uint_fast32_t (*ne_far_pointers)[2];
static unsigned int ne_num_far_pointers, ne_max_far_pointers;

/* the absolute imports of KERNEL: ordinal, the base of the selector (or the
 * value, for __AHSHIFT and __AHINCR) */
static const struct { unsigned int ordinal; const char *name; uint_fast32_t base; int is_value; } ne_kernel_absolute[] = {
    { 113, "__AHSHIFT", 3, 1 },
    { 114, "__AHINCR", 8, 1 },
    { 173, "__ROMBIOS", 0xf0000, 0 },
    { 174, "__A000H", 0xa0000, 0 },
    { 179, "__D000H", 0xd0000, 0 },
    { 181, "__B000H", 0xb0000, 0 },
    { 182, "__B800H", 0xb8000, 0 },
    { 183, "__0000H", 0x00000, 0 },
    { 190, "__E000H", 0xe0000, 0 },
    { 193, "__0040H", 0x00400, 0 },
    { 194, "__F000H", 0xf0000, 0 },
    { 195, "__C000H", 0xc0000, 0 },
};

static unsigned int rd16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static uint_fast32_t rd32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | ((uint_fast32_t)p[2] << 16) | ((uint_fast32_t)p[3] << 24);
}

static void wr16(uint8_t *p, unsigned int value)
{
    p[0] = value & 0xff;
    p[1] = (value >> 8) & 0xff;
}

// an NE executable: the MZ signature and "NE" where e_lfanew points
int SR_is_ne_file(const char *fname)
{
    FILE *f;
    uint8_t mz[0x40], sig[2];
    long lfanew;
    int ret = 0;

    if (fname == NULL) return 0;
    f = fopen(fname, "rb");
    if (f == NULL) return 0;
    if ((fread(mz, 1, sizeof(mz), f) == sizeof(mz)) && (mz[0] == 'M') && (mz[1] == 'Z'))
    {
        lfanew = (long) rd32(mz + 0x3c);
        if ((lfanew != 0) && (fseek(f, lfanew, SEEK_SET) == 0) && (fread(sig, 1, 2, f) == 2))
        {
            ret = (sig[0] == 'N') && (sig[1] == 'E');
        }
    }
    fclose(f);
    return ret;
}

uint_fast32_t SR_ne_selector_base(uint_fast32_t selector)
{
    unsigned int index = (selector & 0xffff) >> 3;

    if (index == 0 || index >= NE_DYNAMIC_INDEX || ne_ldt[index].selector == 0) return 0xffffffffu;
    return ne_ldt[index].base;
}

// whether the linear address is in the thunk of an imported module
int SR_ne_is_import(uint_fast32_t linear)
{
    return linear >= NE_THUNK_BASE;
}

static uint_fast32_t ne_const_selector(uint_fast32_t base, const char *name)
{
    unsigned int index;

    for (index = NE_CONST_INDEX; index < NE_THUNK_INDEX; index++)
    {
        if (ne_ldt[index].selector != 0 && ne_ldt[index].base == base) return ne_ldt[index].selector;
        if (ne_ldt[index].selector == 0)
        {
            ne_ldt[index].selector = NE_SEL(index);
            ne_ldt[index].base = base;
            ne_ldt[index].limit = 0xffff;
            ne_ldt[index].kind = NE_KIND_CONST;
            ne_ldt[index].name = name;
            return ne_ldt[index].selector;
        }
    }
    return 0;
}

static uint_fast32_t ne_thunk_selector(const char *module)
{
    unsigned int index;

    for (index = 0; index < ne_num_modules; index++)
    {
        if (strcmp(ne_module_names[index], module) == 0) return ne_ldt[NE_THUNK_INDEX + index].selector;
    }
    if (ne_num_modules == NE_DYNAMIC_INDEX - NE_THUNK_INDEX) return 0;
    index = ne_num_modules++;
    ne_module_names[index] = strdup(module);
    ne_ldt[NE_THUNK_INDEX + index].selector = NE_SEL(NE_THUNK_INDEX + index);
    ne_ldt[NE_THUNK_INDEX + index].base = NE_THUNK_BASE + index * 0x10000u;
    ne_ldt[NE_THUNK_INDEX + index].limit = 0xffff;
    ne_ldt[NE_THUNK_INDEX + index].kind = NE_KIND_THUNK;
    ne_ldt[NE_THUNK_INDEX + index].data = index;
    ne_ldt[NE_THUNK_INDEX + index].name = ne_module_names[index];
    return ne_ldt[NE_THUNK_INDEX + index].selector;
}

static int ne_add_far_pointer(uint_fast32_t place, uint_fast32_t target)
{
    if (ne_num_far_pointers == ne_max_far_pointers)
    {
        uint_fast32_t (*bigger)[2];

        ne_max_far_pointers = ne_max_far_pointers ? 2 * ne_max_far_pointers : 256;
        bigger = (uint_fast32_t (*)[2]) realloc(ne_far_pointers, ne_max_far_pointers * sizeof(ne_far_pointers[0]));
        if (bigger == NULL) return -1;
        ne_far_pointers = bigger;
    }
    ne_far_pointers[ne_num_far_pointers][0] = place;
    ne_far_pointers[ne_num_far_pointers][1] = target;
    ne_num_far_pointers++;
    return 0;
}

/* the target of an import as a selector and an offset: an absolute import of
 * KERNEL is a selector (or a value in the offset), any other a far pointer to
 * the thunk of its module */
static int ne_import_target(const char *module, unsigned int ordinal, unsigned int *sel, unsigned int *ofs)
{
    unsigned int index;

    if (strcmp(module, "KERNEL") == 0)
    {
        for (index = 0; index < sizeof(ne_kernel_absolute) / sizeof(ne_kernel_absolute[0]); index++)
        {
            if (ne_kernel_absolute[index].ordinal != ordinal) continue;
            if (ne_kernel_absolute[index].is_value)
            {
                *sel = 0;
                *ofs = (unsigned int) ne_kernel_absolute[index].base;
            }
            else
            {
                *sel = (unsigned int) ne_const_selector(ne_kernel_absolute[index].base, ne_kernel_absolute[index].name);
                *ofs = *sel;
            }
            return 1;
        }
    }
    *sel = (unsigned int) ne_thunk_selector(module);
    *ofs = ordinal;
    return 0;
}

int SR_LoadFile_NE(const char *fname)
{
    FILE *f;
    long file_size;
    uint8_t *file, *ne;
    unsigned int nseg, nmod, align, index, k, total_relocs = 0, imports = 0;
    uint_fast32_t segtab, modref, impname, enttab, entlen, lfanew;
    char modname[NE_DYNAMIC_INDEX - NE_THUNK_INDEX + 16][64];

    f = fopen(fname, "rb");
    if (f == NULL)
    {
        fprintf(stderr, "Error: Unable to load file: %s\n", fname);
        return -1;
    }
    fseek(f, 0, SEEK_END);
    file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    file = (file_size > 0x40) ? (uint8_t *) malloc(file_size) : NULL;
    if (file == NULL || fread(file, 1, file_size, f) != (size_t)file_size)
    {
        fclose(f);
        free(file);
        fprintf(stderr, "Error: Unable to read file: %s\n", fname);
        return -1;
    }
    fclose(f);

#define NE_FAIL(...) do { fprintf(stderr, __VA_ARGS__); free(file); return -1; } while (0)

    lfanew = rd32(file + 0x3c);
    if (lfanew + 0x40 > (uint_fast32_t)file_size) NE_FAIL("Error: Invalid NE file\n");
    ne = file + lfanew;
    nseg = rd16(ne + 0x1c);
    nmod = rd16(ne + 0x1e);
    segtab = lfanew + rd16(ne + 0x22);
    modref = lfanew + rd16(ne + 0x28);
    impname = lfanew + rd16(ne + 0x2a);
    enttab = lfanew + rd16(ne + 0x04);
    entlen = rd16(ne + 0x06);
    align = rd16(ne + 0x32) ? rd16(ne + 0x32) : 9;
    ne_autodata = rd16(ne + 0x0e);
    ne_entry_ip = rd16(ne + 0x14);
    ne_entry_cs = rd16(ne + 0x16);
    ne_entry_sp = rd16(ne + 0x18);
    ne_entry_ss = rd16(ne + 0x1a);

    if (nseg == 0 || NE_SEG(nseg) + 1 >= NE_CONST_INDEX || nmod > NE_DYNAMIC_INDEX - NE_THUNK_INDEX ||
        segtab + 8 * nseg > (uint_fast32_t)file_size || modref + 2 * nmod > (uint_fast32_t)file_size ||
        ne_entry_cs == 0 || ne_entry_cs > nseg || ne_entry_ss == 0 || ne_entry_ss > nseg)
    {
        NE_FAIL("Error: Invalid NE file (%u segments, %u modules)\n", nseg, nmod);
    }
    for (index = 0; index < nmod; index++)
    {
        uint_fast32_t name = impname + rd16(file + modref + 2 * index);
        unsigned int length = (name < (uint_fast32_t)file_size) ? file[name] : 0;

        if (length == 0 || length >= sizeof(modname[0]) || name + 1 + length > (uint_fast32_t)file_size) NE_FAIL("Error: Invalid NE module name\n");
        memcpy(modname[index], file + name + 1, length);
        modname[index][length] = 0;
    }

    memset(ne_ldt, 0, sizeof(ne_ldt));
    ne_num_segments = nseg;
    ne_num_modules = 0;
    ne_num_far_pointers = 0;

    SR_CodeBase = (uint8_t *) calloc(nseg, 0x10000);
    if (SR_CodeBase == NULL) NE_FAIL("Error: Not enough memory\n");

    for (index = 1; index <= nseg; index++)
    {
        const uint8_t *entry = file + segtab + 8 * (index - 1);
        uint_fast32_t start = (uint_fast32_t) rd16(entry) << align;
        uint_fast32_t length = rd16(entry + 2), minalloc = rd16(entry + 6);

        if (length == 0 && start != 0) length = 0x10000;
        if (minalloc == 0) minalloc = 0x10000;
        if (start + length > (uint_fast32_t)file_size) NE_FAIL("Error: NE segment %u outside the file\n", index);
        memcpy(SR_CodeBase + (index - 1) * 0x10000u, file + start, length);

        ne_ldt[NE_SEG(index)].selector = NE_SEL(NE_SEG(index));
        ne_ldt[NE_SEG(index)].base = ne_load_base + (index - 1) * 0x10000u;
        ne_ldt[NE_SEG(index)].limit = ((minalloc > length) ? minalloc : length) - 1;
        ne_ldt[NE_SEG(index)].init_size = length;
        ne_ldt[NE_SEG(index)].kind = NE_KIND_SEGMENT;
        ne_ldt[NE_SEG(index)].data = rd16(entry + 4);
        ne_ldt[NE_SEG(index)].name = NULL;
        ne_ldt[NE_SEG(index) + 1] = ne_ldt[NE_SEG(index)];
        ne_ldt[NE_SEG(index) + 1].selector = NE_SEL(NE_SEG(index) + 1);
        ne_ldt[NE_SEG(index) + 1].init_size = 0;
        ne_ldt[NE_SEG(index) + 1].kind = NE_KIND_ALIAS;
    }

    // the relocations, after the bytes of each segment that has them (flag 0x100)
    for (index = 1; index <= nseg; index++)
    {
        const uint8_t *entry = file + segtab + 8 * (index - 1);
        uint_fast32_t start = (uint_fast32_t) rd16(entry) << align, length = ne_ldt[NE_SEG(index)].init_size;
        uint8_t *image = SR_CodeBase + (index - 1) * 0x10000u;
        unsigned int count, r;

        if (!(rd16(entry + 4) & 0x100) || start == 0) continue;
        if (start + length + 2 > (uint_fast32_t)file_size) NE_FAIL("Error: NE relocations of segment %u outside the file\n", index);
        count = rd16(file + start + length);
        if (start + length + 2 + 8 * count > (uint_fast32_t)file_size) NE_FAIL("Error: NE relocations of segment %u outside the file\n", index);

        for (r = 0; r < count; r++)
        {
            const uint8_t *rec = file + start + length + 2 + 8 * r;
            unsigned int atype = rec[0], rtype = rec[1] & 3, additive = rec[1] & 4, place = rd16(rec + 2);
            unsigned int sel = 0, ofs = 0, is_value = 0, steps = 0;

            switch (rtype)
            {
                case 0:     // internal
                    if (rec[4] == 0xff)
                    {
                        // a movable segment's entry: by its ordinal in the entry table
                        unsigned int ordinal = rd16(rec + 6), current = 1, found = 0;
                        uint_fast32_t p = enttab, end = enttab + entlen;

                        while (p + 2 <= end && !found)
                        {
                            unsigned int n = file[p], kind = file[p + 1];
                            p += 2;
                            if (n == 0) break;
                            if (kind == 0) { current += n; continue; }
                            for (k = 0; k < n; k++, current++)
                            {
                                if (current == ordinal)
                                {
                                    sel = (kind == 0xff) ? file[p + 3] : kind;
                                    ofs = (kind == 0xff) ? rd16(file + p + 4) : rd16(file + p + 1);
                                    found = 1;
                                    break;
                                }
                                p += (kind == 0xff) ? 6 : 3;
                            }
                        }
                        if (!found || sel == 0 || sel > nseg) NE_FAIL("Error: NE relocation to entry %u not found\n", ordinal);
                    }
                    else
                    {
                        sel = rec[4];
                        ofs = rd16(rec + 6);
                        if (sel == 0 || sel > nseg) NE_FAIL("Error: NE relocation to segment %u\n", sel);
                    }
                    sel = (unsigned int) NE_SEL(NE_SEG(sel));
                    break;
                case 1:     // import by ordinal
                    if (rd16(rec + 4) == 0 || rd16(rec + 4) > nmod) NE_FAIL("Error: NE import from module %u\n", rd16(rec + 4));
                    is_value = ne_import_target(modname[rd16(rec + 4) - 1], rd16(rec + 6), &sel, &ofs);
                    if (sel == 0 && !is_value) NE_FAIL("Error: NE: too many imported modules\n");
                    imports++;
                    break;
                default:
                    NE_FAIL("Error: NE relocation type %u (an import by name or an OS fixup) in segment %u is not supported\n", rec[1], index);
            }

            // the places: one for an additive record, else a chain through the words at them, ended by 0xffff
            for (;;)
            {
                unsigned int next = (place + 1 < length) ? rd16(image + place) : 0xffff;

                if (place + ((atype == 3) ? 4 : (atype == 0) ? 1 : 2) > length) NE_FAIL("Error: NE relocation outside segment %u: 0x%x\n", index, place);
                switch (atype)
                {
                    case 0:     // the low byte of the offset
                        image[place] = (uint8_t)((additive ? image[place] : 0) + ofs);
                        break;
                    case 2:     // a selector
                        if (is_value) NE_FAIL("Error: NE: the value import used as a selector in segment %u\n", index);
                        wr16(image + place, sel);
                        // its record names the offset too: mov ax, offset p / mov dx, seg p (a procedure pointer)
                        if (rtype == 0 && ne_add_far_pointer(ne_ldt[NE_SEG(index)].base + place, SR_ne_selector_base(sel) + ofs)) NE_FAIL("Error: Not enough memory\n");
                        break;
                    case 3:     // a far pointer
                        if (is_value) NE_FAIL("Error: NE: the value import used as a far pointer in segment %u\n", index);
                        wr16(image + place, (additive ? rd16(image + place) : 0) + ofs);
                        wr16(image + place + 2, sel);
                        if (rtype == 0 && ne_add_far_pointer(ne_ldt[NE_SEG(index)].base + place, SR_ne_selector_base(sel) + rd16(image + place))) NE_FAIL("Error: Not enough memory\n");
                        break;
                    case 5:     // an offset
                        wr16(image + place, (additive ? rd16(image + place) : 0) + ofs);
                        break;
                    default:
                        NE_FAIL("Error: NE relocation address type %u in segment %u is not supported\n", atype, index);
                }
                total_relocs++;
                if (additive || next == 0xffff || ++steps > 0x8000) break;
                place = next;
            }
        }
    }

    for (index = 1; index <= nseg; index++)
    {
        if (!(ne_ldt[NE_SEG(index)].data & 1) && SR_real_mode_add_code_segment(ne_ldt[NE_SEG(index)].selector)) NE_FAIL("Error: Not enough memory\n");
    }

    num_sections = 1;
    memset(&section[0], 0, sizeof(section[0]));
    section[0].adr = SR_CodeBase;
    section[0].size = nseg * 0x10000u;
    section[0].size_in_file = section[0].size;
    section[0].start = ne_load_base;
    section[0].virtaddr = section[0].start;
    section[0].type = ST_CODE;
    strcpy(section[0].name, "cseg01");

    // EIP and ESP are offsets in the section
    EIPObjectNum = 0;
    EIP = ne_ldt[NE_SEG(ne_entry_cs)].base + ne_entry_ip - section[0].start;
    ESPObjectNum = 0;
    ESP = ne_ldt[NE_SEG(ne_entry_ss)].base + ne_entry_sp - section[0].start;

    fprintf(stderr, "\tNE: %u segments at 0x%x, entry %04X:%04X, stack %04X:%04X, %u relocations (%u imports), %u modules imported\n",
            nseg, (unsigned int)ne_load_base, (unsigned int)NE_SEL(NE_SEG(ne_entry_cs)), ne_entry_ip, (unsigned int)NE_SEL(NE_SEG(ne_entry_ss)), ne_entry_sp,
            total_relocs, imports, ne_num_modules);

#undef NE_FAIL
    free(file);
    return 0;
}

/* The code addresses of the relocations (a table of procedures, a handler,
 * a procedure pointer the code makes): the target becomes an entry when it is in a code segment, is not
 * inside an instruction already decoded, and decodes as code (eight
 * instructions, none invalid).  Returns the number of entries added. */
int SR_ne_far_pointer_entries(void)
{
    unsigned int index, count, added = 0;
    uint_fast32_t start = section[0].start, size = section[0].size;

    for (index = 0; index < ne_num_far_pointers; index++)
    {
        uint_fast32_t target = ne_far_pointers[index][1], ofs, segment;
        output_data *output;
        ud_t ud;

        if (target < start || target >= start + size) continue;
        ofs = target - start;
        segment = ofs / 0x10000u + 1;
        if (ne_ldt[NE_SEG(segment)].data & 1) continue;

        output = section_output_list_FindEntryEqual(0, ofs);
        if (output == NULL || output->type == OT_INSTRUCTION) continue;
        output = section_output_list_FindEntryEqualOrLower(0, ofs);
        if (output != NULL && output->type == OT_INSTRUCTION && output->ofs + output->len >= ofs) continue;

        ud_init(&ud);
        ud_set_mode(&ud, 16);
        ud_set_input_buffer(&ud, SR_CodeBase + ofs, size - ofs);
        for (count = 0; count < 8; count++)
        {
            if (ud_disassemble(&ud) == 0 || ud.mnemonic == UD_Iinvalid) break;
        }
        if (count < 8) continue;

        if (getenv("SR_REAL16_TRACE") != NULL) fprintf(stderr, "real16: far pointer at 0x%x -> %04X:%04X\n", (unsigned int)ne_far_pointers[index][0], (unsigned int)NE_SEL(NE_SEG(segment)), (unsigned int)(ofs & 0xffff));
        SR_disassemble_add_address(0, target);
        added++;
    }
    return added;
}

/* The loader's result for the runtime (the SDK's DOS runtime), in
 * seg_real16_ne.llinc.
 *   real16_ne_header: the address of real16_ne_image (daddr), then words: the
 *     selectors and offsets of the entry CS:IP and of SS:SP, the selector of
 *     the automatic data segment, the number of LDT entries, the first index
 *     the runtime's own selectors take;
 *   real16_ne_ldt: an entry of 16 bytes: the selector and the kind (words:
 *     0 a segment, | 0x100 for data; 1 a constant selector (an absolute
 *     import); 2 the thunk of an imported module; 3 | 0x100 the alias of a
 *     segment), the base, the limit, and
 *     for a segment the size of its bytes in the file (the rest is zeros),
 *     for a thunk the offset of its module's name in real16_ne_names;
 *   real16_ne_names: the names of the imported modules, each ended by 0;
 *   real16_ne_image: the bytes in the file of each segment of real16_ne_ldt
 *     (its size), one after another, relocated.  (SR's data of the code
 *     section has no bytes of the instructions.) */
static void ne_db32(FILE *f, uint_fast32_t value)
{
    fprintf(f, "db %u\ndb %u\ndb %u\ndb %u\n", (unsigned int)(value & 0xff), (unsigned int)((value >> 8) & 0xff),
            (unsigned int)((value >> 16) & 0xff), (unsigned int)((value >> 24) & 0xff));
}

static void ne_db16(FILE *f, uint_fast32_t value)
{
    fprintf(f, "db %u\ndb %u\n", (unsigned int)(value & 0xff), (unsigned int)((value >> 8) & 0xff));
}

int SR_ne_write_output(FILE *fmain)
{
    FILE *f;
    unsigned int index, count = 0;
    uint_fast32_t name_ofs = 0;
    const char *c;

    fprintf(fmain, "\ndatasegment real16_ne constant\n");
    fprintf(fmain, "include seg_real16_ne.llinc\n");
    fprintf(fmain, "endd\n");

    f = fopen("seg_real16_ne.llinc", "wt");
    if (f == NULL) return -1;

    for (index = 1; index < NE_DYNAMIC_INDEX; index++) if (ne_ldt[index].selector != 0) count++;

    fprintf(f, "dlabel real16_ne_header global\n");
    fprintf(f, "daddr real16_ne_image\n");
    ne_db16(f, NE_SEL(NE_SEG(ne_entry_cs)));
    ne_db16(f, ne_entry_ip);
    ne_db16(f, NE_SEL(NE_SEG(ne_entry_ss)));
    ne_db16(f, ne_entry_sp);
    ne_db16(f, ne_autodata ? NE_SEL(NE_SEG(ne_autodata)) : 0);
    ne_db16(f, count);
    ne_db16(f, NE_DYNAMIC_INDEX);
    ne_db16(f, 0);

    fprintf(f, "dlabel real16_ne_ldt global\n");
    for (index = 1; index < NE_DYNAMIC_INDEX; index++)
    {
        uint_fast32_t extra = 0;

        if (ne_ldt[index].selector == 0) continue;
        if (ne_ldt[index].kind == NE_KIND_SEGMENT) extra = ne_ldt[index].init_size;
        else if (ne_ldt[index].kind == NE_KIND_THUNK)
        {
            extra = name_ofs;
            name_ofs += strlen(ne_ldt[index].name) + 1;
        }
        ne_db16(f, ne_ldt[index].selector);
        ne_db16(f, ne_ldt[index].kind | (((ne_ldt[index].kind == NE_KIND_SEGMENT && (ne_ldt[index].data & 1)) || ne_ldt[index].kind == NE_KIND_ALIAS) ? 0x100 : 0));
        ne_db32(f, ne_ldt[index].base);
        ne_db32(f, ne_ldt[index].limit);
        ne_db32(f, extra);
    }

    fprintf(f, "dlabel real16_ne_names global\n");
    for (index = 1; index < NE_DYNAMIC_INDEX; index++)
    {
        if (ne_ldt[index].selector == 0 || ne_ldt[index].kind != NE_KIND_THUNK) continue;
        for (c = ne_ldt[index].name; *c; c++) fprintf(f, "db %u\n", (unsigned int)(uint8_t)*c);
        fprintf(f, "db 0\n");
    }
    fprintf(f, "db 0 dup 4\n");

    fprintf(f, "dlabel real16_ne_image global\n");
    for (index = 1; index < NE_DYNAMIC_INDEX; index++)
    {
        const uint8_t *bytes;
        uint_fast32_t ofs, run;

        if (ne_ldt[index].selector == 0 || ne_ldt[index].kind != NE_KIND_SEGMENT) continue;
        bytes = section[0].adr + (ne_ldt[index].base - section[0].start);
        for (ofs = 0; ofs < ne_ldt[index].init_size; ofs += run)
        {
            // a run of zeros in one line
            for (run = 0; ofs + run < ne_ldt[index].init_size && bytes[ofs + run] == 0; run++) {}
            if (run >= 4) fprintf(f, "db 0 dup %u\n", (unsigned int)run);
            else
            {
                run = 1;
                fprintf(f, "db %u\n", (unsigned int)bytes[ofs]);
            }
        }
    }
    fprintf(f, "db 0\n");

    fclose(f);
    return 0;
}

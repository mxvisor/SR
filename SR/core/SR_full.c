/**
 *
 *  Copyright (C) 2016-2025 Roman Pauer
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

typedef struct _Entry_region_ {
    unsigned int Entry;
    uint_fast32_t begin_ofs;
    int isregion;
} Entry_region;

output_data *SR_disassemble_offset_init_output(unsigned int SecNum, uint_fast32_t offset, unsigned int length)
{
    output_data *output;
    unsigned int index;

    if (offset + length == section[SecNum].size)
    {
        output = section_output_list_FindEntryEqual(SecNum, offset + length);
        if (output != NULL)
        {
            if (NULL == section_alias_list_FindEntryEqual(SecNum, offset + length))
            {
                output->has_label = 0;
                output->align = 0;
            }
        }
    }

    for (index = length - 1; index != 0; index--)
    {
        section_output_list_Delete(SecNum, offset + index);
        section_bound_list_Delete(SecNum, offset + index);
    }

    output = section_output_list_FindEntryEqual(SecNum, offset);
    if (output != NULL)
    {
        if (output->str != NULL)
        {
            free(output->str);
            output->str = NULL;
        }
        output->len = length - 1;
        output->type = OT_INSTRUCTION;

        if (section[SecNum].type != ST_CODE)
        {
            output->type = OT_UNKNOWN;
            if (length & 3)
            {
                fprintf(stderr, "Warning: data replacement causes misalignement - %i - %i (0x%x)\n", SecNum, (unsigned int)offset, (unsigned int)(section[SecNum].start + offset));
            }
        }
    }

    return output;
}

/* ************************************************************************** */

static void SR_disassemble_ignore_instructions(Word_t Index, int Value, void *data)
{
#define DATA ((unsigned int)(uintptr_t) data)

    int index;

    if (Index + Value == section[DATA].size)
    {
        Value++;
    }

    for (index = Value - 1; index >= 0; index--)
    {
        section_output_list_Delete(DATA, Index + index);
        section_bound_list_Delete(DATA, Index + index);
        section_entry_list_Delete(DATA, Index + index);
        section_export_list_Delete(DATA, Index + index);
    }

    if (Index + Value > section[DATA].size)
    {
        output_data *output;

        output = section_output_list_FindEntryEqualOrLower(DATA, section[DATA].size);

        if (output != NULL)
        {
            output = section_output_list_Insert(DATA, output->ofs + output->len + 1);
            if ( output != NULL )
            {
                output->type = OT_NONE;
                output->has_label = 1;
                output->len = (uint_fast32_t) -1;
            }
        }
    }

#undef DATA
}

/* a replacement whose last line is endp ends its procedure (its own tcall
 * before it): no code follows it but what something else reaches */
static int SR_replacement_ends_flow(const char *instr)
{
    const char *last;
    size_t length;

    if (instr == NULL) return 0;
    length = strlen(instr);
    while (length != 0 && (instr[length - 1] == ' ' || instr[length - 1] == '\t' || instr[length - 1] == '\n')) length--;
    last = instr + length;
    while (last != instr && last[-1] != '\n') last--;
    while (*last == ' ' || *last == '\t') last++;
    return (instr + length - last == 4 && strncmp(last, "endp", 4) == 0)?1:0;
}

/* a label of the data that only a replacement names (no relocation points
 * there): the address after a call whose callee takes its return address */
static void SR_label_replacement_data(replace_data *item, void *data)
{
    const char *pos;
    unsigned int address;
    uint_fast32_t SecNum, RelAdr;
    output_data *output;

    (void) data;
    for (pos = strstr(item->instr, "loc_"); pos != NULL; pos = strstr(pos + 4, "loc_"))
    {
        if (sscanf(pos + 4, "%X", &address) != 1) continue;
        if (!SR_get_section_reladr(address, &SecNum, &RelAdr)) continue;
        output = section_output_list_FindEntryEqual(SecNum, RelAdr);
        if (output != NULL && output->type != OT_INSTRUCTION) output->has_label = 1;
    }
}

/* the table of a PC-get call has no label if something else reaches it as code */
static void SR_check_replacement_table(replace_data *item, void *data)
{
    Entry_region *ER = (Entry_region *) data;
    output_data *output;

    if (item->table_ofs == 0) return;
    output = section_output_list_FindEntryEqual(ER->Entry, item->table_ofs);
    if (output != NULL && output->type != OT_INSTRUCTION) return;

    fprintf(stderr, "Error: the table of a PC-get call is translated as code - %i - 0x%x\n", ER->Entry, (unsigned int)item->ofs);
    ER->isregion = 1;
}

static void SR_disassemble_replace_instructions(replace_data *item, void *data)
{
    output_data *output;
    bound_data *bound;

#define DATA ((unsigned int)(uintptr_t) data)

    output = SR_disassemble_offset_init_output(DATA, item->ofs, item->length);

    if (output != NULL)
    {
        output->str = strdup(item->instr);

        bound = section_bound_list_Insert(DATA, item->ofs);
        if (bound != NULL) bound->begin = 1;
    }

    // a replacement that ends its procedure (endp) does not continue after the
    // replaced bytes: what follows them is code only when something else reaches
    // it (a call whose callee takes its return address for the address of the
    // data after the call)
    if (section[DATA].type == ST_CODE && !SR_replacement_ends_flow(item->instr))
    {
        section_entry_list_Insert(DATA, item->ofs + item->length);
        bound = section_bound_list_Insert(DATA, item->ofs + item->length);
        if (bound != NULL) bound->begin = 1;
    }

#undef DATA
}

static void SR_remove_nops(unsigned int Entry, uint_fast32_t begin_ofs, uint_fast32_t end_ofs)
{
    output_data *first;

    if (begin_ofs == 0)
    {
        first = section_output_list_FindEntryFirst(Entry);
        begin_ofs = (first != NULL)?first->ofs:end_ofs;
    }

    for (; begin_ofs < end_ofs; begin_ofs++)
    {
        section_output_list_Delete(Entry, begin_ofs);
    }
}

static void SR_disassemble_create_aligns_code(output_data *item, void *data)
{
#define DATA ((Entry_region *) data)

    switch (DATA->isregion)
    {
    case 0: // data
        if (item->type == OT_INSTRUCTION)
        {
            if (item->align == 0)
            {
                // first instruction after data gets aligned
                item->align = 4;
            }
            DATA->isregion = 1;
        }
        break;
    case 1: // instructions
        if (item->type != OT_INSTRUCTION)
        {
            if (item->type == OT_OFFSET && item->has_label && (item->align == 0 || item->align == 4))
            {
                // jump table after instructions
                DATA->isregion = 3;
            }
            else if (item->type == OT_UNKNOWN && item->len == 0 && item->str == NULL && item->has_label == 0 && item->align == 0 && (section[DATA->Entry].adr[item->ofs] == 0x90 || section[DATA->Entry].adr[item->ofs] == 0xCC))
            {
                DATA->isregion = 2;
                DATA->begin_ofs = item->ofs;
            }
            else
            {
                DATA->isregion = 0;
            }
        }
        break;
    case 2: // nops after instructions
        if (item->type == OT_INSTRUCTION)
        {
            if (item->has_label && item->align == 0 && (item->ofs & 0x03) == 0)
            {
                if ((item->ofs & 0x0f) == 0)
                {
                    item->align = 16;
                }
                else if ((item->ofs & 0x07) == 0)
                {
                    item->align = 8;
                }
                else
                {
                    item->align = 4;
                }

                // remove nops before alignment
                SR_remove_nops(DATA->Entry, DATA->begin_ofs, item->ofs);
            }
            else if (item->align == 0)
            {
                // first instruction after data gets aligned
                item->align = 4;
            }

            DATA->isregion = 1;
        }
        else if (item->type == OT_OFFSET)
        {
            if (item->has_label && (item->align == 0 || item->align == 4))
            {
                // jump table after instructions
                item->align = 4;

                // remove nops before alignment
                SR_remove_nops(DATA->Entry, DATA->begin_ofs, item->ofs);
            }

            DATA->isregion = 3;
        }
        else if (item->type == OT_NONE)
        {
            output_data *last;

            last = section_output_list_FindEntryLast(DATA->Entry);
            if (last != NULL && last->ofs == item->ofs)
            {
                // remove nops before end
                SR_remove_nops(DATA->Entry, DATA->begin_ofs, item->ofs);
            }

            DATA->isregion = 0;
        }
        else if (item->type != OT_UNKNOWN || item->len || item->str || item->has_label || item->align || (section[DATA->Entry].adr[item->ofs] != 0x90 && section[DATA->Entry].adr[item->ofs] != 0xCC))
        {
            DATA->isregion = 0;
        }
        break;
    case 3: // jump table
        if (item->type != OT_OFFSET)
        {
            if (item->type == OT_INSTRUCTION)
            {
                if (item->align == 0)
                {
                    // first instruction after data gets aligned
                    item->align = 4;
                }
                DATA->isregion = 1;
            }
            else if (item->type == OT_UNKNOWN && item->len == 0 && item->str == NULL && item->has_label == 0 && item->align == 0 && (section[DATA->Entry].adr[item->ofs] == 0x90 || section[DATA->Entry].adr[item->ofs] == 0xCC))
            {
                DATA->isregion = 2;
                DATA->begin_ofs = item->ofs;
            }
            else
            {
                DATA->isregion = 0;
            }
        }
        break;
    }

#undef DATA
}

static void SR_disassemble_create_aligns_data(output_data *item, void *data)
{
#define DATA ((Entry_region *) data)

    if (item->type == OT_INSTRUCTION)
    {
        DATA->isregion = 0;
    }
    else
    {
        if (DATA->isregion == 0)
        {
            if (item->align)
            {
                DATA->isregion = -1;
            }
            else
            {
                if (item->has_label)
                {
                    if (item->type != OT_NONE)
                    {
                        item->align = 4;
                        DATA->isregion = -1;
                    }
                }
                else
                {
                    if (item->type != OT_UNKNOWN)
                    {
                        DATA->isregion = -1;
                    }
                }
            }
        }
    }

#undef DATA
}

static void SR_disassemble_create_regions(bound_data *item, void *data)
{
    output_data *output;


#define DATA ((Entry_region *) data)

    if (DATA->isregion && item->begin)
    {
        output = section_output_list_FindEntryLower(DATA->Entry, item->ofs);

        if (output != NULL)
        {
            section_region_list_Insert(DATA->Entry, DATA->begin_ofs, output->ofs);
        }
        DATA->isregion = 0;
    }

    if (item->begin)
    {
        if (item->end)
        {
            section_region_list_Insert(DATA->Entry, item->ofs, item->ofs);
        }
        else
        {
            DATA->isregion = 1;
            DATA->begin_ofs = item->ofs;
        }
    }
    else
    {
        if (DATA->isregion)
        {
            section_region_list_Insert(DATA->Entry, DATA->begin_ofs, item->ofs);

            DATA->isregion = 0;
        }
        else
        {
            section_region_list_Insert(DATA->Entry, item->ofs, item->ofs);
        }
    }


#undef DATA
}

/* ************************************************************************** */

/* ************************************************************************** */

// Flags that a region reads before it writes them are written by the regions
// that lead to it (a jump to a conditional jump, a loop condition after a
// 'test'): the flags are asked from the predecessors of the region, until
// every region knows what it must leave behind.

typedef struct {
    uint_fast32_t target;       // index of the region that is entered
    uint_fast32_t source;       // index of the region that is left
} Flow_edge;

static int SR_flow_edge_compare(const void *a, const void *b)
{
    const Flow_edge *ea = (const Flow_edge *) a;
    const Flow_edge *eb = (const Flow_edge *) b;

    if (ea->target != eb->target) return (ea->target < eb->target) ? -1 : 1;
    if (ea->source != eb->source) return (ea->source < eb->source) ? -1 : 1;
    return 0;
}

static int SR_region_find(region_data **regions, uint_fast32_t count, uint_fast32_t begin_ofs, uint_fast32_t *index)
{
    uint_fast32_t low = 0, high = count;

    while (low < high)
    {
        uint_fast32_t mid = (low + high) / 2;

        if (regions[mid]->begin_ofs == begin_ofs)
        {
            *index = mid;
            return 1;
        }
        if (regions[mid]->begin_ofs < begin_ofs) low = mid + 1; else high = mid;
    }

    return 0;
}

static int SR_flow_edges_add(Flow_edge **edges, uint_fast32_t *count, uint_fast32_t *capacity, uint_fast32_t target, uint_fast32_t source)
{
    if (*count == *capacity)
    {
        Flow_edge *newedges;

        *capacity = (*capacity) ? (*capacity) * 2 : 1024;
        newedges = (Flow_edge *) realloc(*edges, (*capacity) * sizeof(Flow_edge));
        if (newedges == NULL) return 0;
        *edges = newedges;
    }

    (*edges)[*count].target = target;
    (*edges)[*count].source = source;
    (*count)++;

    return 1;
}

// How a region ends, for the walk through a callee (SR_callee_rets)
#define RE_FALLS        1   // execution goes on to the next region
#define RE_RET          2   // ret, retf, iret

// The regions that end with a ret in the routine that starts with the region 'callee': the walk
// follows the jumps and the fall-throughs (a call inside the routine goes on at its return point, a
// jump into another routine takes its rets as the callee's); it cannot follow an indirect jump, so
// the rets behind a jump table are not found. Each callee is walked once: its rets are kept in
// 'rets' from first[callee], number[callee] of them
static int SR_callee_rets(uint_fast32_t callee, uint_fast32_t count, const unsigned char *ends, const uint_fast32_t *jump_target,
                          uint_fast32_t *first, uint_fast32_t *number, uint_fast32_t **rets, uint_fast32_t *rets_count, uint_fast32_t *rets_capacity,
                          uint_fast32_t *stack, unsigned char *visited)
{
    uint_fast32_t depth, i, touched_first;

    if (first[callee] != (uint_fast32_t) -1) return 1;

    first[callee] = *rets_count;
    touched_first = *rets_count;
    depth = 0;
    stack[depth++] = callee;
    visited[callee] = 1;

    // 'visited' is cleared at the end from the regions put on the stack: they are kept after the
    // stack in 'stack' (it has room for every region twice)
    {
        uint_fast32_t seen = 0;
        uint_fast32_t *seen_list = stack + count;

        seen_list[seen++] = callee;

        while (depth != 0)
        {
            i = stack[--depth];

            if (ends[i] & RE_RET)
            {
                if (*rets_count == *rets_capacity)
                {
                    uint_fast32_t *newrets;

                    *rets_capacity = (*rets_capacity) ? (*rets_capacity) * 2 : 1024;
                    newrets = (uint_fast32_t *) realloc(*rets, (*rets_capacity) * sizeof(uint_fast32_t));
                    if (newrets == NULL) return 0;
                    *rets = newrets;
                }
                (*rets)[(*rets_count)++] = i;
            }

            if ((ends[i] & RE_FALLS) && i + 1 < count && !visited[i + 1])
            {
                visited[i + 1] = 1;
                stack[depth++] = i + 1;
                seen_list[seen++] = i + 1;
            }

            if (jump_target[i] != (uint_fast32_t) -1 && !visited[jump_target[i]])
            {
                visited[jump_target[i]] = 1;
                stack[depth++] = jump_target[i];
                seen_list[seen++] = jump_target[i];
            }
        }

        for (i = 0; i < seen; i++) visited[seen_list[i]] = 0;
    }

    number[callee] = *rets_count - touched_first;

    return 1;
}

// The regions a jump through a table of addresses goes to (jmp dword [eax*4+table], a switch): the
// entries are the offsets around the address of the operand, a run of them up to the next label.
// The address is the table's start, or the entry before it (a table indexed from 1), or past its
// end (a negative index); the entries that are region starts get an edge from the jump
static int SR_flow_table_edges(unsigned int Entry, const output_data *jump, const ud_t *u, region_data **regions, uint_fast32_t count,
                               uint_fast32_t source, Flow_edge **edges, uint_fast32_t *edge_count, uint_fast32_t *edge_capacity)
{
    fixup_data *fixup;
    output_data *item;
    uint_fast32_t tsec, start, ofs, index;

    if (u->operand[0].type != UD_OP_MEM || u->operand[0].index == UD_NONE || u->operand[0].offset != 32 || u->operand[0].size != 32) return 1;

    // the fixup of the operand's address
    for (fixup = section_fixup_list_FindEntryEqualOrHigher(Entry, jump->ofs); fixup != NULL && fixup->sofs <= jump->ofs + jump->len; fixup = section_fixup_list_FindEntryHigher(Entry, fixup->sofs))
    {
        if (fixup->type == FT_NORMAL && fixup->tofs >= 0 && section[fixup->tsec].start + (uint_fast32_t) fixup->tofs == (uint_fast32_t) u->operand[0].lval.udword) break;
    }
    if (fixup == NULL || fixup->sofs > jump->ofs + jump->len) return 1;

    tsec = fixup->tsec;
    start = (uint_fast32_t) fixup->tofs;
    item = section_output_list_FindEntryEqual(tsec, start);
    if (item == NULL || item->type != OT_OFFSET)
    {
        item = section_output_list_FindEntryEqual(tsec, start + 4);
        if (item != NULL && item->type == OT_OFFSET) start += 4;
        else if (start >= 4 && (item = section_output_list_FindEntryEqual(tsec, start - 4)) != NULL && item->type == OT_OFFSET) start -= 4;
        else return 1;
    }

    // back to the table's start (its label), on to the next label
    while (!item->has_label && start >= 4)
    {
        output_data *prev = section_output_list_FindEntryEqual(tsec, start - 4);
        if (prev == NULL || prev->type != OT_OFFSET) break;
        item = prev;
        start -= 4;
    }

    for (ofs = start; ; ofs += 4)
    {
        item = section_output_list_FindEntryEqual(tsec, ofs);
        if (item == NULL || item->type != OT_OFFSET || (ofs != start && item->has_label)) break;

        fixup = section_fixup_list_FindEntryEqual(tsec, ofs);
        if (fixup == NULL || fixup->type != FT_NORMAL || fixup->tsec != Entry || fixup->tofs < 0) continue;
        if (!SR_region_find(regions, count, (uint_fast32_t) fixup->tofs, &index)) continue;

        if (!SR_flow_edges_add(edges, edge_count, edge_capacity, index, source)) return 0;
    }

    return 1;
}

static int SR_llasm_propagate_flags(unsigned int Entry)
{
    region_data *region, **regions;
    output_data *output;
    Flow_edge *edges;
    uint_fast32_t count, capacity, edge_count, edge_capacity, i, k, index, target_ofs;
    uint_fast32_t *queue, queue_head, queue_tail;
    unsigned char *queued;
    unsigned char *ends;
    uint_fast32_t *jump_target, *call_target, *rets_first, *rets_number, *rets, rets_count, rets_capacity, *walk;
    int ret, falls;

    ret = 0;
    regions = NULL;
    edges = NULL;
    queue = NULL;
    queued = NULL;
    ends = NULL;
    jump_target = NULL;
    call_target = NULL;
    rets_first = NULL;
    rets_number = NULL;
    rets = NULL;
    rets_count = 0;
    rets_capacity = 0;
    walk = NULL;
    count = 0;
    capacity = 0;
    edge_count = 0;
    edge_capacity = 0;

    for (region = section_region_list_FindEntryFirst(Entry); region != NULL; region = section_region_list_FindEntryHigher(Entry, region->begin_ofs))
    {
        if (count == capacity)
        {
            region_data **newregions;

            capacity = capacity ? capacity * 2 : 1024;
            newregions = (region_data **) realloc(regions, capacity * sizeof(region_data *));
            if (newregions == NULL) { ret = 3; goto done; }
            regions = newregions;
        }
        regions[count++] = region;
    }

    if (count == 0) return 0;

    ends = (unsigned char *) calloc(count, 1);
    jump_target = (uint_fast32_t *) malloc(count * sizeof(uint_fast32_t));
    call_target = (uint_fast32_t *) malloc(count * sizeof(uint_fast32_t));
    if (ends == NULL || jump_target == NULL || call_target == NULL) { ret = 3; goto done; }
    for (i = 0; i < count; i++)
    {
        jump_target[i] = (uint_fast32_t) -1;
        call_target[i] = (uint_fast32_t) -1;
    }

    // edges between the regions
    for (i = 0; i < count; i++)
    {
        int decoded, is_call;

        output = section_output_list_FindEntryEqual(Entry, regions[i]->end_ofs);
        if (output == NULL || output->type != OT_INSTRUCTION) continue;

        SR_ud_set_input(&ud_obj, &(section[Entry].adr[output->ofs]), output->len + 1, section[Entry].start + output->ofs);
        decoded = SR_ud_decode(&ud_obj);
        if (decoded != (int)(output->len + 1)) continue;

        falls = 1;
        is_call = 0;
        target_ofs = (uint_fast32_t) -1;

        switch (ud_obj.mnemonic)
        {
            case UD_Icall:
                // a near call to a constant address: the flags read at its return point are the
                // ones its callee leaves (MSVC's and Watcom's CRT return results in them)
                is_call = 1;
                if (ud_obj.operand[0].type == UD_OP_JIMM && ud_obj.operand[0].size == 32)
                {
                    target_ofs = ud_obj.operand[0].lval.sdword + (uint_fast32_t) ud_obj.pc - section[Entry].start;
                }
                break;
            case UD_Ijmp:
                falls = 0;
                // a switch: the flags its cases read come from the instructions before the jump
                if (!real_mode && !SR_flow_table_edges(Entry, output, &ud_obj, regions, count, i, &edges, &edge_count, &edge_capacity)) { ret = 3; goto done; }
                // fallthrough
            case UD_Ijo: case UD_Ijno: case UD_Ijb: case UD_Ijz: case UD_Ijnz:
            case UD_Ijbe: case UD_Ijs: case UD_Ijns: case UD_Ijp: case UD_Ijnp:
            case UD_Ijl: case UD_Ijle: case UD_Ija: case UD_Ijae:
            case UD_Ijg: case UD_Ijge:
            case UD_Ijcxz: case UD_Ijecxz: case UD_Ijrcxz:
            case UD_Iloop: case UD_Iloope: case UD_Iloopne:
                if (ud_obj.operand[0].type == UD_OP_JIMM)
                {
                    uint_fast32_t address;

                    if (ud_obj.operand[0].size == 32) address = ud_obj.operand[0].lval.sdword + (uint_fast32_t) ud_obj.pc;
                    else if (ud_obj.operand[0].size == 8) address = ud_obj.operand[0].lval.sbyte + (uint_fast32_t) ud_obj.pc;
                    else break;

                    target_ofs = address - section[Entry].start;
                }
                break;
            case UD_Iret:
            case UD_Iretf:
            case UD_Iiretd:
            case UD_Iiretw:
            case UD_Iiretq:
                falls = 0;
                ends[i] |= RE_RET;
                break;
            default:
                break;
        }

        if (target_ofs != (uint_fast32_t) -1 && SR_region_find(regions, count, target_ofs, &index))
        {
            if (is_call)
            {
                call_target[i] = index;
            }
            else
            {
                jump_target[i] = index;
                if (!SR_flow_edges_add(&edges, &edge_count, &edge_capacity, index, i)) { ret = 3; goto done; }
            }
        }

        if (falls && i + 1 < count && regions[i + 1]->begin_ofs == output->ofs + output->len + 1)
        {
            ends[i] |= RE_FALLS;

            // the edge of a call to its return point is put below
            if (call_target[i] == (uint_fast32_t) -1)
            {
                if (!SR_flow_edges_add(&edges, &edge_count, &edge_capacity, i + 1, i)) { ret = 3; goto done; }
            }
        }
    }

    // the return point of a call is entered from the rets of its callee: what it reads goes to them,
    // not to the instructions before the call (eflags of the caller lives through the call only where
    // the callee writes no flag, and then the callee's entry asks the call for it).
    // A callee whose rets the walk does not find (they are behind a jump table, the routine does not
    // return) keeps the edge from the call
    rets_first = (uint_fast32_t *) malloc(count * sizeof(uint_fast32_t));
    rets_number = (uint_fast32_t *) malloc(count * sizeof(uint_fast32_t));
    walk = (uint_fast32_t *) malloc(count * 2 * sizeof(uint_fast32_t));
    queued = (unsigned char *) calloc(count, 1);
    if (rets_first == NULL || rets_number == NULL || walk == NULL || queued == NULL) { ret = 3; goto done; }
    for (i = 0; i < count; i++) rets_first[i] = (uint_fast32_t) -1;

    for (i = 0; i < count; i++)
    {
        uint_fast32_t callee;

        if (call_target[i] == (uint_fast32_t) -1) continue;

        callee = call_target[i];

        // a callee that reads the flags before it writes them (it leaves the caller's flags to its
        // own caller on a path that writes none: push/pop around a mov, a jecxz to its ret) gets
        // them from the instructions before the call, as a jump target from the jump
        if (!SR_flow_edges_add(&edges, &edge_count, &edge_capacity, callee, i)) { ret = 3; goto done; }

        if (!(ends[i] & RE_FALLS)) continue;
        if (!SR_callee_rets(callee, count, ends, jump_target, rets_first, rets_number, &rets, &rets_count, &rets_capacity, walk, queued)) { ret = 3; goto done; }

        if (rets_number[callee] == 0)
        {
            if (!SR_flow_edges_add(&edges, &edge_count, &edge_capacity, i + 1, i)) { ret = 3; goto done; }
        }
        else
        {
            for (k = 0; k < rets_number[callee]; k++)
            {
                if (!SR_flow_edges_add(&edges, &edge_count, &edge_capacity, i + 1, rets[rets_first[callee] + k])) { ret = 3; goto done; }
            }
        }
    }
    free(queued);
    queued = NULL;

    if (edge_count == 0) goto done;

    qsort(edges, edge_count, sizeof(Flow_edge), SR_flow_edge_compare);

    queue = (uint_fast32_t *) malloc(count * sizeof(uint_fast32_t) * 2);
    queued = (unsigned char *) calloc(count, 1);
    if (queue == NULL || queued == NULL) { ret = 3; goto done; }

    // analyse every region once, ask the predecessors for what is missing
    SR_llasm_dry_run = 1;
    queue_head = 0;
    queue_tail = 0;
    for (i = 0; i < count; i++)
    {
        queue[queue_tail++] = i;
        queued[i] = 1;
    }

    while (queue_head != queue_tail)
    {
        uint_fast32_t demand;

        i = queue[queue_head];
        queue_head = (queue_head + 1) % (count * 2);
        queued[i] = 0;

        if (section_replace_list_FindEntryEqual(Entry, regions[i]->begin_ofs) != NULL)
        {
            // a replaced region is not translated: what its successors ask for goes on to its
            // predecessors (eflags lives through a call of the replacement). A replacement put between
            // a cmp and its jb would otherwise leave the cmp without its flag, and the jb would read a
            // stale one. A replacement that writes the flag itself only makes the predecessor's write
            // needless
            demand = (regions[i]->flags_to_write & FL_WEAK) ? 0 : (regions[i]->flags_to_write & FL_ALL);
        }
        else
        {
            SR_llasm_region_leftover = 0;
            if (SR_disassemble_region_llasm(Entry, regions[i]) != 0) continue;

            // only the real flags are passed on
            demand = (SR_llasm_region_leftover & FL_WEAK) ? 0 : (SR_llasm_region_leftover & FL_ALL);
        }
        if (demand == 0) continue;

        // edges of the region i as a target
        {
            Flow_edge key;
            uint_fast32_t low = 0, high = edge_count, first;

            key.target = i;
            key.source = 0;
            while (low < high)
            {
                uint_fast32_t mid = (low + high) / 2;
                if (SR_flow_edge_compare(&edges[mid], &key) < 0) low = mid + 1; else high = mid;
            }
            first = low;

            for (k = first; k < edge_count && edges[k].target == i; k++)
            {
                region_data *pred = regions[edges[k].source];

                regions[i]->flags_accept |= demand;

                if ((pred->flags_to_write | demand) != pred->flags_to_write)
                {
                    pred->flags_to_write |= demand;

                    if (!queued[edges[k].source])
                    {
                        queued[edges[k].source] = 1;
                        queue[queue_tail] = edges[k].source;
                        queue_tail = (queue_tail + 1) % (count * 2);
                    }
                }
            }
        }
    }
    SR_llasm_dry_run = 0;

done:
    SR_llasm_dry_run = 0;
    free(ends);
    free(jump_target);
    free(call_target);
    free(rets_first);
    free(rets_number);
    free(rets);
    free(walk);
    free(regions);
    free(edges);
    free(queue);
    free(queued);

    return ret;
}

/* The handlers a program gives to the system.  SR follows code only from the
 * entry points and the calls it can see, so a routine whose address the
 * program hands to INT 21h AH=25h (an interrupt vector) is reached by no
 * one, and the fixup that holds its address is listed as invalid.  The
 * program is analysed after the first pass, and the routines found are what
 * fixup_interpret_as_code.sci would list by hand (--list_handlers=FILE; the
 * SDK's SR run feeds them to a second one):
 *  - INT 21h with AH=25h, EDX loaded with an address fixup in the same block;
 *  - the same INT 21h in a routine that takes EDX from its stack argument
 *    ("mov edx,[ebp+N]" after "push ebp; mov ebp,esp"): then every call of the
 *    routine passes the handler in that argument, either as a fixup itself
 *    or through a register loaded with one. */
typedef struct _Handler_insn_ {
    uint_fast32_t ofs;
    uint_fast32_t target;       // the call's target
    enum ud_mnemonic_code mnemonic;
    int reg;                    // the register family the instruction writes, -1 if none
    int pushreg;                // the register family a push takes, -1 if not a register push
    int ah;                     // AH an instruction sets from an immediate, -1 if not
    int imm_fixup;              // the instruction holds a fixup to code that is not code yet
    uint_fast32_t fixup_address;
    int stack_arg;              // "mov r,[ebp+N]": N, -1 if not
    int ebp_frame;              // "mov ebp,esp"
    int ah_write;               // the instruction writes AH (AX, EAX or AH itself)
    int low_add;                // "add ax,x" / "add al,x": the vector number is added to AL, AH is kept
    int intno;
    int branch;                 // leaves the straight line: jmp, call, ret (a conditional jump does not)
} Handler_insn;

typedef struct _Handler_collect_ {
    unsigned int Entry;
    Handler_insn *insn;
    size_t count, capacity;
} Handler_collect;

static int handler_reg_family(enum ud_type reg)
{
    if (reg >= UD_R_AL && reg <= UD_R_BH) return (int)(reg - UD_R_AL) & 3;
    if (reg >= UD_R_AX && reg <= UD_R_DI) return (int)(reg - UD_R_AX);
    if (reg >= UD_R_EAX && reg <= UD_R_EDI) return (int)(reg - UD_R_EAX);
    return -1;
}

static void handler_collect_insn(output_data *output, void *data)
{
    Handler_collect *collect = (Handler_collect *) data;
    Handler_insn *insn;
    ud_t u;
    fixup_data *fixup;
    const struct ud_operand *op0, *op1;
    const unsigned int Entry = collect->Entry;

    if (output->type != 2) return;
    if (collect->count == collect->capacity)
    {
        collect->capacity = collect->capacity ? collect->capacity * 2 : 4096;
        collect->insn = (Handler_insn *) realloc(collect->insn, collect->capacity * sizeof(Handler_insn));
        if (collect->insn == NULL) { collect->count = collect->capacity = 0; return; }
    }
    insn = &collect->insn[collect->count++];
    memset(insn, 0, sizeof(*insn));
    insn->reg = insn->pushreg = insn->ah = insn->stack_arg = insn->intno = -1;

    SR_ud_init(&u, SR_UD_MODE);
    SR_ud_set_input(&u, &(section[Entry].adr[output->ofs]), section[Entry].size - output->ofs, section[Entry].start + output->ofs);
    if (SR_ud_decode(&u) == 0) { collect->count--; return; }

    insn->ofs = output->ofs;
    insn->mnemonic = u.mnemonic;
    op0 = &u.operand[0];
    op1 = &u.operand[1];

    switch (u.mnemonic)
    {
        case UD_Ijmp: case UD_Iret: case UD_Iretf: case UD_Iiretd: case UD_Iiretw: case UD_Icall:
            insn->branch = 1;
            break;
        default:
            break;
    }
    if (u.mnemonic == UD_Icall && op0->type == UD_OP_JIMM && op0->size == 32)
    {
        insn->target = op0->lval.sdword + (uint_fast32_t) u.pc;
    }
    if (u.mnemonic == UD_Iint) insn->intno = op0->lval.ubyte;
    if (u.mnemonic == UD_Ipush && op0->type == UD_OP_REG) insn->pushreg = handler_reg_family(op0->base);

    if (u.mnemonic != UD_Ipush && u.mnemonic != UD_Icmp && u.mnemonic != UD_Itest && op0->type == UD_OP_REG)
    {
        insn->reg = handler_reg_family(op0->base);
    }
    if (u.mnemonic == UD_Ipop && op0->type == UD_OP_REG) insn->reg = handler_reg_family(op0->base);

    if (insn->reg == 0 && op0->base != UD_R_AL) insn->ah_write = 1;

    if (u.mnemonic == UD_Iadd && op0->type == UD_OP_REG && (op0->base == UD_R_AX || op0->base == UD_R_AL)
        && op1->type != UD_OP_IMM)
    {
        insn->low_add = 1;
    }

    if (u.mnemonic == UD_Imov && op0->type == UD_OP_REG)
    {
        if (op0->base == UD_R_AH && op1->type == UD_OP_IMM) insn->ah = op1->lval.ubyte;
        else if (op0->base == UD_R_AX && op1->type == UD_OP_IMM) insn->ah = op1->lval.uword >> 8;
        else if (op0->base == UD_R_EAX && op1->type == UD_OP_IMM) insn->ah = (op1->lval.udword >> 8) & 0xff;
        if (u.mnemonic == UD_Imov && op1->type == UD_OP_MEM && op1->base == UD_R_EBP && op1->index == UD_NONE
            && op1->offset == 8 && op1->lval.sbyte >= 8)
        {
            insn->stack_arg = op1->lval.sbyte;
        }
        if (op0->base == UD_R_EBP && op1->type == UD_OP_REG && op1->base == UD_R_ESP) insn->ebp_frame = 1;
    }

    // a fixup in the instruction that points to code nobody has disassembled
    fixup = section_fixup_list_FindEntryEqualOrHigher(Entry, output->ofs);
    if (fixup != NULL && fixup->sofs <= output->ofs + output->len
        && fixup->type == FT_NORMAL && fixup->tsec < num_sections && section[fixup->tsec].type == ST_CODE
        && ((u.mnemonic == UD_Imov && op1->type == UD_OP_IMM) || (u.mnemonic == UD_Ipush && op0->type == UD_OP_IMM)
            || (u.mnemonic == UD_Ilea && op1->type == UD_OP_MEM && op1->base == UD_NONE && op1->index == UD_NONE)))
    {
        output_data *target = section_output_list_FindEntryEqual(fixup->tsec, fixup->tofs);
        if (target == NULL || target->type != 2)
        {
            insn->imm_fixup = 1;
            insn->fixup_address = section[fixup->tsec].start + fixup->tofs;
        }
    }
}

typedef struct _Handler_wrapper_ {
    uint_fast32_t address;
    int argument;
} Handler_wrapper;

static void handler_report(FILE *out, uint_fast32_t address, uint_fast32_t *seen, size_t *seen_count)
{
    char label[32];
    size_t i;

    for (i = 0; i < *seen_count; i++) if (seen[i] == address) return;
    seen[(*seen_count)++] = address;
    SR_get_label(label, address);
    fprintf(out, "%s\n", label);
}

static int handler_find_writer(const Handler_insn *insn, long from, int reg)
{
    long j;

    for (j = from; j >= 0 && j > from - 32; j--)
    {
        if (reg == 0)
        {
            // AH: the writers of AL alone and the vector number added to AL leave it
            if (insn[j].ah_write && !insn[j].low_add) return (int) j;
        }
        else if (insn[j].reg == reg) return (int) j;
        if (insn[j].branch) break;
    }
    return -1;
}

static void handler_scan_section(uint_fast32_t start, const Handler_insn *insn, size_t count, FILE *out, uint_fast32_t *seen, size_t *seen_count,
                                 Handler_wrapper *wrappers, size_t *wrapper_count)
{
    size_t i;

    // INT 21h AH=25h: EDX is the handler
    for (i = 0; i < count; i++)
    {
        int w;

        if (insn[i].intno != 0x21) continue;
        w = handler_find_writer(insn, (long) i - 1, 0);
        if (w < 0 || insn[w].ah != 0x25) continue;
        w = handler_find_writer(insn, (long) i - 1, 2);
        if (w < 0) continue;
        if (insn[w].imm_fixup)
        {
            handler_report(out, insn[w].fixup_address, seen, seen_count);
        }
        else if (insn[w].stack_arg >= 8 && *wrapper_count < 64)
        {
            long j;

            for (j = w; j > 0 && j > (long) w - 64; j--)
            {
                if (insn[j].ebp_frame && insn[j - 1].mnemonic == UD_Ipush)
                {
                    wrappers[*wrapper_count].address = start + insn[j - 1].ofs;
                    wrappers[*wrapper_count].argument = (insn[w].stack_arg - 8) / 4;
                    (*wrapper_count)++;
                    break;
                }
                if (insn[j].mnemonic == UD_Iret) break;
            }
        }
    }
}

static void handler_scan_calls(const Handler_insn *insn, size_t count, const Handler_wrapper *wrappers, size_t wrapper_count,
                               FILE *out, uint_fast32_t *seen, size_t *seen_count)
{
    size_t i, wi;

    for (i = 0; i < count; i++)
    {
        if (insn[i].mnemonic != UD_Icall || insn[i].target == 0) continue;
        for (wi = 0; wi < wrapper_count; wi++)
        {
            long j;
            int pushes = 0;

            if (wrappers[wi].address != insn[i].target) continue;
            for (j = (long) i - 1; j >= 0 && j > (long) i - 48; j--)
            {
                if (insn[j].branch) break;
                if (insn[j].mnemonic != UD_Ipush) continue;
                if (pushes++ != wrappers[wi].argument) continue;
                if (insn[j].imm_fixup)
                {
                    handler_report(out, insn[j].fixup_address, seen, seen_count);
                }
                else if (insn[j].pushreg >= 0)
                {
                    int w = handler_find_writer(insn, j - 1, insn[j].pushreg);
                    if (w >= 0 && insn[w].imm_fixup) handler_report(out, insn[w].fixup_address, seen, seen_count);
                }
                break;
            }
        }
    }
}

static int SR_list_handlers(const char *name)
{
    FILE *out;
    unsigned int index;
    Handler_collect *collects;
    Handler_wrapper wrappers[64];
    size_t wrapper_count = 0, seen_count = 0;
    uint_fast32_t seen[1024];

    out = fopen(name, "wt");
    if (out == NULL)
    {
        fprintf(stderr, "Error: cannot create %s\n", name);
        return 1;
    }
    collects = (Handler_collect *) calloc(num_sections, sizeof(Handler_collect));
    if (collects == NULL) { fclose(out); return 1; }

    for (index = 0; index < num_sections; index++)
    {
        if (section[index].type != ST_CODE) continue;
        collects[index].Entry = index;
        section_output_list_ForEach(index, &handler_collect_insn, &collects[index]);
    }
    // the wrappers are found in every section before the calls of any are looked at
    for (index = 0; index < num_sections; index++)
    {
        if (section[index].type != ST_CODE) continue;
        handler_scan_section(section[index].start, collects[index].insn, collects[index].count, out, seen, &seen_count, wrappers, &wrapper_count);
    }
    for (index = 0; index < num_sections; index++)
    {
        if (section[index].type != ST_CODE) continue;
        handler_scan_calls(collects[index].insn, collects[index].count, wrappers, wrapper_count, out, seen, &seen_count);
        free(collects[index].insn);
    }
    free(collects);
    fclose(out);
    return 0;
}


/* An address of fixup_interpret_as_code.sci that an instruction reads or
 * writes as memory ("mov ax,[ebx+table]"; lea, which only takes the address,
 * aside) is a table, not code: SR translates it as a procedure, as the list
 * says, and the program's copy of the table then holds other bytes.  Only a
 * warning: SR's output stays as the list asks. */
static void SR_check_code_fixup_as_memory(output_data *output, void *data)
{
    const unsigned int Entry = (unsigned int)(uintptr_t) data;
    fixup_data *fixup;
    ud_t u;
    unsigned int op;
    uint_fast32_t SecNum, RelAdr;
    char label[32], where[32];

    if (output->type != 2) return;
    // only an instruction with a fixup: a displacement that is an address
    fixup = section_fixup_list_FindEntryEqualOrHigher(Entry, output->ofs);
    if (fixup == NULL || fixup->sofs >= output->ofs + output->len) return;

    SR_ud_init(&u, SR_UD_MODE);
    SR_ud_set_input(&u, &(section[Entry].adr[output->ofs]), section[Entry].size - output->ofs, section[Entry].start + output->ofs);
    if (SR_ud_decode(&u) == 0 || u.mnemonic == UD_Ilea) return;

    for (op = 0; op < 3; op++)
    {
        if (u.operand[op].type != UD_OP_MEM || u.operand[op].offset != 32) continue;
        if (!SR_get_section_reladr(u.operand[op].lval.udword, &SecNum, &RelAdr)) continue;
        if (section[SecNum].type != ST_CODE || !section_code_list_CanFindEntryEqual(SecNum, RelAdr)) continue;

        SR_get_label(label, u.operand[op].lval.udword);
        SR_get_label(where, section[Entry].start + output->ofs);
        fprintf(stderr, "Warning: %s is in fixup_interpret_as_code.sci, but %s reads or writes it as memory: a table, not code?\n", label, where);
    }
}

/* Tables in code that an instruction indexes from an address that is not their start (MSVC's
 * memcpy and memmove):
 * - from 1: the table's address minus the size of an entry (jmp dword [eax*4+LeadUpVec-4]). With
 *   the table right after code, that address is inside the last instruction before it, which has
 *   no label and no bytes among the data. Its label is the start of the data after the
 *   instruction, displaced back to the address;
 * - by a negative index from its end (jmp dword [ecx*4+UnwindDownVec+28]). With code right after
 *   the table, the address is the start of an instruction: the label of a procedure, not of the
 *   table. For a memory operand with an index register, its label is the last data before the
 *   instruction, displaced forward to the address.
 * Both as a line of displaced_labels.sci does it: the bytes read are the table's */
static int SR_fixup_is_indexed_operand(unsigned int Entry, const output_data *source, uint_fast32_t address)
{
    ud_t u;
    unsigned int op;

    SR_ud_init(&u, SR_UD_MODE);
    SR_ud_set_input(&u, &(section[Entry].adr[source->ofs]), source->len + 1, section[Entry].start + source->ofs);
    if (SR_ud_decode(&u) == 0 || u.mnemonic == UD_Ilea) return 0;

    for (op = 0; op < 3; op++)
    {
        if (u.operand[op].type == UD_OP_MEM && u.operand[op].index != UD_NONE &&
            u.operand[op].offset == 32 && (uint_fast32_t) u.operand[op].lval.udword == address)
        {
            return 1;
        }
    }

    return 0;
}

static void SR_displace_fixup_into_code(fixup_data *fixup, void *data)
{
    const unsigned int Entry = (unsigned int)(uintptr_t) data;
    output_data *source, *target, *next;
    uint_fast32_t end;
    int *label_value;
    char label[32], where[32];

    if (fixup->type != FT_NORMAL || fixup->tofs < 0) return;
    if (section[fixup->tsec].type != ST_CODE) return;
    // a fixup in an instruction: one in data is written before the code is known
    source = section_output_list_FindEntryEqualOrLower(Entry, fixup->sofs);
    if (source == NULL || source->type != OT_INSTRUCTION || fixup->sofs > source->ofs + source->len) return;
    if (section_label_list_FindEntryEqual(fixup->tsec, fixup->tofs) != NULL) return;
    if (SR_smc_find(fixup->tsec, (uint_fast32_t) fixup->tofs) != NULL) return;

    target = section_output_list_FindEntryEqualOrLower(fixup->tsec, fixup->tofs);
    if (target == NULL || target->type != OT_INSTRUCTION) return;

    if (target->ofs == (uint_fast32_t) fixup->tofs)
    {
        // the end of a table that code follows
        if (fixup->tofs == 0) return;
        next = section_output_list_FindEntryEqualOrLower(fixup->tsec, fixup->tofs - 1);
        if (next == NULL || next->type == OT_INSTRUCTION || next->ofs + next->len + 1 != (uint_fast32_t) fixup->tofs) return;
        if (!SR_fixup_is_indexed_operand(Entry, source, section[fixup->tsec].start + fixup->tofs)) return;

        label_value = section_label_list_Insert(fixup->tsec, fixup->tofs);
        if (label_value == NULL) return;
        *label_value = -1;

        SR_get_label(label, section[fixup->tsec].start + fixup->tofs);
        SR_get_label(where, section[Entry].start + source->ofs);
        fprintf(stderr, "Note: %s of %s is an instruction after data, indexed: the end of a table, a displaced label\n", label, where);
        return;
    }

    end = target->ofs + target->len + 1;
    if ((uint_fast32_t) fixup->tofs >= end) return;
    next = section_output_list_FindEntryEqual(fixup->tsec, end);
    if (next == NULL || next->type == OT_INSTRUCTION) return;

    label_value = section_label_list_Insert(fixup->tsec, fixup->tofs);
    if (label_value == NULL) return;
    *label_value = (int)(end - fixup->tofs);

    SR_get_label(label, section[fixup->tsec].start + fixup->tofs);
    SR_get_label(where, section[Entry].start + source->ofs);
    fprintf(stderr, "Note: %s of %s is inside an instruction, the data after it starts %i bytes later: a displaced label\n", label, where, *label_value);
}

/* self_modifying_code (SR.cfg): the instructions whose bytes after the first a
 * fixup points to.  The program writes an operand of such an instruction (an
 * immediate or a displacement, patched before an inner loop runs); SR gives each
 * one a copy in the data segment smc (smc_<address>), the fixups name the copy
 * and the instruction reads the patched operand from it. */
static uint_fast32_t smc_capacity;

/* the instruction of smc_list that holds RelAdr (its first byte or a later one), or NULL */
const smc_data *SR_smc_find(uint_fast32_t SecNum, uint_fast32_t RelAdr)
{
    uint_fast32_t lo, hi, mid;
    const smc_data *smc;

    lo = 0;
    hi = smc_count;
    while (lo < hi)
    {
        mid = (lo + hi) / 2;
        smc = &(smc_list[mid]);
        if (smc->sec < SecNum || (smc->sec == SecNum && smc->ofs + smc->len <= RelAdr)) lo = mid + 1;
        else if (smc->sec > SecNum || smc->ofs > RelAdr) hi = mid;
        else return smc;
    }
    return NULL;
}

static void SR_smc_collect_fixup(fixup_data *fixup, void *data)
{
    output_data *output;
    uint_fast32_t i, tofs;

    (void) data;
    if (fixup->type != FT_NORMAL || fixup->tofs < 0 || section[fixup->tsec].type != ST_CODE) return;
    tofs = (uint_fast32_t) fixup->tofs;

    output = section_output_list_FindEntryEqualOrLower(fixup->tsec, tofs);
    if (output == NULL || output->type != OT_INSTRUCTION || output->ofs == tofs || tofs > output->ofs + output->len) return;

    for (i = 0; i < smc_count; i++)
    {
        if (smc_list[i].sec == fixup->tsec && smc_list[i].ofs == output->ofs) break;
    }
    if (i == smc_count)
    {
        if (smc_count == smc_capacity)
        {
            smc_data *list;

            smc_capacity = (smc_capacity)?(2 * smc_capacity):64;
            list = (smc_data *) realloc(smc_list, smc_capacity * sizeof(smc_data));
            if (list == NULL) return;
            smc_list = list;
        }
        smc_list[i].sec = fixup->tsec;
        smc_list[i].ofs = output->ofs;
        smc_list[i].len = output->len + 1;
        smc_list[i].written = 0;
        smc_count++;
    }
    smc_list[i].written |= 1u << (tofs - output->ofs);
}

static int SR_smc_compare(const void *a, const void *b)
{
    const smc_data *x = (const smc_data *) a, *y = (const smc_data *) b;

    if (x->sec != y->sec) return (x->sec < y->sec)?-1:1;
    if (x->ofs != y->ofs) return (x->ofs < y->ofs)?-1:1;
    return 0;
}

/* a pointer of the data (daddr, made before the code was known) to a written operand names its copy */
static void SR_smc_fix_data_pointer(fixup_data *fixup, void *data)
{
    const unsigned int Entry = (unsigned int)(uintptr_t) data;
    const smc_data *smc;
    output_data *output;
    char cbuf[64];

    if (fixup->type != FT_NORMAL || fixup->tofs < 0) return;
    smc = SR_smc_find(fixup->tsec, (uint_fast32_t) fixup->tofs);
    if (smc == NULL || smc->ofs == (uint_fast32_t) fixup->tofs) return;

    output = section_output_list_FindEntryEqual(Entry, fixup->sofs);
    if (output == NULL || output->type != OT_OFFSET) return;

    sprintf(cbuf, "daddr smc_%X%+i", (unsigned int)(section[smc->sec].start + smc->ofs), (int)(fixup->tofs - smc->ofs));
    free(output->str);
    output->str = strdup(cbuf);
}

static void SR_smc_collect(void)
{
    unsigned int index;
    uint_fast32_t i;
    char label[32];

    for (index = 0; index < num_sections; index++)
    {
        section_fixup_list_ForEach(index, &SR_smc_collect_fixup, NULL);
    }
    if (smc_count == 0) return;

    qsort(smc_list, smc_count, sizeof(smc_data), &SR_smc_compare);

    for (index = 0; index < num_sections; index++)
    {
        section_fixup_list_ForEach(index, &SR_smc_fix_data_pointer, (void *)(uintptr_t) index);
    }

    for (i = 0; i < smc_count; i++)
    {
        SR_get_label(label, section[smc_list[i].sec].start + smc_list[i].ofs);
        fprintf(stderr, "Self-modifying code: %s, bytes 0x%x written\n", label, (unsigned int) smc_list[i].written);
    }
}

int SR_full_disassembly(void)
{
    unsigned int index;
    int finished, ret;
    uint_fast32_t offset;
    replace_data *replace;
    output_data *output;
    region_data *region;
    Entry_region ER;
    Word_t entry_index;




    if (platform_dos)
    {
        replace = section_replace_list_FindEntryEqualOrLower(ESPObjectNum, ESP - 1);
        if ((replace == NULL) || (replace->ofs + replace->length < ESP))
        {
            if (section_alias_list_FindEntryEqual(ESPObjectNum, ESP) == NULL)
            {
                section_alias_list_Insert(ESPObjectNum, ESP, "stack_start");
            }
        }
    }

    for (index = 0; index < num_sections; index++)
    {
        section_ignored_list_ForEach(index, &SR_disassemble_ignore_instructions, (void *)(uintptr_t) index);
        section_replace_list_ForEach(index, &SR_disassemble_replace_instructions, (void *)(uintptr_t) index);
    }

    ret = init_udis86_dep();

    if (ret) return ret;

    finished = 0;

    while (!finished)
    {
        finished = 1;

        for (index = 0; index < num_sections; index++)
        {
            // process only code segments
            if (section[index].type != ST_CODE) continue;

            while (section_entry_list_FindFirstIndex(index, &entry_index))
            {
                finished = 0;

                offset = (uint_fast32_t)entry_index;
                section_entry_list_Delete(index, entry_index);

                ret = real_mode ? SR_disassemble_offset_real16(index, offset) : SR_disassemble_offset_win32(index, offset);

                if (ret) return ret;
            }
        }

        // a real-mode input: the far pointers of its data to the code found so far
        if (finished && real_mode && SR_real_mode_far_pointer_entries() != 0) finished = 0;
        // then the procedures no pointer names
        if (finished && real_mode && SR_real_mode_prologue_entries() != 0) finished = 0;
        // the code addresses a guest address jump moves code pointers to (guest_address_jumps.sci)
        if (finished && !real_mode)
        {
            ret = SR_guest_address_offset_entries();
            if (ret < 0) return 1;
            if (ret != 0) finished = 0;
        }
    }
    if (real_mode && getenv("SR_REAL16_TRACE") != NULL)
    {
        uint_fast32_t seg;
        fprintf(stderr, "real16: code segments:");
        for (seg = 0; seg < 0x10000; seg++) if (SR_seg_base(seg) != 0xffffffffu && SR_real_mode_cs(SR_seg_base(seg)) == seg) fprintf(stderr, " %04X", (unsigned int)seg);
        fprintf(stderr, "\n");
    }

    if (list_handlers)
    {
        ret = SR_list_handlers(handlers_name);
        if (ret) return ret;
    }

    for (index = 0; index < num_sections; index++)
    {
        if (section[index].type != ST_CODE) continue;
        section_output_list_ForEach(index, &SR_check_code_fixup_as_memory, (void *)(uintptr_t) index);
    }

    if (self_modifying_code)
    {
        SR_smc_collect();
    }
    // 16-bit code: the program's writes into its code through [cs:disp] (always: they are
    // unambiguous, unlike the fixups self_modifying_code goes by)
    if (real_mode)
    {
        SR_real16_smc_collect();
    }

    // the address of a table indexed from 1 that is inside the instruction before the table
    if (!real_mode)
    {
        for (index = 0; index < num_sections; index++)
        {
            if (section[index].type != ST_CODE) continue;
            section_fixup_list_ForEach(index, &SR_displace_fixup_into_code, (void *)(uintptr_t) index);
        }
    }

    // align code and data in code segments
    for (index = 0; index < num_sections; index++)
    {
        // process only code segments
        if (section[index].type != ST_CODE) continue;

        ER.Entry = index;
        ER.begin_ofs = 0;
        ER.isregion = 2;

        section_output_list_ForEach(index, &SR_disassemble_create_aligns_code, (void *) &ER);

        ER.Entry = index;
        ER.isregion = -1;

        section_output_list_ForEach(index, &SR_disassemble_create_aligns_data, (void *) &ER);
    }

    // the data an instruction replacement names (loc_X in its text) gets a label
    for (index = 0; index < num_sections; index++)
    {
        section_replace_list_ForEach(index, &SR_label_replacement_data, NULL);

        ER.Entry = index;
        ER.isregion = 0;
        section_replace_list_ForEach(index, &SR_check_replacement_table, (void *) &ER);
        if (ER.isregion) return 3;
    }

    // create regions from bounds
    for (index = 0; index < num_sections; index++)
    {
        // process only code segments
        if (section[index].type != ST_CODE) continue;

        ER.Entry = index;
        ER.isregion = 0;

        section_bound_list_ForEach(index, &SR_disassemble_create_regions, (void *) &ER);
        if (ER.isregion)
        {
            output = section_output_list_FindEntryLast(index);

            if (output != NULL)
            {
                section_region_list_Insert(index, ER.begin_ofs, output->ofs);
            }
        }
    }


    // flags that regions read before they write them
    for (index = 0; index < num_sections; index++)
    {
        if (section[index].type != ST_CODE) continue;

        ret = SR_llasm_propagate_flags(index);
        if (ret) return ret;
    }

    // process regions
    for (index = 0; index < num_sections; index++)
    {
        // process only code segments
        if (section[index].type != ST_CODE) continue;

        region = section_region_list_FindEntryFirst(index);
        //region = section_region_list_FindEntryLast(index);

        while (region != NULL)
        {
            replace = section_replace_list_FindEntryEqual(index, region->begin_ofs);

            if (replace == NULL)
            {
                ret = SR_disassemble_region_llasm(index, region);

                if (ret) return ret;
            }

            region = section_region_list_FindEntryHigher(index, region->begin_ofs);
            /*if (region->begin_ofs != 0)
            {
                region = section_region_list_FindEntryLower(index, region->begin_ofs);
            }
            else
            {
                region = NULL;
            }*/
        }
    }

    return 0;
}

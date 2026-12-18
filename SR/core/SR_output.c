/**
 *
 *  Copyright (C) 2016-2026 Roman Pauer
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
#include <string.h>
#include "SR_defs.h"
#include "SR_vars.h"

typedef struct _Entry_FILE_ {
    uint_fast32_t Entry;
    FILE *fout;
    int proc_open, proc_tcall;
} Entry_FILE;

typedef struct _Entry_Proc_ {
    uint_fast32_t Entry;
    const char *ProcName;
    int is_used;
} Entry_Proc;



// another section starts at the end of section Entry
static int SR_section_starts_at_end(uint_fast32_t Entry)
{
    uint_fast32_t sec, reladr;

    return SR_get_section_reladr(section[Entry].start + section[Entry].size, &sec, &reladr) && (sec != Entry);
}

static void SR_write_output_line(output_data *item, void *data)
{
    char cbuf[16];

#define DATA ((Entry_FILE *) data)

    if ( (item->str != NULL) || (item->type <= 0) || (item->type == OT_NONE))
    {
        if (item->type == OT_INSTRUCTION)
        {
            return;
        }

        // the data of a code section is written without the instructions between its pieces: a piece
        // starts where its address is modulo 4, so a "dalign 4" in it (a table's label) adds nothing
        // and the piece stays one run of bytes (a table read from an address before its label, or
        // across its end, reads the bytes it reads in the original)
        if ( !real_mode && (section[DATA->Entry].type == ST_CODE) && (item->type != OT_NONE) && (item->align <= 4) )
        {
            output_data *previous;

            previous = (item->ofs != 0) ? section_output_list_FindEntryLower(DATA->Entry, item->ofs) : NULL;
            if ( (item->ofs == 0) || ((previous != NULL) && (previous->type == OT_INSTRUCTION)) )
            {
                uint_fast32_t pad;

                fprintf(DATA->fout, "dalign 4\n");
                for (pad = 0; pad < ((section[DATA->Entry].start + item->ofs) & 3); pad++)
                {
                    fprintf(DATA->fout, "db 0\n");
                }
                item->align = 0;
            }
        }

        if ( item->align != 0 )
        {
            fprintf(DATA->fout, "dalign %i\n", item->align);
        }

        // a label that lies exactly at the end of a section belongs to the
        // section that starts there, if one does (e.g. a bss label at the split
        // of .data), and is not emitted here as well; at an end where no section
        // starts (an LE object's end) it is emitted
        if ( (item->ofs == 0) ||
             ((item->has_label != 0) && ((item->ofs < section[DATA->Entry].size) || !SR_section_starts_at_end(DATA->Entry))) )
        {
            alias_data *alias;

            alias = section_alias_list_FindEntryEqual(DATA->Entry, item->ofs);

            if (alias != NULL)
            {
                fprintf(DATA->fout, "dlabel %s global\n", alias->proc);
                fprintf(DATA->fout, "dlabel _%s global\n", alias->proc);
            }
            else
            {
                export_data *export;

                export = section_export_list_FindEntryEqual1(DATA->Entry, item->ofs);
                while ((export != NULL) && (export->name[0] != 0))
                {
                    fprintf(DATA->fout, "dlabel %s global\n", (export->internal != NULL)?export->internal:export->name);
                    fprintf(DATA->fout, "dlabel _%s global\n", (export->internal != NULL)?export->internal:export->name);
                    export = export->next;
                };
            }

            SR_get_label(cbuf, section[DATA->Entry].start + item->ofs);
            if ((alias == NULL) || strcmp(cbuf, alias->proc))
            {
                fprintf(DATA->fout, "dlabel %s\n", cbuf);
            }
            if (add_tracing_to_code && item->type == OT_INSTRUCTION)
            {
                fprintf(DATA->fout, "TRACE_LABEL 0x%x\n", (unsigned int)(section[DATA->Entry].start + item->ofs));
            }
        }

        if (item->str != NULL)
        {
            fprintf(DATA->fout, "%s\n", item->str);
        }
        else
        {
            if (item->type == OT_UNKNOWN)
            {
                fprintf(DATA->fout, "db %i\n", section[DATA->Entry].adr[item->ofs]);
            }
            else if (item->type != OT_NONE)
            {
                fprintf(DATA->fout, "dskip 1\n");
            }
        }
    }

#undef DATA
}


static void SR_write_mark_data_imports(fixup_data *item, void *data)
{
    extrn_data *extrn;
    output_data *output;

    if (item->type == FT_SEGMENT || item->type == FT_IMAGEBASE || item->type == FT_16BITOFS) return;

    extrn = section_extrn_list_FindEntryEqual(item->tsec, item->tofs);
    if (extrn == NULL) return;

    // an address of an import kept as data (a pointer in a table) is output
    // as the import's name, which then has to be declared; an instruction
    // marks the imports it uses when it is disassembled
    output = section_output_list_FindEntryEqual((uintptr_t) data, item->sofs);
    if ((output != NULL) && (output->type == OT_OFFSET) && (output->str != NULL))
    {
        extrn->is_used = 1;
    }
}

void SR_write_import_is_used(extrn_data *extrn, void *data)
{
#define DATA ((Entry_Proc *) data)

    if (DATA->is_used) return;

    if (!extrn->is_used) return;
    if (extrn->altaction != NULL) return;

    if (strcmp(extrn->proc, DATA->ProcName) == 0)
    {
        DATA->is_used = 1;
    }

#undef DATA
}

static void SR_write_output_import(import_data *item, void *data)
{
#define DATA ((Entry_FILE *) data)

    // is import used ?

    Entry_Proc EP;

    EP.ProcName = item->ProcName;
    EP.is_used = 0;
    for (EP.Entry = 0; EP.Entry < num_sections; EP.Entry++)
    {
        section_extrn_list_ForEach(EP.Entry, &SR_write_import_is_used, (void *)&EP);

        if (EP.is_used) break;
    }

    if (!EP.is_used) return;


    fprintf(DATA->fout, "proc %s external\n", item->ProcName);

#undef DATA
}



static void SR_write_llasm_output_hasdata(output_data *item, void *data)
{
#define HAS_DATA (*((uint_fast32_t *) data))

    if (HAS_DATA) return;
    if (item->type == OT_INSTRUCTION) return;
    if (item->type == OT_NONE) return;

    HAS_DATA = 1;

#undef HAS_DATA
}

static void SR_write_llasm_output_function(output_data *item, void *data)
{
    char cbuf[16], *export_name;

#define DATA ((Entry_FILE *) data)

    if (item->type == OT_INSTRUCTION)
    {
        if (item->has_label != 0)
        {
            alias_data *alias;
            export_data *export;

            SR_get_label(cbuf, section[DATA->Entry].start + item->ofs);

            alias = section_alias_list_FindEntryEqual(DATA->Entry, item->ofs);

            if (alias != NULL)
            {
                fprintf(DATA->fout, "define %s %s\n", cbuf, alias->proc);
            }
            else
            {
                export = section_export_list_FindEntryEqual1(DATA->Entry, item->ofs);

                if ((export != NULL) && (export->name[0] != 0))
                {
                    export_name = (export->internal != NULL)?export->internal:export->name;

                    fprintf(DATA->fout, "define %s %s\n", cbuf, export_name);

                    export = export->next;
                    while ((export != NULL) && (export->name[0] != 0))
                    {
                        fprintf(DATA->fout, "define %s %s\n", (export->internal != NULL)?export->internal:export->name, export_name);
                        fprintf(DATA->fout, "define c_%s c_%s\n", (export->internal != NULL)?export->internal:export->name, export_name);

                        export = export->next;
                    };
                }
            }
        }
    }

#undef DATA
}

// the first word of the last line of code in str (not blank, not a comment), and its length
static int SR_llasm_last_word(const char *str, const char **word)
{
    const char *begin, *end, *pos;
    int len;

    end = str + strlen(str);
    while (end != str)
    {
        begin = end;
        while ((begin != str) && (begin[-1] != '\n'))
        {
            begin--;
        }

        pos = begin;
        while ((pos != end) && (*pos == ' ' || *pos == '\t'))
        {
            pos++;
        }

        if ((pos != end) && (*pos != ';'))
        {
            len = 0;
            while ((pos + len != end) && (pos[len] != ' ' && pos[len] != '\t' && pos[len] != ';'))
            {
                len++;
            }

            *word = pos;
            return len;
        }

        end = (begin != str) ? begin - 1 : str;
    }

    *word = str;
    return 0;
}

// the first word of the line at str, 0 if it is blank or a comment
static int SR_llasm_line_word(const char *str, const char **word)
{
    int len;

    while (*str == ' ' || *str == '\t')
    {
        str++;
    }

    len = 0;
    while ((str[len] != 0) && (str[len] != '\n') && (str[len] != ' ') && (str[len] != '\t') && (str[len] != ';'))
    {
        len++;
    }

    *word = str;
    return len;
}

// whether a proc is open after the lines of str: they can open and close procs themselves
// (a replaced instruction's code); *code tells whether str has any code, *starts_proc
// whether its first line of code opens a proc
static int SR_llasm_scan_procs(const char *str, int proc_open, int *code, int *starts_proc)
{
    const char *word;
    int len;

    *code = 0;
    *starts_proc = 0;

    while (*str != 0)
    {
        len = SR_llasm_line_word(str, &word);
        if (len != 0)
        {
            if ((len == 4) && (strncmp(word, "proc", 4) == 0))
            {
                if (!*code) *starts_proc = 1;
                proc_open = 1;
            }
            else if ((len == 4) && (strncmp(word, "endp", 4) == 0))
            {
                proc_open = 0;
            }
            *code = 1;
        }

        while ((*str != 0) && (*str != '\n'))
        {
            str++;
        }
        if (*str == '\n')
        {
            str++;
        }
    }

    return proc_open;
}

// 16-bit code that no region translated (its region was cut short: overlapping
// code): the text is still the x86 instruction (a translated one starts with
// its comment, a replacement is llasm)
static int SR_real16_untranslated(uint_fast32_t Entry, const output_data *item)
{
    if (!real_mode || item->type != OT_INSTRUCTION) return 0;
    if (item->str == NULL) return 1;
    if (item->str[0] == ';' || strchr(item->str, '\n') != NULL) return 0;
    return section_replace_list_FindEntryEqual(Entry, item->ofs) == NULL;
}

// the runtime finds the code at the address: a procedure, or its interpreter runs the original bytes
static void SR_write_real16_dispatch(FILE *fout, uint_fast32_t address)
{
    fprintf(fout, "mov tmp1, 0x%x\ncall x86_dispatch16 $, tmp1\ntcall tmp0\n", (unsigned int)address);
}

// a real-mode input: the addresses of the procedures written (REAL16_PROCS) and
// of the labels the code jumps to (REAL16_JUMPS)
enum { REAL16_PROCS, REAL16_JUMPS, REAL16_LISTS };

static struct {
    uint_fast32_t *address;
    size_t count, size;
} real16_labels[REAL16_LISTS];
static int real16_labels_failed;

static void SR_real16_add_label(int list, uint_fast32_t address)
{
    if (!real_mode) return;

    if (real16_labels[list].count == real16_labels[list].size)
    {
        size_t size = real16_labels[list].size * 2 + 1024;
        uint_fast32_t *grown = (uint_fast32_t *) realloc(real16_labels[list].address, size * sizeof(uint_fast32_t));

        if (grown == NULL)
        {
            real16_labels_failed = 1;
            return;
        }
        real16_labels[list].address = grown;
        real16_labels[list].size = size;
    }
    real16_labels[list].address[real16_labels[list].count++] = address;
}

// the procedures that the code opens itself (a replacement), and its jumps
static void SR_real16_collect_labels(output_data *item, void *data)
{
    const char *line, *end, *label, *word;
    char *after;
    uint_fast32_t address;
    int len, list;

    (void) data;

    if (item->type != OT_INSTRUCTION || item->str == NULL) return;

    for (line = item->str; *line != 0; line = (*end != 0) ? end + 1 : end)
    {
        end = line + strcspn(line, "\n");
        len = SR_llasm_line_word(line, &word);
        if (len == 4 && strncmp(word, "proc", 4) == 0) list = REAL16_PROCS;
        else if ((len == 5 && strncmp(word, "tcall", 5) == 0) ||
                 (len == 7 && strncmp(word, "ctcallz", 7) == 0) ||
                 (len == 8 && strncmp(word, "ctcallnz", 8) == 0)) list = REAL16_JUMPS;
        else continue;

        label = strstr(word, "loc_");
        if (label == NULL || label >= end) continue;

        address = strtoul(label + 4, &after, 16);
        if (after == label + 4 || *after == '_') continue;
        SR_real16_add_label(list, address);
    }
}

static int SR_compare_address(const void *a, const void *b)
{
    const uint_fast32_t x = *(const uint_fast32_t *) a, y = *(const uint_fast32_t *) b;

    return (x > y) - (x < y);
}

// a jump to an address that has no procedure (the middle of an instruction, or
// outside of the image): a procedure that leaves it to the runtime. After the code is written
static int SR_write_real16_missing(FILE *fout)
{
    uint_fast32_t address;
    unsigned int Entry;
    size_t index;
    int list;
    char cLabel[32];

    for (Entry = 0; Entry < num_sections; Entry++)
    {
        if (section[Entry].type == ST_CODE) section_output_list_ForEach(Entry, &SR_real16_collect_labels, NULL);
    }

    if (real16_labels_failed)
    {
        fprintf(stderr, "Error: not enough memory - labels of the real-mode code\n");
    }
    else
    {
        for (list = 0; list < REAL16_LISTS; list++)
        {
            if (real16_labels[list].count != 0) qsort(real16_labels[list].address, real16_labels[list].count, sizeof(uint_fast32_t), &SR_compare_address);
        }

        for (index = 0; index < real16_labels[REAL16_JUMPS].count; index++)
        {
            address = real16_labels[REAL16_JUMPS].address[index];
            if (index != 0 && address == real16_labels[REAL16_JUMPS].address[index - 1]) continue;
            if (real16_labels[REAL16_PROCS].count != 0 &&
                bsearch(&address, real16_labels[REAL16_PROCS].address, real16_labels[REAL16_PROCS].count, sizeof(uint_fast32_t), &SR_compare_address) != NULL) continue;

            SR_get_label(cLabel, address);
            fprintf(stderr, "Warning: no code for %s, which the program jumps to: left to the runtime\n", cLabel);
            fprintf(fout, "\nproc %s\n", cLabel);
            SR_write_real16_dispatch(fout, address);
            fprintf(fout, "endp\n");
        }
    }

    for (list = 0; list < REAL16_LISTS; list++)
    {
        free(real16_labels[list].address);
    }
    memset(real16_labels, 0, sizeof(real16_labels));

    return real16_labels_failed;
}

static void SR_write_llasm_output_line(output_data *item, void *data)
{
    char cbuf[16];
    const char *word;
    int len, code, starts_proc;

#define DATA ((Entry_FILE *) data)

    if (item->type == OT_INSTRUCTION && SR_real16_untranslated(DATA->Entry, item))
    {
        uint_fast32_t address = section[DATA->Entry].start + item->ofs;

        fprintf(stderr, "Warning: untranslated instruction - 0x%x - %s\n", (unsigned int)address, (item->str != NULL) ? item->str : "?");

        SR_get_label(cbuf, address);
        if (item->has_label != 0)
        {
            if (DATA->proc_open)
            {
                if (!DATA->proc_tcall) fprintf(DATA->fout, "tcall %s\n", cbuf);
                fprintf(DATA->fout, "endp\n\n");
            }
            fprintf(DATA->fout, "proc %s\n", cbuf);
            SR_real16_add_label(REAL16_PROCS, address);
        }
        fprintf(DATA->fout, "; %s\n", (item->str != NULL) ? item->str : "?");
        if (item->has_label != 0 || (DATA->proc_open && !DATA->proc_tcall))
        {
            SR_write_real16_dispatch(DATA->fout, address);
            fprintf(DATA->fout, "endp\n\n");
            DATA->proc_open = 0;
            DATA->proc_tcall = 0;
        }
    }
    else if (item->type == OT_INSTRUCTION)
    {
        SR_llasm_scan_procs(item->str, 0, &code, &starts_proc);

        // a label starts a proc; so does code no translation reached (a
        // replaced instruction that no jump leads to), unless it is only a
        // comment or opens a proc itself
        if ((item->has_label != 0) || (!DATA->proc_open && code && !starts_proc))
        {
            alias_data *alias;
            export_data *export;

            SR_get_label(cbuf, section[DATA->Entry].start + item->ofs);
            SR_real16_add_label(REAL16_PROCS, section[DATA->Entry].start + item->ofs);

            // the translator closes a proc only before the labels it knows about:
            // a label made by a fixup during translation, or one after a replaced
            // instruction (the llasm translator skips replacements), leaves it open
            if (DATA->proc_open)
            {
                if (!DATA->proc_tcall)
                {
                    fprintf(DATA->fout, "tcall %s\n", cbuf);
                }

                fprintf(DATA->fout, "endp\n\n");
            }

            alias = section_alias_list_FindEntryEqual(DATA->Entry, item->ofs);
            if (alias != NULL)
            {
                fprintf(DATA->fout, "proc %s global c_%s\n", alias->proc, alias->proc);
            }
            else
            {
                export = section_export_list_FindEntryEqual1(DATA->Entry, item->ofs);
                if ((export != NULL) && (export->name[0] != 0))
                {
                    fprintf(DATA->fout, "proc %s global c_%s\n", (export->internal != NULL)?export->internal:export->name, (export->internal != NULL)?export->internal:export->name);
                }
                else
                {
                    fprintf(DATA->fout, "proc %s\n", cbuf);
                }
            }

            DATA->proc_open = 1;
        }

        fprintf(DATA->fout, "%s\n", item->str);

        // the code's own proc and endp lines decide whether a proc is still open
        DATA->proc_open = SR_llasm_scan_procs(item->str, DATA->proc_open, &code, &starts_proc);

        len = SR_llasm_last_word(item->str, &word);
        DATA->proc_tcall = (len == 5) && (strncmp(word, "tcall", 5) == 0);
    }

#undef DATA
}


// a real-mode input: the procedure of every label of the code by its linear
// address, for x86_dispatch16 of the runtime (core/SR_full_llasm_real16.inc):
// a dword of the address and the procedure's address, by address, ended by
// an address of 0xffffffff; in seg_real16_targets.llinc (a seg*.llinc, which the
// SDK's build takes as SR's output)
static void SR_write_real16_target(output_data *item, void *data)
{
    Entry_FILE *EF = (Entry_FILE *) data;
    uint_fast32_t address;
    char cLabel[32];

    if (!item->has_label || item->type != OT_INSTRUCTION) return;
    if (SR_real16_untranslated(EF->Entry, item)) return;

    address = section[EF->Entry].start + item->ofs;
    SR_get_label(cLabel, address);
    fprintf(EF->fout, "db %u\ndb %u\ndb %u\ndb %u\ndaddr %s\n", (unsigned int)(address & 0xff), (unsigned int)((address >> 8) & 0xff),
            (unsigned int)((address >> 16) & 0xff), (unsigned int)((address >> 24) & 0xff), cLabel);
}

static int SR_write_real16_targets(Entry_FILE *EF)
{
    FILE *fmain = EF->fout;

    fprintf(fmain, "\ndatasegment real16_table constant\n");
    fprintf(fmain, "dlabel real16_targets global\n");
    fprintf(fmain, "include seg_real16_targets.llinc\n");
    fprintf(fmain, "db 255 dup 4\ndb 0 dup 4\n");
    fprintf(fmain, "endd\n");

    EF->fout = fopen("seg_real16_targets.llinc", "wt");
    if (EF->fout == NULL) return -1;
    // 0000:0000, the way back to the host
    fprintf(EF->fout, "db 0 dup 4\ndaddr real16_host_return\n");
    for (EF->Entry = 0; EF->Entry < num_sections; EF->Entry++)
    {
        if (section[EF->Entry].type == ST_CODE) section_output_list_ForEach(EF->Entry, &SR_write_real16_target, (void *) EF);
    }
    fclose(EF->fout);
    EF->fout = fmain;
    return 0;
}

int SR_write_output(const char *fname)
{
    Entry_FILE EF;
    int first_data, first_code;



    EF.fout = fopen(fname, "wt");

    if ( EF.fout == NULL ) return -1;

    first_data = 1;
    first_code = 1;

    fprintf(EF.fout, "%s\n", "include llasm.llinc");
    fprintf(EF.fout, "%s\n", "include extern.llinc");
    fprintf(EF.fout, "%s\n", "include macros.llinc");


    // a blank line before the imports of a PE (an LE has no imports, and the DOS line never had it)
    if (!platform_dos)
    {
        fprintf(EF.fout, "\n");
    }
    for (EF.Entry = 0; EF.Entry < num_sections; EF.Entry++)
    {
        section_fixup_list_ForEach(EF.Entry, &SR_write_mark_data_imports, (void *)(uintptr_t) EF.Entry);
    }
    import_list_ForEach(&SR_write_output_import, (void *) &EF);


    for (EF.Entry = 0; EF.Entry < num_sections; EF.Entry++)
    {
        switch (section[EF.Entry].type)
        {
            case ST_CODE:
                {
                    uint_fast32_t has_data;

                    has_data = 0;
                    section_output_list_ForEach(EF.Entry, &SR_write_llasm_output_hasdata, (void *) &has_data);

                    if (!has_data) continue;
                }
                // code_writable (SR.cfg): the program stores into data in its code sections (DOS4GW's flat DS allows it)
                fprintf(EF.fout, "\ndatasegment %s%s\n",
                        (section[EF.Entry].name[0] != '\0') ? section[EF.Entry].name : "unnamed_code",
                        (code_writable)?"":" constant");
                break;
            case ST_DATA:
            case ST_STACK:
                // some PEs have an unnamed section (e.g. stack); llasm needs a name
                fprintf(EF.fout, "\ndatasegment %s\n",
                        (section[EF.Entry].name[0] != '\0') ? section[EF.Entry].name :
                        ((section[EF.Entry].type == ST_STACK) ? "STACK" : "unnamed_data"));
                break;
            case ST_UDATA:
                fprintf(EF.fout, "\ndatasegment %s uninitialized\n",
                        (section[EF.Entry].name[0] != '\0') ? section[EF.Entry].name : "unnamed_bss");
                break;
            case ST_RDATA:
                fprintf(EF.fout, "\ndatasegment %s constant\n",
                        (section[EF.Entry].name[0] != '\0') ? section[EF.Entry].name : "unnamed_rdata");
                break;
            default:
                break;
        }

        // the image base of a PE, for the FT_IMAGEBASE fixups (an LE has none)
        if ((EF.Entry == 0) && !platform_dos)
        {
            fprintf(EF.fout, "dlabel imagebase1000\n");
        }


        if (section[EF.Entry].type == ST_RSRC)
        {
            FILE *fres;
            char *resname, *dotptr;

            resname = (char *) malloc(strlen(fname) + 9);

            strcpy(resname, fname);

            dotptr = strrchr(resname, '.');
            if (dotptr != NULL) *dotptr = 0;
            strcat(resname, ".resdump");

            fres = fopen((char *) &(resname[0]), "wb");

            if ( fres == NULL ) return -1;

            fwrite(section[EF.Entry].adr, 1, section[EF.Entry].size, fres);

            fclose(fres);

            free(resname);
        }
        else if ((section[EF.Entry].type == ST_CODE) ||
                 (section[EF.Entry].type == ST_DATA) ||
                 (section[EF.Entry].type == ST_STACK) ||
                 (section[EF.Entry].type == ST_UDATA) ||
                 (section[EF.Entry].type == ST_RDATA)
                )
        {
            FILE *fmain;
            char incname[20];

            sprintf((char *) &(incname[0]), "seg%.2i_data.llinc", (unsigned int)(EF.Entry + 1));
            fprintf(EF.fout, "include %s\n", (char *) &(incname[0]));
            fprintf(EF.fout, "endd\n");

            fmain = EF.fout;

            EF.fout = fopen((char *) &(incname[0]), "wt");

            if ( EF.fout == NULL ) return -1;

            section_output_list_ForEach(EF.Entry, &SR_write_output_line, (void *) &EF);

            fclose(EF.fout);

            EF.fout = fmain;
        }

        if (first_data && (section[EF.Entry].type == ST_DATA || section[EF.Entry].type == ST_STACK) )
        {
            first_data = 0;

            //fprintf(EF.fout, "%s\n", ".ifdef DEBUG");

            //fprintf(EF.fout, "%s\n", ".endif");
        }
        if (first_code && section[EF.Entry].type == ST_CODE)
        {
            first_code = 0;
            //fprintf(EF.fout, "%s\n", ".ifdef DEBUG");
            //fprintf(EF.fout, "%s\n", ".endif");

        }
    }

    // self_modifying_code (SR.cfg): the copies of the instructions whose operands the program writes
    if (smc_count != 0)
    {
        uint_fast32_t i, j;

        fprintf(EF.fout, "\ndatasegment smc\n");
        for (i = 0; i < smc_count; i++)
        {
            fprintf(EF.fout, "dlabel smc_%X\n", (unsigned int)(section[smc_list[i].sec].start + smc_list[i].ofs));
            for (j = 0; j < smc_list[i].len; j++)
            {
                fprintf(EF.fout, "db %u\n", (unsigned int) section[smc_list[i].sec].adr[smc_list[i].ofs + j]);
            }
        }
        fprintf(EF.fout, "endd\n");
    }



    fprintf(EF.fout, "\n");

    for (EF.Entry = 0; EF.Entry < num_sections; EF.Entry++)
    {
        if (section[EF.Entry].type == ST_CODE)
        {
            section_output_list_ForEach(EF.Entry, &SR_write_llasm_output_function, (void *) &EF);
            fprintf(EF.fout, "\n");
        }
    }

    if (int_stub_used)
    {
        /* int_stub_table (SR.cfg): the stub `int N / ret` whose address the program
         * took last (SR_full_llasm_instr.c, lea): N = its distance from the
         * table / 3 (times the inverse of 3 modulo 2^32, exact for a multiple
         * of 3); the interrupt, then the stub's ret */
        char cbuf[32];

        SR_get_label(cbuf, section[int_stub_section].start + int_stub_offset);
        fprintf(EF.fout, "datasegment sr_int_stub_data\n");
        fprintf(EF.fout, "dlabel sr_int_stub_address\n");
        fprintf(EF.fout, "db 0\ndb 0\ndb 0\ndb 0\n");
        fprintf(EF.fout, "endd\n\n");
        fprintf(EF.fout, "proc sr_int_stub\n");
        fprintf(EF.fout, "load tmp1, sr_int_stub_address, 4\n");
        fprintf(EF.fout, "mov tmp2, %s\n", cbuf);
        fprintf(EF.fout, "sub tmp2, tmp1, tmp2\n");
        fprintf(EF.fout, "mul tmp2, tmp2, 0xaaaaaaab\n");
        fprintf(EF.fout, "call x86_int $, tmp2\n");
        fprintf(EF.fout, "POP tmp1\n");
        fprintf(EF.fout, "tcall tmp1\n");
        fprintf(EF.fout, "endp\n\n");
    }

    if (real_mode)
    {
        if (SR_write_real16_targets(&EF)) return -4;
        // an NE: the selectors and the image of its segments (frontends/ne)
        if (ne_mode && SR_ne_write_output(EF.fout)) return -4;

        // the procedure of 0000:0000: it returns, which ends the chain of tail
        // calls in the native caller of the translated code (the runtime runs
        // the program's code with its return address 0000:0000)
        fprintf(EF.fout, "\nproc real16_host_return\nmov tmp0, 0\nendp\n\n");
    }

    for (EF.Entry = 0; EF.Entry < num_sections; EF.Entry++)
    {
        if (section[EF.Entry].type == ST_CODE)
        {
            FILE *fmain;
            char incname[20];

            sprintf((char *) &(incname[0]), "seg%.2i_code.llinc", (unsigned int)(EF.Entry + 1));

            fprintf(EF.fout, "include %s\n", (char *) &(incname[0]));

            fmain = EF.fout;

            EF.fout = fopen((char *) &(incname[0]), "wt");

            if ( EF.fout == NULL ) return -3;

            EF.proc_open = 0;
            EF.proc_tcall = 0;

            section_output_list_ForEach(EF.Entry, &SR_write_llasm_output_line, (void *) &EF);

            if (EF.proc_open)
            {
                fprintf(stderr, "Warning: proc open at the end of section - %i\n", (int)EF.Entry);
            }

            fclose(EF.fout);

            EF.fout = fmain;
        }
    }

    if (real_mode && SR_write_real16_missing(EF.fout)) return -4;

    fclose(EF.fout);

    return 0;
}


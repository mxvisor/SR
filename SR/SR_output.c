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
#include <string.h>
#include "SR_defs.h"
#include "SR_vars.h"

typedef struct _Entry_FILE_ {
    uint_fast32_t Entry;
    FILE *fout;
    int proc_open, proc_tcall;
} Entry_FILE;


#if (OUTPUT_TYPE != OUT_ORIG && OUTPUT_TYPE != OUT_NATIVE && OUTPUT_TYPE != OUT_LLASM)
static void SR_write_output_alias_global(alias_data *item, void *data)
{
#define DATA ((Entry_FILE *) data)

#if ((OUTPUT_TYPE == OUT_ARM_LINUX) || (OUTPUT_TYPE == OUT_LLASM))
    fprintf(DATA->fout, ".global %s\n", item->proc);
    fprintf(DATA->fout, ".global _%s\n", item->proc);
#else
    fprintf(DATA->fout, "global %s\n", item->proc);
#if (OUTPUT_TYPE != OUT_X64)
    fprintf(DATA->fout, "global _%s\n", item->proc);
#endif
#endif

#undef DATA
}
#endif

#ifdef _CHK_HACK
static void SR_write_output__chk_hack(Word_t Index, void *data)
{
    char cbuf[32];

#define DATA ((Entry_FILE *) data)

#if ((OUTPUT_TYPE == OUT_ARM_LINUX) || (OUTPUT_TYPE == OUT_LLASM))
    fprintf(DATA->fout, "%s\n", ".balign 16, 0");

    SR_get_label(cbuf, section[DATA->Entry].start + Index);
    fprintf(DATA->fout, ".int %s\n", cbuf);
    cbuf[0] = 's';
    cbuf[1] = 'u';
    cbuf[2] = 'b';
    fprintf(DATA->fout, ".asciz \"%s\"\n", cbuf);
#else
    fprintf(DATA->fout, "%s\n", "align 16, db 0");

    SR_get_label(cbuf, section[DATA->Entry].start + Index);
    fprintf(DATA->fout, "dd %s\n", cbuf);
    cbuf[0] = 's';
    cbuf[1] = 'u';
    cbuf[2] = 'b';
    fprintf(DATA->fout, "db '%s',0\n", cbuf);
#endif

#undef DATA
}
#endif

static void SR_write_output_line(output_data *item, void *data)
{
    char cbuf[16];

#define DATA ((Entry_FILE *) data)

    if ( (item->str != NULL) || (item->type <= 0) || (item->type == OT_NONE))
    {
#if (OUTPUT_TYPE == OUT_LLASM)
        if (item->type == OT_INSTRUCTION)
        {
            return;
        }
#endif

        if ( item->align != 0 )
        {
#if (OUTPUT_TYPE == OUT_LLASM)
            fprintf(DATA->fout, "dalign %i\n", item->align);
#elif (OUTPUT_TYPE == OUT_ARM_LINUX)
            fprintf(DATA->fout, ".balign %i%s\n", item->align, ((section[DATA->Entry].type == ST_CODE)?"":", 0"));
#else
            fprintf(DATA->fout, "align %i%s\n", item->align, ((section[DATA->Entry].type == ST_CODE)?"":", db 0"));
#endif
        }

        if ( (item->ofs == 0) || (item->has_label != 0) )
        {
#if (OUTPUT_TYPE != OUT_ORIG && OUTPUT_TYPE != OUT_NATIVE)
            alias_data *alias;

            alias = section_alias_list_FindEntryEqual(DATA->Entry, item->ofs);

            if (alias != NULL)
            {
#if (OUTPUT_TYPE == OUT_LLASM)
                fprintf(DATA->fout, "dlabel %s global\n", alias->proc);
                fprintf(DATA->fout, "dlabel _%s global\n", alias->proc);
#else
                fprintf(DATA->fout, "%s:\n", alias->proc);
#if (OUTPUT_TYPE != OUT_X64)
                fprintf(DATA->fout, "_%s:\n", alias->proc);
#endif
#endif
            }
            SR_get_label(cbuf, section[DATA->Entry].start + item->ofs);
            if ((alias == NULL) || strcmp(cbuf, alias->proc))
            {
#if (OUTPUT_TYPE == OUT_LLASM)
                fprintf(DATA->fout, "dlabel %s\n", cbuf);
#else
                fprintf(DATA->fout, "%s:\n", cbuf);
#endif
            }
#else
            SR_get_label(cbuf, section[DATA->Entry].start + item->ofs);
            fprintf(DATA->fout, "%s:\n", cbuf);
#endif
        }

        if (item->str != NULL)
        {
#ifdef _CHK_HACK
    #if (OUTPUT_TYPE == OUT_NATIVE)
            if ( strcmp(item->str, "call loc_81EBA") == 0)
    #else
        #if ((OUTPUT_TYPE == OUT_ARM_LINUX) || (OUTPUT_TYPE == OUT_LLASM))
            if ( strncmp(item->str, "@call SR___CHK\n", 15) == 0)
        #else
            if ( strcmp(item->str, "call SR___CHK") == 0)
        #endif
    #endif
            {
                section_chk_list_Insert(DATA->Entry, item->ofs - 5);
            }
#endif
            fprintf(DATA->fout, "%s\n", item->str);
        }
        else
        {
            if (item->type == OT_UNKNOWN)
            {
#if (OUTPUT_TYPE == OUT_ARM_LINUX)
                fprintf(DATA->fout, ".byte %i\n", section[DATA->Entry].adr[item->ofs]);
#else
                fprintf(DATA->fout, "db %i\n", section[DATA->Entry].adr[item->ofs]);
#endif
            }
            else if (item->type != OT_NONE)
            {
#if (OUTPUT_TYPE == OUT_LLASM)
                fprintf(DATA->fout, "dskip 1\n");
#elif (OUTPUT_TYPE == OUT_ARM_LINUX)
                fprintf(DATA->fout, ".skip 1\n");
#else
                fprintf(DATA->fout, "resb 1\n");
#endif
            }
        }
    }

#undef DATA
}

#if (OUTPUT_TYPE == OUT_LLASM)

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
    char cbuf[16];

#define DATA ((Entry_FILE *) data)

    if (item->type == OT_INSTRUCTION)
    {
        if (item->has_label != 0)
        {
            alias_data *alias;

            SR_get_label(cbuf, section[DATA->Entry].start + item->ofs);

            alias = section_alias_list_FindEntryEqual(DATA->Entry, item->ofs);

            if (alias != NULL)
            {
                fprintf(DATA->fout, "define %s %s\n", cbuf, alias->proc);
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

static void SR_write_llasm_output_line(output_data *item, void *data)
{
    char cbuf[16];
    const char *word;
    int len, code, starts_proc;

#define DATA ((Entry_FILE *) data)

    if (item->type == OT_INSTRUCTION)
    {
        SR_llasm_scan_procs(item->str, 0, &code, &starts_proc);

        // a label starts a proc; so does code no translation reached (a
        // replaced instruction that no jump leads to), unless it is only a
        // comment or opens a proc itself
        if ((item->has_label != 0) || (!DATA->proc_open && code && !starts_proc))
        {
            alias_data *alias;

            SR_get_label(cbuf, section[DATA->Entry].start + item->ofs);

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
                fprintf(DATA->fout, "proc %s\n", cbuf);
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

#endif

int SR_write_output(const char *fname)
{
    Entry_FILE EF;
#if (OUTPUT_TYPE != OUT_ORIG)
    int first_data, first_code;
#endif

    EF.fout = fopen(fname, "wt");

    if ( EF.fout == NULL ) return -1;

#if (OUTPUT_TYPE != OUT_ORIG)
    first_data = 1;
    first_code = 1;
#endif

#if (OUTPUT_TYPE == OUT_LLASM)
    fprintf(EF.fout, "%s\n", "include llasm.llinc");
    fprintf(EF.fout, "%s\n", "include extern.llinc");
    fprintf(EF.fout, "%s\n", "include macros.llinc");
#elif (OUTPUT_TYPE == OUT_ARM_LINUX)
    fprintf(EF.fout, "%s\n", ".include \"armconf.inc\"");
    fprintf(EF.fout, "%s\n", ".include \"arm.inc\"");
    fprintf(EF.fout, "%s\n", ".include \"arminc.inc\"");
    fprintf(EF.fout, "%s\n", ".include \"misc.inc\"");
    fprintf(EF.fout, "%s\n", ".include \"extern.inc\"");
    fprintf(EF.fout, "%s\n", ".include \"macros.inc\"");
#else
#if (OUTPUT_TYPE == OUT_X64)
    fprintf(EF.fout, "%s\n", "%include \"x64inc.inc\"");
#elif (OUTPUT_TYPE != OUT_ORIG && OUTPUT_TYPE != OUT_NATIVE)
    fprintf(EF.fout, "%s\n", "%include \"x86inc.inc\"");
#endif
    fprintf(EF.fout, "%s\n", "%include \"misc.inc\"");
#if (OUTPUT_TYPE != OUT_ORIG && OUTPUT_TYPE != OUT_NATIVE)
    fprintf(EF.fout, "%s\n", "%include \"extern.inc\"");
    fprintf(EF.fout, "%s\n", "%include \"macros.inc\"");
#endif
#endif

#if (OUTPUT_TYPE == OUT_ORIG || OUTPUT_TYPE == OUT_NATIVE)
    {
        char cbuf[32];

        SR_get_label(cbuf, section[EIPObjectNum].start + EIP);
        fprintf(EF.fout, "global %s\n", cbuf);
    }

#elif (OUTPUT_TYPE != OUT_LLASM)

    for (EF.Entry = 0; EF.Entry < num_sections; EF.Entry++)
    {
        section_alias_list_ForEach(EF.Entry, &SR_write_output_alias_global, (void *) &EF);
    }
#endif


#ifdef _CHK_HACK
    #if (OUTPUT_TYPE == OUT_LLASM)
    #elif (OUTPUT_TYPE == OUT_ARM_LINUX)
        fprintf(EF.fout, "%s\n", ".global procedure_list");
        fprintf(EF.fout, "%s\n", ".global _procedure_list");
    #else
        fprintf(EF.fout, "%s\n", "global procedure_list");
        fprintf(EF.fout, "%s\n", "global _procedure_list");
    #endif
#endif

#if (OUTPUT_TYPE == OUT_X86 || OUTPUT_TYPE == OUT_X64)
    #if (OUTPUT_TYPE == OUT_X64)
        #define ELF_FORMAT "elf64"
    #else
        #define ELF_FORMAT "elf32"
    #endif
    fprintf(EF.fout, "\n%%ifidn __OUTPUT_FORMAT__, " ELF_FORMAT "\n");
    fprintf(EF.fout, "section .note.GNU-stack noalloc noexec nowrite progbits\n");
    fprintf(EF.fout, "%%endif\n");
#elif (OUTPUT_TYPE == OUT_ARM_LINUX)
    fprintf(EF.fout, "\n.section .note.GNU-stack,\"\",%%progbits\n");
#endif

    for (EF.Entry = 0; EF.Entry < num_sections; EF.Entry++)
    {
        switch (section[EF.Entry].type)
        {
#if (OUTPUT_TYPE == OUT_ORIG || OUTPUT_TYPE == OUT_NATIVE)
            case ST_CODE:
                fprintf(EF.fout, "\nsection %s private class=CODE USE32\n", section[EF.Entry].name);
                break;
            case ST_DATA:
            case ST_UDATA:
                fprintf(EF.fout, "\nsection %s private class=DATA USE32\n", section[EF.Entry].name);
                break;
            case ST_STACK:
                fprintf(EF.fout, "\nsection %s stack class=STACK USE32\n", section[EF.Entry].name);
                break;
#elif (OUTPUT_TYPE == OUT_X86 || OUTPUT_TYPE == OUT_X64)
            case ST_CODE:
                fprintf(EF.fout, "\n%%ifidn __OUTPUT_FORMAT__, " ELF_FORMAT "\n");
                fprintf(EF.fout, "section %s progbits alloc exec nowrite align=16\n", section[EF.Entry].name);
                fprintf(EF.fout, "%%else\n");
                fprintf(EF.fout, "section %s code align=16\n", section[EF.Entry].name);
                fprintf(EF.fout, "%%endif\n");
    #if (OUTPUT_TYPE == OUT_X64)
                fprintf(EF.fout, "%%ifidn __OUTPUT_FORMAT__, win64\n");
                fprintf(EF.fout, "section_prolog_%i:\n", (int)EF.Entry);
                fprintf(EF.fout, "SECTION_PROLOG\n");
                fprintf(EF.fout, "%%endif\n");
    #endif
                break;
            case ST_DATA:
            case ST_STACK:
                fprintf(EF.fout, "\n%%ifidn __OUTPUT_FORMAT__, " ELF_FORMAT "\n");
                fprintf(EF.fout, "section %s progbits alloc noexec write align=4\n", section[EF.Entry].name);
                fprintf(EF.fout, "%%else\n");
                fprintf(EF.fout, "section %s data align=4\n", section[EF.Entry].name);
                fprintf(EF.fout, "%%endif\n");
                break;
            case ST_UDATA:
                fprintf(EF.fout, "\n%%ifidn __OUTPUT_FORMAT__, " ELF_FORMAT "\n");
                fprintf(EF.fout, "section %s nobits alloc noexec write align=4\n", section[EF.Entry].name);
                fprintf(EF.fout, "%%else\n");
                fprintf(EF.fout, "section %s bss align=4\n", section[EF.Entry].name);
                fprintf(EF.fout, "%%endif\n");
                break;
#elif (OUTPUT_TYPE == OUT_LLASM)
            case ST_CODE:
                {
                    uint_fast32_t has_data;

                    has_data = 0;
                    section_output_list_ForEach(EF.Entry, &SR_write_llasm_output_hasdata, (void *) &has_data);

                    if (!has_data) continue;
                }
                // code_writable (SR.cfg): the program stores into data in its code sections (DOS4GW's flat DS allows it)
                fprintf(EF.fout, "\ndatasegment %s%s\n", section[EF.Entry].name, (code_writable)?"":" constant");
                break;
            case ST_DATA:
            case ST_STACK:
                fprintf(EF.fout, "\ndatasegment %s\n", section[EF.Entry].name);
                break;
            case ST_UDATA:
                fprintf(EF.fout, "\ndatasegment %s uninitialized\n", section[EF.Entry].name);
                break;
#else
            case ST_CODE:
/*				fprintf(EF.fout, "\n.section %s, \"ax\", %%progbits\n", section[EF.Entry].name);*/
                fprintf(EF.fout, "\n.section %s\n", section[EF.Entry].name);
                break;
            case ST_DATA:
            case ST_STACK:
/*				fprintf(EF.fout, "\n.section %s, \"aw\", %%progbits\n", section[EF.Entry].name);*/
                fprintf(EF.fout, "\n.section %s\n", section[EF.Entry].name);
                break;
            case ST_UDATA:
/*				fprintf(EF.fout, "\n.section %s, \"aw\", %%nobits\n", section[EF.Entry].name);*/
                fprintf(EF.fout, "\n.section %s\n", section[EF.Entry].name);
                break;
#endif
            default:
                break;
        }


        {
            FILE *fmain;
    #if (OUTPUT_TYPE == OUT_LLASM)
            char incname[20];

            sprintf((char *) &(incname[0]), "seg%.2i_data.llinc", (unsigned int)(EF.Entry + 1));
            fprintf(EF.fout, "include %s\n", (char *) &(incname[0]));
            fprintf(EF.fout, "endd\n");
    #else
            char incname[12];

            sprintf((char *) &(incname[0]), "seg%.2i.inc", (unsigned int)(EF.Entry + 1));

        #if ((OUTPUT_TYPE == OUT_ARM_LINUX) || (OUTPUT_TYPE == OUT_LLASM))
            fprintf(EF.fout, ".include \"%s\"\n", (char *) &(incname[0]));
        #else
            fprintf(EF.fout, "%%include \"%s\"\n", (char *) &(incname[0]));
            #if (OUTPUT_TYPE == OUT_X64)
            if (section[EF.Entry].type == ST_CODE)
            {
                fprintf(EF.fout, "%%ifidn __OUTPUT_FORMAT__, win64\n");
                fprintf(EF.fout, "section_end_%i:\n", (int)EF.Entry);
                fprintf(EF.fout, "%%endif\n");
            }
            #endif
        #endif
    #endif

            fmain = EF.fout;

            EF.fout = fopen((char *) &(incname[0]), "wt");

            if ( EF.fout == NULL ) return -1;

            section_output_list_ForEach(EF.Entry, &SR_write_output_line, (void *) &EF);

            fclose(EF.fout);

            EF.fout = fmain;
        }

#if (OUTPUT_TYPE != OUT_ORIG)
        if (first_data && (section[EF.Entry].type == ST_DATA || section[EF.Entry].type == ST_STACK) )
        {
            first_data = 0;

    #if (OUTPUT_TYPE == OUT_LLASM)
            //fprintf(EF.fout, "%s\n", ".ifdef DEBUG");
    #elif (OUTPUT_TYPE == OUT_ARM_LINUX)
            fprintf(EF.fout, "%s\n", ".ifdef DEBUG");
            fprintf(EF.fout, "%s\n", ".include \"data_all.inc\"");
    #elif (OUTPUT_TYPE == OUT_X64)
            //fprintf(EF.fout, "%s\n", "%ifdef DEBUG");
            //fprintf(EF.fout, "%s\n", "%include \"data_all.inc\"");
    #else
            fprintf(EF.fout, "%s\n", "%ifdef DEBUG");
            fprintf(EF.fout, "%s\n", "%include \"data_all.inc\"");
    #endif

#ifdef _CHK_HACK
    #if ((OUTPUT_TYPE == OUT_ARM_LINUX) || (OUTPUT_TYPE == OUT_LLASM))
            fprintf(EF.fout, "%s\n", ".balign 16, 0");
    #else
            fprintf(EF.fout, "%s\n", "align 16, db 0");
    #endif
            fprintf(EF.fout, "%s\n", "procedure_list:");
#if (OUTPUT_TYPE != OUT_X64)
            fprintf(EF.fout, "%s\n", "_procedure_list:");
#endif

            Entry_FILE EF2;

            EF2.fout = EF.fout;

            for (EF2.Entry = 0; EF2.Entry < num_sections; EF2.Entry++)
            {
                section_chk_list_ForEach(EF2.Entry, &SR_write_output__chk_hack, (void *) &EF2);
            }
    #if ((OUTPUT_TYPE == OUT_ARM_LINUX) || (OUTPUT_TYPE == OUT_LLASM))
            fprintf(EF.fout, "%s\n", ".balign 16, 0");
            fprintf(EF.fout, "%s\n", ".int 0");
            fprintf(EF.fout, "%s\n", ".byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0");
    #else
            fprintf(EF.fout, "%s\n", "align 16, db 0");
            fprintf(EF.fout, "%s\n", "dd 0");
            fprintf(EF.fout, "%s\n", "times 12 db 0");
    #endif
#endif

    #if (OUTPUT_TYPE == OUT_LLASM)
            //fprintf(EF.fout, "%s\n", ".endif");
    #elif (OUTPUT_TYPE == OUT_ARM_LINUX)
            fprintf(EF.fout, "%s\n", ".endif");
    #elif (OUTPUT_TYPE == OUT_X64)
            //fprintf(EF.fout, "%s\n", "%endif");
    #else
            fprintf(EF.fout, "%s\n", "%endif");
    #endif
        }
        if (first_code && section[EF.Entry].type == ST_CODE)
        {
            first_code = 0;
    #if (OUTPUT_TYPE == OUT_LLASM)
            //fprintf(EF.fout, "%s\n", ".ifdef DEBUG");
            //fprintf(EF.fout, "%s\n", ".endif");
    #elif (OUTPUT_TYPE == OUT_ARM_LINUX)
            fprintf(EF.fout, "%s\n", ".ifdef DEBUG");
            fprintf(EF.fout, "%s\n", ".include \"code_armlinux.inc\"");
            fprintf(EF.fout, "%s\n", ".endif");
    #elif (OUTPUT_TYPE == OUT_X64)
            //fprintf(EF.fout, "%s\n", "%ifdef DEBUG");
            //fprintf(EF.fout, "%s\n", "%endif");
    #else
            fprintf(EF.fout, "%s\n", "%ifdef DEBUG");
        #if (OUTPUT_TYPE == OUT_NATIVE)
            fprintf(EF.fout, "%s\n", "%include \"code_dos.inc\"");
        #endif
        #if (OUTPUT_TYPE == OUT_X86)
            fprintf(EF.fout, "%%ifidn __OUTPUT_FORMAT__, " ELF_FORMAT "\n");
            fprintf(EF.fout, "%s\n", "%include \"code_linux.inc\"");
            fprintf(EF.fout, "%%else\n");
            fprintf(EF.fout, "%s\n", "%include \"code_win32.inc\"");
            fprintf(EF.fout, "%%endif\n");
        #endif
            fprintf(EF.fout, "%s\n", "%endif");
    #endif

        }
#endif
    }

#if (OUTPUT_TYPE == OUT_LLASM)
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
#endif

#if (OUTPUT_TYPE == OUT_X64)
    fprintf(EF.fout, "\n%%ifidn __OUTPUT_FORMAT__, win64\n");
    fprintf(EF.fout, "section .pdata rdata align=4\n");

    for (EF.Entry = 0; EF.Entry < num_sections; EF.Entry++)
    {
        if (section[EF.Entry].type != ST_CODE) continue;
        fprintf(EF.fout, "P_UNWIND_INFO section_prolog_%i, section_end_%i, x_common\n", (int)EF.Entry, (int)EF.Entry);
    }

    fprintf(EF.fout, "section .xdata rdata align=8\n");
    fprintf(EF.fout, "align 8\n");
    fprintf(EF.fout, "x_common:\n");

    for (EF.Entry = 0; EF.Entry < num_sections; EF.Entry++)
    {
        if (section[EF.Entry].type != ST_CODE) continue;
        fprintf(EF.fout, "X_UNWIND_INFO section_prolog_%i\n", (int)EF.Entry);
        break;
    }

    fprintf(EF.fout, "%%endif\n");
#endif

#if (OUTPUT_TYPE != OUT_LLASM)
    fclose(EF.fout);

    return 0;
#endif

#if (OUTPUT_TYPE == OUT_LLASM)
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

    fclose(EF.fout);

    return 0;
#endif
}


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
#include <time.h>
#include <string.h>

#if (defined(__WIN32__) || defined(__WINDOWS__)) && !defined(_WIN32)
#define _WIN32
#endif

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN

	#include <windows.h>
#else
	#include <unistd.h>
#endif

#include "SR_defs.h"

#define DEFINE_VARIABLES
	#include "SR_vars.h"
#undef DEFINE_VARIABLES

#if defined(_WIN32)

static void write_log_time(FILE *fout)
{
	SYSTEMTIME st;

	GetSystemTime(&st);

	fprintf(fout, "%04i-%02i-%02i %02i:%02i:%02i.%03i: ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
}

#else
#include <sys/time.h>

static void write_log_time(FILE *fout)
{
	struct tm *newtime;
	struct timeval current_time;
	char str[63];

	gettimeofday(&current_time, NULL);						// Get time in seconds and microseconds
	newtime = gmtime( &current_time.tv_sec );				// Convert time (seconds) to struct
	strftime (str, 63, "%Y-%m-%d %H:%M:%S", newtime);		// Write date and time (seconds) to string (UTC)

	fprintf(fout, "%s.%03i: ", str, (int) (current_time.tv_usec / 1000));
}

#endif


int SR_get_section_reladr(uint_fast32_t Address, uint_fast32_t *SecNum, uint_fast32_t *RelAdr)
{
	unsigned int Entry;

	for (Entry = 0; Entry < num_sections; Entry++)
	{
		if (Address >= section[Entry].start &&
			Address < section[Entry].start + section[Entry].size)
		{
			*SecNum = Entry;
			*RelAdr = Address - section[Entry].start;

			return 1;
		}
	}
	for (Entry = 0; Entry < num_sections; Entry++)
	{
		if (Address == section[Entry].start + section[Entry].size)
		{
			*SecNum = Entry;
			*RelAdr = Address - section[Entry].start;

			return 1;
		}
	}
	for (Entry = num_sections; Entry > 0; Entry--)
	{
		if (Address >= section[Entry - 1].start)
		{
			if (Entry == num_sections) break;

			*SecNum = Entry - 1;
			*RelAdr = Address - section[Entry - 1].start;

			return 1;
		}
	}
	*SecNum = 0;
	*RelAdr = 0;
	return 0;
}

static char *trim_string(char *buf)
{
    size_t len;

    while (*buf == ' ') buf++;

    len = strlen(buf);
    if (len != 0 && buf[len - 1] == '\r')
    {
        len--;
        buf[len] = 0;
    }

    while (len != 0 && buf[len - 1] == ' ')
    {
        len--;
        buf[len] = 0;
    }

    return buf;
}

static void read_cfg(void)
{
    const static char config_filename[] = "SR.cfg";

    FILE *f;
    char buf[8192];
    char *str, *param;
    int items;

    f = fopen(config_filename, "rt");

    if (f == NULL) return;

    while (!feof(f))
    {
        /* skip empty lines */
        items = fscanf(f, "%8191[\n\r]", buf);

        /* read line */
        buf[0] = 0;
        items = fscanf(f, "%8191[^\n^\r]", buf);
        if (items <= 0) continue;

        /* trim line */
        str = trim_string(buf);

        if (str[0] == 0) continue;
        if (str[0] == '#') continue;

        /* find parameter (after '=') */
        param = strchr(str, '=');

        if (param == NULL) continue;

        /* split string into two strings */
        *param = 0;
        param++;

        /* trim them */
        str = trim_string(str);
        param = trim_string(param);

        if ( strcasecmp(str, "esp_dword_aligned") == 0 ) /* str equals "esp_dword_aligned" */
        {
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                esp_dword_aligned = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                esp_dword_aligned = 0;
            }
        }
        else if ( strcasecmp(str, "ebp_dword_aligned") == 0 ) /* str equals "ebp_dword_aligned" */
        {
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                ebp_dword_aligned = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                ebp_dword_aligned = 0;
            }
        }
        else if ( strcasecmp(str, "code_writable") == 0 ) /* str equals "code_writable" */
        {
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                code_writable = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                code_writable = 0;
            }
        }
        else if ( strcasecmp(str, "self_modifying_code") == 0 ) /* str equals "self_modifying_code" */
        {
            /* The program writes immediates and displacements of its own
               instructions (an inner loop patched with the values of a call):
               each such instruction gets a copy in the data segment smc, the
               writes go to the copy and the instruction reads the operand from
               it.  llasm output only. */
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                self_modifying_code = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                self_modifying_code = 0;
            }
        }
        else if ( strcasecmp(str, "action_macros") == 0 ) /* str equals "action_macros" */
        {
            /* The ACTION_* lines at calls and jumps (macros.llinc of the runtime:
             * call SR_CheckTimer at calls and backward jumps), where a program
             * that waits for a timer in a loop lets the runtime run its timer.
             * By default yes for an LE (DOS), no for a PE. */
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                action_macros = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                action_macros = 0;
            }
        }
        else if ( strcasecmp(str, "exact_push16") == 0 ) /* str equals "exact_push16" */
        {
            /* A push or pop of a 16-bit operand (push cx, pop ax, push word [m],
             * push imm with the operand-size prefix) moves esp by 2, as the CPU
             * does, and not by 4.  Code that pairs them only (push cx ... pop cx)
             * works either way; code that takes the distance of a pointer from
             * esp after such pushes needs it.  By default no for an LE (DOS),
             * yes for a PE. */
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                exact_push16 = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                exact_push16 = 0;
            }
        }
        else if ( strcasecmp(str, "real_mode_load_segment") == 0 ) /* str equals "real_mode_load_segment" */
        {
            /* A real-mode MZ (frontends/mz): the segment its image is loaded at
             * (0x1020 by default: after the PSP at 1000h and its environment,
             * where the SDK's DOS runtime loads it). */
            real_mode_load_segment = strtoul(param, NULL, 0) & 0xffff;
        }
        else if ( strcasecmp(str, "real_mode_vga") == 0 ) /* str equals "real_mode_vga" */
        {
            /* 16-bit code (frontends/mz, frontends/ne): every load and store of
             * an instruction checks its linear address, and one in the VGA
             * window (A0000h-AFFFFh) goes to the runtime (x86_vga16_read,
             * x86_vga16_write): a program drawing in the planes of a VGA mode
             * through its latches and its Map Mask.  No by default. */
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                real_mode_vga = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                real_mode_vga = 0;
            }
        }
        else if ( strcasecmp(str, "real_mode_unreal") == 0 ) /* str equals "real_mode_unreal" */
        {
            /* A real-mode MZ (frontends/mz) that goes to the unreal mode (lgdt,
             * PE in CR0, a segment register loaded with a selector, PE off): a
             * load of a segment register goes to the runtime
             * (x86_segment_unreal16), which takes the base from the GDT while
             * PE is on.  No by default: segment << 4 inline. */
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                real_mode_unreal = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                real_mode_unreal = 0;
            }
        }
        else if ( strcasecmp(str, "real_mode_selector") == 0 ) /* str equals "real_mode_selector" */
        {
            /* With real_mode_unreal: "SELECTOR, BASE", may be repeated.  A far
             * jump or call to a constant selector while PE is on (jmp 08h:label)
             * goes to the base of its descriptor.  SR reads it from the GDT of
             * lgdt when it can (real16_gdt in SR_real16.c); the base given here
             * wins, and is needed for a descriptor the program builds at run
             * time.  It is the selector's base for the analysis (SR_seg_base)
             * instead of selector << 4.  The translated code loads CS through
             * the runtime all the same. */
            char *comma = strchr(param, ',');

            if (comma != NULL && real_mode_num_selectors < SR_MAX_REAL_MODE_SELECTORS)
            {
                real_mode_selectors[real_mode_num_selectors][0] = strtoul(param, NULL, 0) & 0xffff;
                real_mode_selectors[real_mode_num_selectors][1] = strtoul(comma + 1, NULL, 0);
                real_mode_num_selectors++;
            }
            else
            {
                fprintf(stderr, "Warning: real_mode_selector: not \"SELECTOR, BASE\" or too many: %s\n", param);
            }
        }
        else if ( strcasecmp(str, "ne_load_base") == 0 ) /* str equals "ne_load_base" */
        {
            /* An NE (frontends/ne): the linear address of its first segment; segment n
             * is at this base plus (n - 1) * 64 KiB (0x110000 by default: above the
             * real-mode megabyte and its HMA). */
            ne_load_base = strtoul(param, NULL, 0) & 0xffff0000u;
        }
        else if ( strcasecmp(str, "int_stub_table") == 0 ) /* str equals "int_stub_table" */
        {
            /* A table of the 256 three-byte stubs `int N / ret` (CD N C3), which a C
             * library's int386() enters by returning into stub N: base + N*3 (the
             * WATCOM library).  SR keeps the table as data; an instruction that
             * takes its address (lea reg, [index+base]) gets the address of
             * sr_int_stub, which does the stub's interrupt and return (SR_output.c). */
            if ( strcasecmp(param, "yes") == 0 ) /* param equals "yes" */
            {
                int_stub_table = 1;
            }
            else if ( strcasecmp(param, "no") == 0 ) /* param equals "no" */
            {
                int_stub_table = 0;
            }
        }
        else if ( strcasecmp(str, "global_prefix") == 0 ) /* str equals "global_prefix" */
        {
            /* Put before every global name of the output (the entry start_,
             * stack_start, the aliases of global_aliases.sci): a second program
             * of the game in the same binary has names of its own. */
            if (strlen(param) < sizeof(global_prefix))
            {
                strcpy(global_prefix, param);
            }
        }
        else if ( strcasecmp(str, "code_object") == 0 ) /* str equals "code_object" */
        {
            /* LE object number (1-based) to treat as code, may be repeated */
            int object = atoi(param);

            if (object >= 1 && object <= 32)
            {
                code_object_mask |= ((uint32_t)1) << (object - 1);
            }
        }
    }

    fclose(f);
}

static void deinitialize_values(void)
{
	unsigned int Entry;

	for (Entry = 0; Entry < num_sections; Entry++)
	{
		section_fixup_list_Free(Entry);
		section_output_list_Free(Entry);
		section_entry_list_Free(Entry);
		section_cs_list_Free(Entry);
		section_code_list_Free(Entry);
		section_label_list_Free(Entry);
		section_noret_list_Free(Entry);
		section_extrn_list_Free(Entry);
		section_alias_list_Free(Entry);
		section_replace_list_Free(Entry);
		section_ignored_list_Free(Entry);
		section_chk_list_Free(Entry);
		section_bound_list_Free(Entry);
		section_region_list_Free(Entry);
		section_nocode_list_Free(Entry);
		section_iflags_list_Free(Entry);
		section_code16_list_Free(Entry);
		section_ua_ebp_list_Free(Entry);
		section_ua_esp_list_Free(Entry);
		section_export_list_Free(Entry);
	}
	num_sections = 0;

	import_list_Free();

	if (smc_list != NULL)
	{
		free(smc_list);
		smc_list = NULL;
	}
	smc_count = 0;

	if (SR_CodeBase != NULL)
	{
		free(SR_CodeBase);
		SR_CodeBase = NULL;
	}
}

/* int_stub_table (SR.cfg): the first run of the 256 stubs `int N / ret` (CD N C3,
 * N = 0..255) in a code section; the stub of int 3 is the one-byte int3 with a
 * nop (CC 90 C3), as WATCOM's library has it */
static void find_int_stub_table(void)
{
	unsigned int Entry;
	uint_fast32_t ofs, n;

	for (Entry = 0; Entry < num_sections; Entry++)
	{
		const uint8_t *adr = section[Entry].adr;

		if (section[Entry].type != ST_CODE || adr == NULL || section[Entry].size_in_file < 3 * 256) continue;

		for (ofs = 0; ofs + 3 * 256 <= section[Entry].size_in_file; ofs++)
		{
			for (n = 0; n < 256; n++)
			{
				const uint8_t *stub = adr + ofs + 3 * n;

				if (stub[2] != 0xc3) break;
				if (!(stub[0] == 0xcd && stub[1] == n) && !(n == 3 && stub[0] == 0xcc && stub[1] == 0x90)) break;
			}
			if (n == 256)
			{
				int_stub_found = 1;
				int_stub_section = Entry;
				int_stub_offset = ofs;
				fprintf(stderr, "int stub table: section %i, offset 0x%x (0x%x)\n", (int)Entry, (unsigned int)ofs, (unsigned int)(section[Entry].start + ofs));
				return;
			}
		}
	}

	fprintf(stderr, "Warning: int_stub_table: no table of the stubs `int N / ret`\n");
}

// The format of the input, by its signature: a PE executable of Windows
// ("PE\0\0" where the MZ header's e_lfanew points) or else an LE executable of
// DOS, which the LE loader checks itself (a bound one is behind a stub or a
// chain of BW headers). A file that cannot be read goes to the LE loader too,
// which says so.
static int is_pe_file(const char *fname)
{
	FILE *f;
	uint8_t mz[0x40], pe[4];
	uint32_t lfanew;
	int ret;

	if (fname == NULL) return 0;
	f = fopen(fname, "rb");
	if (f == NULL) return 0;

	ret = 0;
	if ((fread(mz, 1, sizeof(mz), f) == sizeof(mz)) && (mz[0] == 'M') && (mz[1] == 'Z'))
	{
		lfanew = mz[0x3c] | (mz[0x3d] << 8) | (mz[0x3e] << 16) | ((uint32_t)mz[0x3f] << 24);
		if ((fseek(f, (long)lfanew, SEEK_SET) == 0) && (fread(pe, 1, sizeof(pe), f) == sizeof(pe)))
		{
			ret = (pe[0] == 'P') && (pe[1] == 'E') && (pe[2] == 0) && (pe[3] == 0);
		}
	}

	fclose(f);
	return ret;
}

static void initialize_values(void)
{
	num_sections = 0;
	SR_CodeBase = NULL;
	list_invalid_code_fixups = 0;
	invalid_code_fixups_name = NULL;
	list_data_to_code_fixups = 0;
	data_to_code_fixups_name = NULL;
	list_handlers = 0;
	handlers_name = NULL;
	add_tracing_to_code = 0;

	esp_dword_aligned = 0;
	ebp_dword_aligned = 0;
	code_writable = 0;
	code_object_mask = 0;
	action_macros = platform_dos;
	exact_push16 = !platform_dos;
	int_stub_table = 0;
	int_stub_found = 0;
	int_stub_section = 0;
	int_stub_offset = 0;
	int_stub_used = 0;
	global_prefix[0] = 0;
	real_mode_load_segment = 0x1020;
	ne_load_base = 0x110000;
	real_mode_vga = 0;
	real_mode_unreal = 0;
	real_mode_num_selectors = 0;
	self_modifying_code = 0;
	smc_list = NULL;
	smc_count = 0;

	SR_ud_init(&ud_obj, SR_UD_MODE);
}

int main (int argc, char *argv[])
{
	int ret;
	char *input_name, *output_name;

#ifdef _WIN32
	SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
#else
	if (-1 == nice(1)) {}
#endif

	fprintf(stderr, "Output type: LLasm version\n");

	// the input's format sets the defaults of SR.cfg, so it is known first
	input_name = NULL;
	for (ret = 1; ret < argc; ret++)
	{
		if (argv[ret][0] != '-')
		{
			input_name = argv[ret];
			break;
		}
	}
	platform_dos = !is_pe_file(input_name);
	ne_mode = platform_dos && SR_is_ne_file(input_name);
	real_mode = platform_dos && (ne_mode || SR_is_real_mode_file(input_name));

	initialize_values();

	read_cfg();

	fprintf(stderr, "esp dword aligned: %s\n", (esp_dword_aligned)?"yes":"no");
	fprintf(stderr, "ebp dword aligned: %s\n", (ebp_dword_aligned)?"yes":"no");
	fprintf(stderr, "code writable: %s\n", (code_writable)?"yes":"no");
	fprintf(stderr, "code objects (extra): 0x%x\n", (unsigned int)code_object_mask);
	if (action_macros != platform_dos) fprintf(stderr, "action macros: %s\n", (action_macros)?"yes":"no");
	if (exact_push16 == platform_dos) fprintf(stderr, "exact 16-bit push/pop: %s\n", (exact_push16)?"yes":"no");
	if (int_stub_table) fprintf(stderr, "int stub table: yes\n");
	if (global_prefix[0]) fprintf(stderr, "global prefix: %s\n", global_prefix);
	if (self_modifying_code) fprintf(stderr, "self-modifying code: yes\n");
	if (real_mode_num_selectors && !real_mode_unreal) fprintf(stderr, "Warning: real_mode_selector without real_mode_unreal\n");

	input_name = NULL;
	output_name = NULL;

	argv++;
	argc--;
	while (argc)
	{
		if ((*argv)[0] == '-')
		{
			if (strncasecmp(*argv, "--list_invalid_code_fixups=", 27) == 0)
			{
				list_invalid_code_fixups = 1;
				invalid_code_fixups_name = &((*argv)[27]);
			}
			else if (strncasecmp(*argv, "--list_handlers=", 16) == 0)
			{
				list_handlers = 1;
				handlers_name = &((*argv)[16]);
			}
			else if (strncasecmp(*argv, "--list_data_to_code_fixups=", 27) == 0)
			{
				list_data_to_code_fixups = 1;
				data_to_code_fixups_name = &((*argv)[27]);
			}
			else if (strcasecmp(*argv, "--add_tracing") == 0)
			{
				add_tracing_to_code = 1;
			}
		}
		else
		{
			if (input_name == NULL) input_name = *argv;
			else if (output_name == NULL) output_name = *argv;
		}
		argv++;
		argc--;
	} ;

    if (list_invalid_code_fixups) list_data_to_code_fixups = 0;

	write_log_time(stderr);
	fprintf(stderr, "Loading EXE file...\n");

	if (ne_mode)
	{
		ret = SR_LoadFile_NE(input_name);
	}
	else if (real_mode)
	{
		ret = SR_LoadFile_MZ(input_name);
	}
	else if (platform_dos)
	{
		ret = SR_LoadFile(input_name);
	}
	else
	{
		ret = SRW_LoadFile(input_name);
	}
	if (ret != 0)
	{
		fprintf(stderr, "Error: %i\n", ret);
		deinitialize_values();
		return 2;
	}

	fprintf(stderr, "\tSections in file: %i\n", num_sections);

	write_log_time(stderr);
	fprintf(stderr, "Loading source code information...\n");

	ret = SR_LoadSCI();
	if (ret != 0)
	{
		fprintf(stderr, "Error: %i\n", ret);
		deinitialize_values();
		return 3;
	}

	if (int_stub_table)
	{
		find_int_stub_table();
	}

	write_log_time(stderr);
	fprintf(stderr, "Initial disassembly...\n");
	if ( SR_initial_disassembly() != 0 )
	{
		deinitialize_values();
		return 4;
	}

	write_log_time(stderr);
	fprintf(stderr, "Applying fixup...\n");
	if ( SR_apply_fixup_info() != 0 )
	{
		deinitialize_values();
		return 5;
	}

	write_log_time(stderr);
	fprintf(stderr, "Full disassembly...\n");
	ret = SR_full_disassembly();
	if (ret != 0)
	{
		fprintf(stderr, "Error: %i\n", ret);
		deinitialize_values();
		return 6;
	}

	write_log_time(stderr);
	fprintf(stderr, "Writing output...\n");

	ret = SR_write_output(output_name);

	if (ret != 0)
	{
		fprintf(stderr, "Error: %i\n", ret);
		deinitialize_values();
		return 7;
	}

	write_log_time(stderr);
	fprintf(stderr, "Finishing...\n");

	deinitialize_values();

	return 0;
}

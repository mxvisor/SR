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

#if !defined(_SR_VARS_H_INCLUDED_)
#define _SR_VARS_H_INCLUDED_

#include <udis86.h>

#include "SR_defs.h"
#include "SR_disasm.h"

#if defined(DEFINE_VARIABLES)
	#define EXTERNAL_VARIABLE
#else
	#define EXTERNAL_VARIABLE extern
#endif

#ifdef __cplusplus
extern "C" {
#endif

EXTERNAL_VARIABLE section_data section[MAX_SECTIONS];   // array of sections
EXTERNAL_VARIABLE unsigned int num_sections;            // number of sections
EXTERNAL_VARIABLE uint8_t *SR_CodeBase;                 // allocated data

EXTERNAL_VARIABLE uint_fast32_t EIPObjectNum;           // initial section
EXTERNAL_VARIABLE uint_fast32_t EIP;                    // initial offset

EXTERNAL_VARIABLE uint_fast32_t ESPObjectNum;           // initial stack section
EXTERNAL_VARIABLE uint_fast32_t ESP;                    // initial stack offset

EXTERNAL_VARIABLE ud_t ud_obj;                          // udis86 object

EXTERNAL_VARIABLE int list_invalid_code_fixups;
EXTERNAL_VARIABLE char *invalid_code_fixups_name;

EXTERNAL_VARIABLE int list_data_to_code_fixups;
EXTERNAL_VARIABLE char *data_to_code_fixups_name;
EXTERNAL_VARIABLE int list_handlers;
EXTERNAL_VARIABLE char *handlers_name;

EXTERNAL_VARIABLE int add_tracing_to_code;

EXTERNAL_VARIABLE int esp_dword_aligned;
EXTERNAL_VARIABLE int SR_llasm_dry_run;                 // llasm regions are only analysed: the output is left unchanged
EXTERNAL_VARIABLE uint_fast32_t SR_llasm_region_leftover;   // flags a dry-run region needs from before its start
EXTERNAL_VARIABLE int ebp_dword_aligned;
EXTERNAL_VARIABLE int code_writable;                    // the program writes into its code sections
EXTERNAL_VARIABLE uint32_t code_object_mask;            // objects (bit = object number - 1) that hold code although the LE header does not mark them executable
EXTERNAL_VARIABLE int platform_dos;                     // the input is an LE executable of DOS (1) or a PE executable of Windows (0): by its signature
EXTERNAL_VARIABLE int action_macros;                    // action_macros (SR.cfg): the ACTION_* lines (timer checks) at calls and jumps
EXTERNAL_VARIABLE int exact_push16;                     // exact_push16 (SR.cfg): a 16-bit push/pop moves esp by 2, not by 4 (default: an LE no, a PE yes)
EXTERNAL_VARIABLE int int_stub_table;                   // int_stub_table (SR.cfg): look for a table of the 256 stubs `int N / ret`
EXTERNAL_VARIABLE int int_stub_found;                   // the table is there: int_stub_section, int_stub_offset
EXTERNAL_VARIABLE uint_fast32_t int_stub_section;
EXTERNAL_VARIABLE uint_fast32_t int_stub_offset;
EXTERNAL_VARIABLE int int_stub_used;                    // an instruction takes its address: the output has sr_int_stub
EXTERNAL_VARIABLE char global_prefix[64];               // global_prefix (SR.cfg): put before every global name (alias) of the output
EXTERNAL_VARIABLE int real_mode;                        // the input is a real-mode MZ executable of DOS (16-bit code, frontends/mz), or an NE (ne_mode)
EXTERNAL_VARIABLE int ne_mode;                          // the input is an NE executable for DOS (16-bit protected mode, Borland's RTM; frontends/ne): real_mode too
#define SR_UD_MODE (real_mode ? 16 : 32)              // udis86's mode: 16 for a real-mode input
EXTERNAL_VARIABLE uint_fast32_t real_mode_load_segment; // real_mode_load_segment (SR.cfg): the segment the image is loaded at (default 0x1020)
EXTERNAL_VARIABLE uint_fast32_t ne_load_base;           // ne_load_base (SR.cfg): the linear base of an NE's first segment (default 0x110000)
EXTERNAL_VARIABLE int real_mode_unreal;               // real_mode_unreal (SR.cfg): a load of a segment register of 16-bit code goes to the runtime (the base from the GDT while PE is on)
#define SR_MAX_REAL_MODE_SELECTORS 16
EXTERNAL_VARIABLE unsigned int real_mode_num_selectors;  // real_mode_selector (SR.cfg, repeated): selectors of the unreal mode's far jumps and calls
EXTERNAL_VARIABLE uint_fast32_t real_mode_selectors[SR_MAX_REAL_MODE_SELECTORS][2]; // the selector and the base of its descriptor
EXTERNAL_VARIABLE int real_mode_vga;                    // real_mode_vga (SR.cfg): an access of 16-bit code to A0000h-AFFFFh goes to the runtime

EXTERNAL_VARIABLE Pvoid_t import_list;

EXTERNAL_VARIABLE int self_modifying_code;              // self_modifying_code (SR.cfg): the program writes operands of its instructions, which live in data (smc_<address>)
EXTERNAL_VARIABLE smc_data *smc_list;                   // the instructions it writes into, sorted by section and offset
EXTERNAL_VARIABLE uint_fast32_t smc_count;

#ifdef __cplusplus
}
#endif

#if defined(USE_JUDY)
	#include "judy_helpers.h"
#else
	#include "container_helpers.h"
#endif

int SR_get_section_reladr(uint_fast32_t Address, uint_fast32_t *SecNum, uint_fast32_t *RelAdr);

void SR_get_label(char *cbuf, uint_fast32_t Address);

int SR_LoadFile(const char *fname);
int SR_LoadFile_MZ(const char *fname);
int SR_is_real_mode_file(const char *fname);
uint_fast32_t SR_real_mode_cs(uint_fast32_t address);
int SR_real_mode_one_code_segment(uint_fast32_t a, uint_fast32_t b);
int SR_real_mode_add_segment(uint_fast32_t segment);
int SR_real_mode_add_code_segment(uint_fast32_t segment);
uint_fast32_t SR_seg_base(uint_fast32_t segment);
int32_t SR_real16_rel(const ud_operand_t *op);
uint_fast32_t SR_real16_near_target(uint_fast32_t pc, int32_t rel);
void SR_real16_set_region_cs(unsigned int Entry, uint_fast32_t offset);
int SR_LoadFile_NE(const char *fname);
int SR_is_ne_file(const char *fname);
uint_fast32_t SR_ne_selector_base(uint_fast32_t selector);
int SR_ne_is_import(uint_fast32_t linear);
int SR_ne_far_pointer_entries(void);
int SR_ne_write_output(FILE *fmain);
int SR_real_mode_far_pointer_entries(void);
int SR_real_mode_prologue_entries(void);
int SR_real_mode_looks_like_code(uint_fast32_t ofs, uint_fast32_t segment);
void SR_real16_smc_collect(void);
int SR_real16_smc_written(uint_fast32_t linear, unsigned int length);
int SRW_LoadFile(const char *fname);

int SR_LoadSCI(void);
int SR_is_guest_address_jump(uint32_t address);
int SR_is_guest_address_base(uint32_t address);
int SR_is_guest_address_target(uint32_t address);
int SR_guest_address_offset_entries(void);

int SR_initial_disassembly(void);
int SR_apply_fixup_info(void);
int SR_full_disassembly(void);
const smc_data *SR_smc_find(uint_fast32_t SecNum, uint_fast32_t RelAdr);
int SR_write_output(const char *fname);



output_data *SR_disassemble_offset_init_output(unsigned int SecNum, uint_fast32_t offset, unsigned int length);

void SR_disassemble_add_address(unsigned int Entry, uint32_t address);
void SR_disassemble_align_fixup(const fixup_data *fixup);
int SR_disassemble_convert_cjump(char *dst, const char *modifier, uint_fast32_t address, extrn_data *extrn);
int SR_disassemble_convert_fixup(const char *ostr, char *dst, fixup_data *fixup, extrn_data *extrn, int Entry, uint_fast32_t offset);
int SR_disassemble_find_noret(uint_fast32_t address);

extrn_data *SR_disassemble_find_proc(unsigned int Entry, uint_fast32_t address);

int SR_disassemble_offset_win32(unsigned int Entry, uint_fast32_t offset);
int SR_disassemble_offset_real16(unsigned int Entry, uint_fast32_t offset);
int SR_disassemble_region_arm(unsigned int Entry, region_data *region);
int SR_disassemble_region_llasm(unsigned int Entry, region_data *region);
int SR_disassemble_region_x64(unsigned int Entry, region_data *region);

int SR_disassemble_arm_instruction(unsigned int Entry, output_data *output, uint_fast32_t flags_to_write, uint_fast32_t *pflags_write, uint_fast32_t *pflags_read);
int SR_disassemble_llasm_instruction(unsigned int Entry, output_data *output, uint_fast32_t flags_to_write, uint_fast32_t *pflags_write, uint_fast32_t *pflags_read, int *plast_instruction);
int SR_disassemble_x64_instruction(unsigned int Entry, output_data *output, region_data *region);

#undef EXTERNAL_VARIABLE

#endif

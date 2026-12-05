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

/* SR_disasm: the calls of SR to its disassembler, udis86, in one place.
 *
 * The rest of SR reads the decoded instruction as udis86 gives it (ud_t:
 * mnemonic, operand[], pfx_*), but does not call udis86 itself.  Another
 * disassembler would fill such a structure here. */

#if !defined(_SR_DISASM_H_INCLUDED_)
#define _SR_DISASM_H_INCLUDED_

#include <stddef.h>
#include <stdint.h>
#include <udis86.h>

// a decoder for code of the given mode (16 or 32 bits)
void SR_ud_init(ud_t *u, int mode);
// the bytes to decode, from buf; pc is the address of the first one
void SR_ud_set_input(ud_t *u, const uint8_t *buf, size_t len, uint_fast32_t pc);
// decodes the next instruction; its length, 0 at the end of the input
unsigned int SR_ud_decode(ud_t *u);
// the decoded instruction: its text (Intel syntax), length and address
const char *SR_ud_text(const ud_t *u);
unsigned int SR_ud_len(const ud_t *u);
uint_fast32_t SR_ud_address(const ud_t *u);
// the names of a mnemonic and of a register
const char *SR_ud_mnemonic_name(enum ud_mnemonic_code mnemonic);
const char *SR_ud_reg_name(enum ud_type reg);

// the operand (1 to 3) whose field (displacement, immediate, far pointer)
// holds the byte at fixup_ofs, of the instruction at insn_ofs; 0 if none
int SR_ud_fixup_operand(const ud_t *u, uint_fast32_t insn_ofs, uint_fast32_t fixup_ofs);

#endif

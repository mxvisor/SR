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

#include "SR_disasm.h"

// the names of the registers, from UD_R_AL on (udis86/libudis86/syn.c)
extern const char* ud_reg_tab[];

void SR_ud_init(ud_t *u, int mode)
{
    ud_init(u);
    ud_set_mode(u, mode);
    ud_set_syntax(u, UD_SYN_INTEL);
}

void SR_ud_set_input(ud_t *u, const uint8_t *buf, size_t len, uint_fast32_t pc)
{
    ud_set_input_buffer(u, buf, len);
    ud_set_pc(u, pc);
}

unsigned int SR_ud_decode(ud_t *u)
{
    return ud_disassemble(u);
}

const char *SR_ud_text(const ud_t *u)
{
    return ud_insn_asm(u);
}

unsigned int SR_ud_len(const ud_t *u)
{
    return ud_insn_len(u);
}

uint_fast32_t SR_ud_address(const ud_t *u)
{
    return (uint_fast32_t) ud_insn_off(u);
}

const char *SR_ud_mnemonic_name(enum ud_mnemonic_code mnemonic)
{
    return ud_lookup_mnemonic(mnemonic);
}

const char *SR_ud_reg_name(enum ud_type reg)
{
    return ud_reg_tab[reg - UD_R_AL];
}

int SR_ud_fixup_operand(const ud_t *u, uint_fast32_t insn_ofs, uint_fast32_t fixup_ofs)
{
    int i;

    if (fixup_ofs < insn_ofs) return 0;

    for (i = 0; i < 3; i++)
    {
        const struct ud_operand *op = &(u->operand[i]);

        if (op->_raw_len != 0 &&
            fixup_ofs - insn_ofs >= op->_raw_ofs &&
            fixup_ofs - insn_ofs < (uint_fast32_t)(op->_raw_ofs + op->_raw_len)
           )
        {
            return i + 1;
        }
    }

    return 0;
}

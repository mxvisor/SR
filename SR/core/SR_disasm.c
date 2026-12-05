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

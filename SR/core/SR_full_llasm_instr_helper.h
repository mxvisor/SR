/**
 *
 *  Copyright (C) 2019-2021 Roman Pauer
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


#define OUTPUT_PARAMSTRING(x, ...) { sprintf((char *) &(pOutput[strlen(pOutput)]), x, __VA_ARGS__); pOutput += strlen(pOutput); }
#define OUTPUT_STRING(x) { strcat(pOutput, x); pOutput += strlen(pOutput); }

// adc, sbb
// trashes LR_TMP3, LR_TMP4, LR_TMP5
static void SR_llasm_helper_adc_32(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src2, int32_t value)
{
    const char *instr;
    int32_t overflow_value;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4) | LR_MASK(LR_TMP5), dst, LR_NONE, src2);

    if (mnemonic == UD_Iadc)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    OUTPUT_STRING("and tmp5, eflags, CF\n");

    if ((src2 != LR_NONE) && (dst == src2) && (Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write & ~FL_CARRY, 0, 0);
    }
    else
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);
    }

    if (src2 != LR_NONE)
    {
        if (dst != src2)
        {
            if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
            {
                OUTPUT_PARAMSTRING("xor tmp4, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
            }

            OUTPUT_PARAMSTRING("add tmp3, %s, tmp5\n", LLREGSTR(src2));

            if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
            {
                OUTPUT_STRING("cmovz tmp3, tmp5, tmp5, 0\n");
                OUTPUT_PARAMSTRING("cmovult %s, tmp3, tmp5, CF, tmp5\n", LLREGSTR(dst));
                OUTPUT_STRING("or eflags, eflags, tmp5\n");
            }

            OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
            {
                OUTPUT_STRING("cmovz tmp3, tmp5, tmp5, 0\n");
                OUTPUT_PARAMSTRING("cmovult %s, tmp3, tmp5, CF, tmp5\n", LLREGSTR(dst));
                OUTPUT_STRING("or eflags, eflags, tmp5\n");
            }

            if (Tflags_to_write & FL_OVERFLOW)
            {
                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
                    OUTPUT_STRING("xor tmp5, tmp4, 0x80000000\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp5\n");
                }
                else
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
                    OUTPUT_STRING("xor tmp3, tmp3, 0x80000000\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp4\n");
                }
                OUTPUT_STRING("and tmp3, tmp3, 0x80000000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 31 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
        else
        {
            if (Tflags_to_write & FL_ADJUST)
            {
                OUTPUT_STRING("mov tmp4, 0\n");
            }

            OUTPUT_PARAMSTRING("add tmp3, %s, tmp5\n", LLREGSTR(src2));

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("lshr tmp5, %s, 31 - CF_SHIFT\n", LLREGSTR(src2));
                OUTPUT_STRING(";and tmp5, tmp5, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp5\n")
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("mov tmp5, %s\n", LLREGSTR(src2));
            }

            OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("xor tmp3, %s, tmp5\n", LLREGSTR(dst));

                OUTPUT_STRING("and tmp3, tmp3, 0x80000000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 31 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
    }
    else
    {
        if (Tflags_to_write & FL_OVERFLOW)
        {
            if (((mnemonic == UD_Iadc) && (value >= 0)) || ((mnemonic != UD_Iadc) && (value < 0)))
            {
                if (value >= 0)
                {
                    overflow_value = 0x7fffffff - value;
                }
                else
                {
                    overflow_value = 0x7fffffff + value;
                }

                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("sub tmp3, %i, tmp5\n", overflow_value);
                }
                else
                {
                    OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", overflow_value);
                }
                OUTPUT_PARAMSTRING("cmovsgt %s, tmp3, tmp3, OF, 0\n", LLREGSTR(dst));
            }
            else
            {
                if (value >= 0)
                {
                    overflow_value = 0x80000000 + value;
                }
                else
                {
                    overflow_value = 0x80000000 - value;
                }

                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("sub tmp3, %i, tmp5\n", overflow_value);
                }
                else
                {
                    OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", overflow_value);
                }
                OUTPUT_PARAMSTRING("cmovslt %s, tmp3, tmp3, OF, 0\n", LLREGSTR(dst));
            }
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        if (Tflags_to_write & FL_ADJUST)
        {
            OUTPUT_PARAMSTRING("xor tmp4, %s, 0x%x & AF\n", LLREGSTR(dst), value);
        }

        OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", value);

        if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
        {
            if (value == -1)
            {
                OUTPUT_STRING(";cmovz tmp3, tmp5, tmp5, 0\n");
                OUTPUT_PARAMSTRING("cmovult %s, tmp3, tmp5, CF, tmp5\n", LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("cmovult %s, tmp3, tmp5, CF, 0\n", LLREGSTR(dst));
            }
            OUTPUT_STRING("or eflags, eflags, tmp5\n");
        }

        OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));

        if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
        {
            if (value == -1)
            {
                OUTPUT_STRING(";cmovz tmp3, tmp5, tmp5, 0\n");
                OUTPUT_PARAMSTRING("cmovult %s, tmp3, tmp5, CF, tmp5\n", LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("cmovult %s, tmp3, tmp5, CF, 0\n", LLREGSTR(dst));
            }
            OUTPUT_STRING("or eflags, eflags, tmp5\n");
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 32, 0, mnemonic, Tflags_to_write);
}

// adc, sbb
// trashes LR_TMP3, LR_TMP4, LR_TMP5
static void SR_llasm_helper_adc_16(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src2, int32_t value)
{
    const char *instr;
    int32_t overflow_value;
    enum ll_regs dstreg;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4) | LR_MASK(LR_TMP5), dst, LR_NONE, src2);

#define uvalue ((uint32_t) value)

    if (mnemonic == UD_Iadc)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    OUTPUT_STRING("and tmp5, eflags, CF\n");

    if ((src2 != LR_NONE) && (dst == src2) && (Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write & ~FL_CARRY, 0, 0);
    }
    else
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);
    }

    if (src2 != LR_NONE)
    {
        if (dst != src2)
        {
            if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
            {
                OUTPUT_PARAMSTRING("xor tmp4, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
            }

            if (Tflags_to_write & FL_CARRY)
            {
                OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff\n", LLREGSTR(src2));
                OUTPUT_STRING("add tmp3, tmp3, tmp5\n");
            }
            else
            {
                OUTPUT_PARAMSTRING("add tmp3, %s, tmp5\n", LLREGSTR(src2));
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
            {
                OUTPUT_PARAMSTRING("and tmp5, %s, 0xffff\n", LLREGSTR(dst));
                OUTPUT_STRING("cmovult tmp5, tmp3, tmp5, CF, 0\n");
                OUTPUT_STRING("or eflags, eflags, tmp5\n");
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));
                dstreg = dst;
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp5, %s, tmp3\n", instr, LLREGSTR(dst));
                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp5\n", LLREGSTR(dst), LLREGSTR(dst));
                dstreg = LR_TMP5;
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("and tmp5, %s, 0xffff\n", LLREGSTR(dstreg));
                OUTPUT_STRING("cmovult tmp5, tmp3, tmp5, CF, 0\n");
                OUTPUT_STRING("or eflags, eflags, tmp5\n");
            }

            if (Tflags_to_write & FL_OVERFLOW)
            {
                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
                    OUTPUT_STRING("xor tmp5, tmp4, 0x8000\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp5\n");
                }
                else
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
                    OUTPUT_STRING("xor tmp3, tmp3, 0x8000\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp4\n");
                }
                OUTPUT_STRING("and tmp3, tmp3, 0x8000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 15 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
        else
        {
            if (Tflags_to_write & FL_ADJUST)
            {
                OUTPUT_STRING("mov tmp4, 0\n");
            }

            OUTPUT_PARAMSTRING("add tmp3, %s, tmp5\n", LLREGSTR(src2));

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("lshr tmp5, %s, 15 - CF_SHIFT\n", LLREGSTR(src2));
                OUTPUT_STRING("and tmp5, tmp5, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp5\n")
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("mov tmp5, %s\n", LLREGSTR(src2));
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp3, %s, tmp3\n", instr, LLREGSTR(dst));
                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("xor tmp3, %s, tmp5\n", LLREGSTR(dst));

                OUTPUT_STRING("and tmp3, tmp3, 0x8000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 15 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
    }
    else
    {
        if (Tflags_to_write & FL_OVERFLOW)
        {
            if (((mnemonic == UD_Iadc) && (value >= 0)) || ((mnemonic != UD_Iadc) && (value < 0)))
            {
                if (value >= 0)
                {
                    overflow_value = 32767 - (value >> 16);
                }
                else
                {
                    overflow_value = 32767 + (value >> 16);
                }

                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("sub tmp3, %i, tmp5\n", overflow_value);
                }
                else
                {
                    OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", overflow_value);
                }
                OUTPUT_PARAMSTRING("ext16s tmp4, %s\n", LLREGSTR(dst));
                OUTPUT_STRING("cmovsgt tmp4, tmp3, tmp3, OF, 0\n");
            }
            else
            {
                if (value >= 0)
                {
                    overflow_value = -32768 + (value >> 16);
                }
                else
                {
                    overflow_value = -32768 - (value >> 16);
                }

                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("sub tmp3, %i, tmp5\n", overflow_value);
                }
                else
                {
                    OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", overflow_value);
                }
                OUTPUT_PARAMSTRING("ext16s tmp4, %s\n", LLREGSTR(dst));
                OUTPUT_STRING("cmovslt tmp4, tmp3, tmp3, OF, 0\n");
            }
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        if (Tflags_to_write & FL_ADJUST)
        {
            OUTPUT_PARAMSTRING("xor tmp4, %s, 0x%x & AF\n", LLREGSTR(dst), uvalue >> 16);
        }

        OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", uvalue >> 16);

        if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
        {
            OUTPUT_PARAMSTRING("and tmp5, %s, 0xffff\n", LLREGSTR(dst));
            OUTPUT_STRING("cmovult tmp5, tmp3, tmp5, CF, 0\n");
            OUTPUT_STRING("or eflags, eflags, tmp5\n");
        }

        if (LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));
            dstreg = dst;
        }
        else
        {
            OUTPUT_PARAMSTRING("%s tmp5, %s, tmp3\n", instr, LLREGSTR(dst));
            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp5\n", LLREGSTR(dst), LLREGSTR(dst));
            dstreg = LR_TMP5;
        }

        if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
        {
            OUTPUT_PARAMSTRING("and tmp5, %s, 0xffff\n", LLREGSTR(dstreg));
            OUTPUT_STRING("cmovult tmp5, tmp3, tmp5, CF, 0\n");
            OUTPUT_STRING("or eflags, eflags, tmp5\n");
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 16, 0, mnemonic, Tflags_to_write);

#undef uvalue
}

// adc, sbb
// trashes LR_TMP3, LR_TMP4, LR_TMP5, LR_TMP6
static void SR_llasm_helper_adc_8l(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src2, uint32_t src2shiftvalue)
{
    const char *instr;
    enum ll_regs src2reg, dstreg;
    int32_t value, overflow_value;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4) | LR_MASK(LR_TMP5) | LR_MASK(LR_TMP6), dst, LR_NONE, src2);

#define src2shift src2shiftvalue
#define uvalue src2shiftvalue

    if (mnemonic == UD_Iadc)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    OUTPUT_STRING("and tmp5, eflags, CF\n");

    if ((src2 != LR_NONE) && (dst == src2) && (src2shift == 0) && (Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write & ~FL_CARRY, 0, 0);
    }
    else
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);
    }

    if (src2 != LR_NONE)
    {
        if ((dst != src2) || src2shift)
        {
            if (src2shift)
            {
                OUTPUT_PARAMSTRING("lshr tmp6, %s, %i\n", LLREGSTR(src2), src2shift);
                src2reg = LR_TMP6;
            }
            else
            {
                src2reg = src2;
            }

            if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
            {
                OUTPUT_PARAMSTRING("xor tmp4, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2reg));
            }

            if (Tflags_to_write & FL_CARRY)
            {
                OUTPUT_PARAMSTRING("and tmp3, %s, 0xff\n", LLREGSTR(src2reg));
                OUTPUT_STRING("add tmp3, tmp3, tmp5\n");
            }
            else
            {
                OUTPUT_PARAMSTRING("add tmp3, %s, tmp5\n", LLREGSTR(src2reg));
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
            {
                OUTPUT_PARAMSTRING("and tmp5, %s, 0xff\n", LLREGSTR(dst));
                OUTPUT_STRING("cmovult tmp5, tmp3, tmp5, CF, 0\n");
                OUTPUT_STRING("or eflags, eflags, tmp5\n");
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));
                dstreg = dst;
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp5, %s, tmp3\n", instr, LLREGSTR(dst));
                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp5\n", LLREGSTR(dst), LLREGSTR(dst));
                dstreg = LR_TMP5;
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("and tmp5, %s, 0xff\n", LLREGSTR(dstreg));
                OUTPUT_STRING("cmovult tmp5, tmp3, tmp5, CF, 0\n");
                OUTPUT_STRING("or eflags, eflags, tmp5\n");
            }

            if (Tflags_to_write & FL_OVERFLOW)
            {
                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2reg));
                    OUTPUT_STRING("xor tmp5, tmp4, 0x80\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp5\n");
                }
                else
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2reg));
                    OUTPUT_STRING("xor tmp3, tmp3, 0x80\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp4\n");
                }
                OUTPUT_STRING("and tmp3, tmp3, 0x80\n");
                OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT - 7\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
        else
        {
            if (Tflags_to_write & FL_ADJUST)
            {
                OUTPUT_STRING("mov tmp4, 0\n");
            }

            OUTPUT_PARAMSTRING("add tmp3, %s, tmp5\n", LLREGSTR(src2));

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("and tmp5, %s, 0x80\n", LLREGSTR(src2));
                OUTPUT_STRING("lshr tmp5, tmp5, 7 - CF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp5\n")
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("mov tmp5, %s\n", LLREGSTR(src2));
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp3, %s, tmp3\n", instr, LLREGSTR(dst));
                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadc))
            {
                OUTPUT_PARAMSTRING("xor tmp3, %s, tmp5\n", LLREGSTR(dst));

                OUTPUT_STRING("and tmp3, tmp3, 0x80\n");
                OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT - 7\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
    }
    else
    {
        value = uvalue;

        if (Tflags_to_write & FL_OVERFLOW)
        {
            if (((mnemonic == UD_Iadc) && (value >= 0)) || ((mnemonic != UD_Iadc) && (value < 0)))
            {
                if (value >= 0)
                {
                    overflow_value = 127 - (value >> 24);
                }
                else
                {
                    overflow_value = 127 + (value >> 24);
                }

                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("sub tmp3, %i, tmp5\n", overflow_value);
                }
                else
                {
                    OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", overflow_value);
                }
                OUTPUT_PARAMSTRING("ext8s tmp4, %s\n", LLREGSTR(dst));
                OUTPUT_STRING("cmovsgt tmp4, tmp3, tmp3, OF, 0\n");
            }
            else
            {
                if (value >= 0)
                {
                    overflow_value = -128 + (value >> 24);
                }
                else
                {
                    overflow_value = -128 - (value >> 24);
                }

                if (mnemonic == UD_Iadc)
                {
                    OUTPUT_PARAMSTRING("sub tmp3, %i, tmp5\n", overflow_value);
                }
                else
                {
                    OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", overflow_value);
                }
                OUTPUT_PARAMSTRING("ext8s tmp4, %s\n", LLREGSTR(dst));
                OUTPUT_STRING("cmovslt tmp4, tmp3, tmp3, OF, 0\n");
            }
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        if (Tflags_to_write & FL_ADJUST)
        {
            OUTPUT_PARAMSTRING("xor tmp4, %s, 0x%x & AF\n", LLREGSTR(dst), uvalue >> 24);
        }

        OUTPUT_PARAMSTRING("add tmp3, tmp5, %i\n", uvalue >> 24);

        if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadc))
        {
            OUTPUT_PARAMSTRING("and tmp5, %s, 0xff\n", LLREGSTR(dst));
            OUTPUT_STRING("cmovult tmp5, tmp3, tmp5, CF, 0\n");
            OUTPUT_STRING("or eflags, eflags, tmp5\n");
        }

        if (LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, tmp3\n", instr, LLREGSTR(dst), LLREGSTR(dst));
            dstreg = dst;
        }
        else
        {
            OUTPUT_PARAMSTRING("%s tmp5, %s, tmp3\n", instr, LLREGSTR(dst));
            OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp5\n", LLREGSTR(dst), LLREGSTR(dst));
            dstreg = LR_TMP5;
        }

        if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadc))
        {
            OUTPUT_PARAMSTRING("and tmp5, %s, 0xff\n", LLREGSTR(dstreg));
            OUTPUT_STRING("cmovult tmp5, tmp3, tmp5, CF, 0\n");
            OUTPUT_STRING("or eflags, eflags, tmp5\n");
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 8, 0, mnemonic, Tflags_to_write);

#undef uvalue
#undef src2shift
}

// add, sub, cmp
// trashes LR_TMP3, LR_TMP4, LR_TMP5
static int SR_llasm_helper_add_32(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2, int32_t value)
{
    const char *instr, *condsufix;
    int32_t overflow_value;
    enum ll_regs origsrc;
    int retval;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4) | LR_MASK(LR_TMP5), dst, src1, src2);

    retval = 0;

    switch (Tflags_to_write & FL_INST_MASK)
    {
        case FL_INST_Z:
            if (mnemonic == UD_Icmp)
            {
                retval = 1;
                condsufix = "eq";
            }
            else
            {
                retval = 2;
            }
            break;
        case FL_INST_S:
            retval = 3;
            break;

        case FL_INST_B:
            if (mnemonic != UD_Iadd)
            {
                retval = 1;
                condsufix = "ult";
            }
            break;
        case FL_INST_A:
            if (mnemonic != UD_Iadd)
            {
                retval = 1;
                condsufix = "ugt";
            }
            break;
        case FL_INST_L:
            if (mnemonic != UD_Iadd)
            {
                retval = 1;
                condsufix = "slt";
            }
            break;
        case FL_INST_G:
            if (mnemonic != UD_Iadd)
            {
                retval = 1;
                condsufix = "sgt";
            }
            break;
        default:
            break;
    }

    if (retval)
    {
        if (retval == 1)
        {
            if (src2 != LR_NONE)
            {
                OUTPUT_PARAMSTRING("cmov%s %s, %s, tmpcnd, 0, 1\n", condsufix, LLREGSTR(src1), LLREGSTR(src2));
            }
            else
            {
                OUTPUT_PARAMSTRING("cmov%s %s, %i, tmpcnd, 0, 1\n", condsufix, LLREGSTR(src1), value);
            }

            if (mnemonic == UD_Icmp) return retval;
        }

        Tflags_to_write = 0;
    }

    if (mnemonic == UD_Iadd)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

    if (src2 != LR_NONE)
    {
        if (src1 != src2)
        {
            if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
            {
                OUTPUT_PARAMSTRING("xor tmp4, %s, %s\n", LLREGSTR(src1), LLREGSTR(src2));
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadd))
            {
                OUTPUT_PARAMSTRING("cmovult %s, %s, tmp3, CF, 0\n", LLREGSTR(src1), LLREGSTR(src2));
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("cmovult %s, %s, tmp3, CF, 0\n", LLREGSTR(dst), LLREGSTR(src2));
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            if (Tflags_to_write & FL_OVERFLOW)
            {
                if (mnemonic == UD_Iadd)
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
                    OUTPUT_STRING("xor tmp5, tmp4, 0x80000000\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp5\n");
                }
                else
                {
                    if (dst == src1)
                    {
                        OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
                        OUTPUT_STRING("xor tmp3, tmp3, 0x80000000\n");
                    }
                    else
                    {
                        OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1));
                    }
                    OUTPUT_STRING("and tmp3, tmp3, tmp4\n");
                }
                OUTPUT_STRING("and tmp3, tmp3, 0x80000000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 31 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
        else
        {
            if (Tflags_to_write & FL_ADJUST)
            {
                OUTPUT_STRING("mov tmp4, 0\n");
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("lshr tmp3, %s, 31 - CF_SHIFT\n", LLREGSTR(src1));
                OUTPUT_STRING(";and tmp3, tmp3, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadd) && (dst == src2))
            {
                OUTPUT_PARAMSTRING("mov tmp5, %s\n", LLREGSTR(src2));
                origsrc = LR_TMP5;
            }
            else
            {
                origsrc = src2;
            }

            OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(origsrc));

                OUTPUT_STRING("and tmp3, tmp3, 0x80000000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 31 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
    }
    else
    {
        if ((Tflags_to_write & FL_ADJUST) && (value != 0))
        {
            OUTPUT_PARAMSTRING("xor tmp4, %s, 0x%x & AF\n", LLREGSTR(src1), value);
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value != 0))
        {
            if (((mnemonic == UD_Iadd) && (value >= 0)) || ((mnemonic != UD_Iadd) && (value < 0)))
            {
                if (value >= 0)
                {
                    overflow_value = 0x7fffffff - value;
                }
                else
                {
                    overflow_value = 0x7fffffff + value;
                }

                OUTPUT_PARAMSTRING("cmovsgt %s, %i, tmp3, OF, 0\n", LLREGSTR(src1), overflow_value);
            }
            else
            {
                if (value >= 0)
                {
                    overflow_value = 0x80000000 + value;
                }
                else
                {
                    overflow_value = 0x80000000 - value;
                }

                OUTPUT_PARAMSTRING("cmovslt %s, %i, tmp3, OF, 0\n", LLREGSTR(src1), overflow_value);
            }
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        if ((Tflags_to_write & FL_CARRY) && (value != 0) && (mnemonic != UD_Iadd))
        {
            OUTPUT_PARAMSTRING("cmovult %s, 0x%x, tmp3, CF, 0\n", LLREGSTR(src1), value);
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        OUTPUT_PARAMSTRING("%s %s, %s, %i\n", instr, LLREGSTR(dst), LLREGSTR(src1), value);

        if ((Tflags_to_write & FL_CARRY) && (value != 0) && (mnemonic == UD_Iadd))
        {
            OUTPUT_PARAMSTRING("cmovult %s, 0x%x, tmp3, CF, 0\n", LLREGSTR(dst), value);
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 32, 0, mnemonic, Tflags_to_write & ~( ((src2 != LR_NONE) || (value != 0))?0:FL_ADJUST ));

    if (retval == 2)
    {
        OUTPUT_PARAMSTRING("mov tmpcnd, %s\n", LLREGSTR(dst));
    }
    else if (retval == 3)
    {
        OUTPUT_PARAMSTRING("cmovslt %s, 0, tmpcnd, 0, 1\n", LLREGSTR(dst));
    }

    return retval;
}

// add, sub, cmp
// trashes LR_TMP3, LR_TMP4, LR_TMP5
static int SR_llasm_helper_add_16(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2, int32_t value)
{
    const char *instr;
    int32_t overflow_value;
    enum ll_regs dstreg, origsrc;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4) | LR_MASK(LR_TMP5), dst, src1, src2);

#define uvalue ((uint32_t) value)

    if ((mnemonic == UD_Icmp) && ((Tflags_to_write & FL_INST_MASK) == FL_INST_Z))
    {
        if (src1 == src2)
        {
            OUTPUT_STRING("mov tmpcnd, 0\n");
        }
        else if (src2 != LR_NONE)
        {
            OUTPUT_PARAMSTRING("sub %s, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xffff\n", LLREGSTR(dst));
        }
        else if (value == 0)
        {
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xffff\n", LLREGSTR(src1));
        }
        else
        {
            OUTPUT_PARAMSTRING("sub %s, %s, %i\n", LLREGSTR(dst), LLREGSTR(src1), value >> 16);
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xffff\n", LLREGSTR(dst));
        }

        Tflags_to_write = 0;

        return 1;
    }

    if (mnemonic == UD_Iadd)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

    if (src2 != LR_NONE)
    {
        if (src1 != src2)
        {
            if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
            {
                OUTPUT_PARAMSTRING("xor tmp4, %s, %s\n", LLREGSTR(src1), LLREGSTR(src2));
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadd))
            {
                OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff\n", LLREGSTR(src1));
                OUTPUT_PARAMSTRING("and tmp5, %s, 0xffff\n", LLREGSTR(src2));
                OUTPUT_STRING("cmovult tmp3, tmp5, tmp3, CF, 0\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
                dstreg = dst;
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp3, %s, %s\n", instr, LLREGSTR(src1), LLREGSTR(src2));
                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
                dstreg = LR_TMP3;
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff\n", LLREGSTR(dstreg));
                OUTPUT_PARAMSTRING("and tmp5, %s, 0xffff\n", LLREGSTR(src2));
                OUTPUT_STRING("cmovult tmp3, tmp5, tmp3, CF, 0\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            if (Tflags_to_write & FL_OVERFLOW)
            {
                if (mnemonic == UD_Iadd)
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
                    OUTPUT_STRING("xor tmp5, tmp4, 0x8000\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp5\n");
                }
                else
                {
                    if (dst == src1)
                    {
                        OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2));
                        OUTPUT_STRING("xor tmp3, tmp3, 0x8000\n");
                    }
                    else
                    {
                        OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1));
                    }
                    OUTPUT_STRING("and tmp3, tmp3, tmp4\n");
                }
                OUTPUT_STRING("and tmp3, tmp3, 0x8000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 15 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
        else
        {
            if (Tflags_to_write & FL_ADJUST)
            {
                OUTPUT_STRING("mov tmp4, 0\n");
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("lshr tmp3, %s, 15 - CF_SHIFT\n", LLREGSTR(src1));
                OUTPUT_STRING("and tmp3, tmp3, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadd) && (dst == src2))
            {
                OUTPUT_PARAMSTRING("mov tmp5, %s\n", LLREGSTR(src2));
                origsrc = LR_TMP5;
            }
            else
            {
                origsrc = src2;
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp3, %s, %s\n", instr, LLREGSTR(src1), LLREGSTR(src2));
                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(origsrc));

                OUTPUT_STRING("and tmp3, tmp3, 0x8000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 15 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
    }
    else
    {
        if ((Tflags_to_write & FL_ADJUST) && (value != 0))
        {
            OUTPUT_PARAMSTRING("xor tmp4, %s, 0x%x & AF\n", LLREGSTR(src1), uvalue >> 16);
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value != 0))
        {
            if (((mnemonic == UD_Iadd) && (value >= 0)) || ((mnemonic != UD_Iadd) && (value < 0)))
            {
                if (value >= 0)
                {
                    overflow_value = 32767 - (value >> 16);
                }
                else
                {
                    overflow_value = 32767 + (value >> 16);
                }

                OUTPUT_PARAMSTRING("ext16s tmp3, %s\n", LLREGSTR(src1));
                OUTPUT_PARAMSTRING("cmovsgt tmp3, %i, tmp3, OF, 0\n", overflow_value);
            }
            else
            {
                if (value >= 0)
                {
                    overflow_value = -32768 + (value >> 16);
                }
                else
                {
                    overflow_value = -32768 - (value >> 16);
                }

                OUTPUT_PARAMSTRING("ext16s tmp3, %s\n", LLREGSTR(src1));
                OUTPUT_PARAMSTRING("cmovslt tmp3, %i, tmp3, OF, 0\n", overflow_value);
            }
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        if ((Tflags_to_write & FL_CARRY) && (value != 0) && (mnemonic != UD_Iadd))
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff\n", LLREGSTR(src1));
            OUTPUT_PARAMSTRING("cmovult tmp3, 0x%x, tmp3, CF, 0\n", uvalue >> 16);
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        if (LLTEMPREG(dst) || ((value == 0) && (dst == src1)))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, %i\n", instr, LLREGSTR(dst), LLREGSTR(src1), value >> 16);
            dstreg = dst;
        }
        else
        {
            OUTPUT_PARAMSTRING("%s tmp3, %s, %i\n", instr, LLREGSTR(src1), value >> 16);
            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            dstreg = LR_TMP3;
        }

        if ((Tflags_to_write & FL_CARRY) && (value != 0) && (mnemonic == UD_Iadd))
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff\n", LLREGSTR(dstreg));
            OUTPUT_PARAMSTRING("cmovult tmp3, 0x%x, tmp3, CF, 0\n", uvalue >> 16);
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 16, 0, mnemonic, Tflags_to_write & ~( ((src2 != LR_NONE) || (value != 0))?0:FL_ADJUST ));

    return 0;

#undef uvalue
}

// add, sub, cmp
// trashes LR_TMP3, LR_TMP4, LR_TMP5
static int SR_llasm_helper_add_8l(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2, uint32_t src2shiftvalue)
{
    const char *instr;
    enum ll_regs src2reg, dstreg, origsrc;
    int32_t value, overflow_value;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4) | LR_MASK(LR_TMP5), dst, src1, src2);

#define src2shift src2shiftvalue
#define uvalue src2shiftvalue

    if ((mnemonic == UD_Icmp) && ((Tflags_to_write & FL_INST_MASK) == FL_INST_Z))
    {
        if (src2 != LR_NONE)
        {
            if (src2shift)
            {
                OUTPUT_PARAMSTRING("lshr tmp5, %s, %i\n", LLREGSTR(src2), src2shift);
                OUTPUT_PARAMSTRING("sub %s, %s, tmp5\n", LLREGSTR(dst), LLREGSTR(src1));
                OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff\n", LLREGSTR(dst));
            }
            else if (src1 == src2)
            {
                OUTPUT_STRING("mov tmpcnd, 0\n");
            }
            else
            {
                OUTPUT_PARAMSTRING("sub %s, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
                OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff\n", LLREGSTR(dst));
            }
        }
        else if (uvalue == 0)
        {
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff\n", LLREGSTR(src1));
        }
        else
        {
            OUTPUT_PARAMSTRING("sub %s, %s, %i\n", LLREGSTR(dst), LLREGSTR(src1), ((int32_t)uvalue) >> 24);
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff\n", LLREGSTR(dst));
        }

        Tflags_to_write = 0;

        return 1;
    }

    if (mnemonic == UD_Iadd)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

    if (src2 != LR_NONE)
    {
        if ((src1 != src2) || src2shift)
        {
            if (src2shift)
            {
                OUTPUT_PARAMSTRING("lshr tmp5, %s, %i\n", LLREGSTR(src2), src2shift);
                src2reg = LR_TMP5;
            }
            else
            {
                src2reg = src2;
            }

            if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
            {
                OUTPUT_PARAMSTRING("xor tmp4, %s, %s\n", LLREGSTR(src1), LLREGSTR(src2reg));
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadd))
            {
                OUTPUT_PARAMSTRING("and tmp3, %s, 0xff\n", LLREGSTR(src1));
                OUTPUT_PARAMSTRING("and tmp5, %s, 0xff\n", LLREGSTR(src2reg));
                OUTPUT_STRING("cmovult tmp3, tmp5, tmp3, CF, 0\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2reg));
                dstreg = dst;
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp3, %s, %s\n", instr, LLREGSTR(src1), LLREGSTR(src2reg));
                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
                dstreg = LR_TMP3;
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("and tmp3, %s, 0xff\n", LLREGSTR(dstreg));
                OUTPUT_PARAMSTRING("and tmp5, %s, 0xff\n", LLREGSTR(src2reg));
                OUTPUT_STRING("cmovult tmp3, tmp5, tmp3, CF, 0\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            if (Tflags_to_write & FL_OVERFLOW)
            {
                if (mnemonic == UD_Iadd)
                {
                    OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2reg));
                    OUTPUT_STRING("xor tmp5, tmp4, 0x80\n");
                    OUTPUT_STRING("and tmp3, tmp3, tmp5\n");
                }
                else
                {
                    if (dst == src1)
                    {
                        OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src2reg));
                        OUTPUT_STRING("xor tmp3, tmp3, 0x80\n");
                    }
                    else
                    {
                        OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1));
                    }
                    OUTPUT_STRING("and tmp3, tmp3, tmp4\n");
                }
                OUTPUT_STRING("and tmp3, tmp3, 0x80\n");
                OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT - 7\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
        else
        {
            if (Tflags_to_write & FL_ADJUST)
            {
                OUTPUT_STRING("mov tmp4, 0\n");
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("and tmp3, %s, 0x80\n", LLREGSTR(src1));
                OUTPUT_STRING("lshr tmp3, tmp3, 7 - CF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadd) && (dst == src2))
            {
                OUTPUT_PARAMSTRING("mov tmp5, %s\n", LLREGSTR(src2));
                origsrc = LR_TMP5;
            }
            else
            {
                origsrc = src2;
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp3, %s, %s\n", instr, LLREGSTR(src1), LLREGSTR(src2));
                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(origsrc));

                OUTPUT_STRING("and tmp3, tmp3, 0x80\n");
                OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT - 7\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
    }
    else
    {
        value = uvalue;

        if ((Tflags_to_write & FL_ADJUST) && (value != 0))
        {
            OUTPUT_PARAMSTRING("xor tmp4, %s, 0x%x & AF\n", LLREGSTR(src1), uvalue >> 24);
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value != 0))
        {
            if (((mnemonic == UD_Iadd) && (value >= 0)) || ((mnemonic != UD_Iadd) && (value < 0)))
            {
                if (value >= 0)
                {
                    overflow_value = 127 - (value >> 24);
                }
                else
                {
                    overflow_value = 127 + (value >> 24);
                }

                OUTPUT_PARAMSTRING("ext8s tmp3, %s\n", LLREGSTR(src1));
                OUTPUT_PARAMSTRING("cmovsgt tmp3, %i, tmp3, OF, 0\n", overflow_value);
            }
            else
            {
                if (value >= 0)
                {
                    overflow_value = -128 + (value >> 24);
                }
                else
                {
                    overflow_value = -128 - (value >> 24);
                }

                OUTPUT_PARAMSTRING("ext8s tmp3, %s\n", LLREGSTR(src1));
                OUTPUT_PARAMSTRING("cmovslt tmp3, %i, tmp3, OF, 0\n", overflow_value);
            }
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        if ((Tflags_to_write & FL_CARRY) && (value != 0) && (mnemonic != UD_Iadd))
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, 0xff\n", LLREGSTR(src1));
            OUTPUT_PARAMSTRING("cmovult tmp3, 0x%x, tmp3, CF, 0\n", uvalue >> 24);
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        if (LLTEMPREG(dst) || ((value == 0) && (dst == src1)))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, %i\n", instr, LLREGSTR(dst), LLREGSTR(src1), value >> 24);
            dstreg = dst;
        }
        else
        {
            OUTPUT_PARAMSTRING("%s tmp3, %s, %i\n", instr, LLREGSTR(src1), value >> 24);
            OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            dstreg = LR_TMP3;
        }

        if ((Tflags_to_write & FL_CARRY) && (value != 0) && (mnemonic == UD_Iadd))
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, 0xff\n", LLREGSTR(dstreg));
            OUTPUT_PARAMSTRING("cmovult tmp3, 0x%x, tmp3, CF, 0\n", uvalue >> 24);
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 8, 0, mnemonic, Tflags_to_write & ~( ((src2 != LR_NONE) || (value != 0))?0:FL_ADJUST ));

    return 0;

#undef uvalue
#undef src2shift
}

// add, sub, cmp
// trashes LR_TMP3, LR_TMP4, LR_TMP5
static int SR_llasm_helper_add_8h(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2, uint32_t src2shiftvalue)
{
    const char *instr;
    int32_t value, overflow_value;
    enum ll_regs dstreg, origsrc;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4) | LR_MASK(LR_TMP5), dst, src1, src2);

#define src2shift src2shiftvalue
#define uvalue src2shiftvalue

    if ((mnemonic == UD_Icmp) && ((Tflags_to_write & FL_INST_MASK) == FL_INST_Z))
    {
        if (src2 != LR_NONE)
        {
            if (src2shift)
            {
                if (src1 == src2)
                {
                    OUTPUT_STRING("mov tmpcnd, 0\n");
                }
                else
                {
                    OUTPUT_PARAMSTRING("and tmp5, %s, 0xff00\n", LLREGSTR(src2));
                    OUTPUT_PARAMSTRING("sub %s, %s, tmp5\n", LLREGSTR(dst), LLREGSTR(src1));
                    OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff00\n", LLREGSTR(dst));
                }
            }
            else
            {
                OUTPUT_PARAMSTRING("shl tmp5, %s, 8\n", LLREGSTR(src2));
                OUTPUT_PARAMSTRING("sub %s, %s, tmp5\n", LLREGSTR(dst), LLREGSTR(src1));
                OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff00\n", LLREGSTR(dst));
            }
        }
        else if (uvalue == 0)
        {
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff00\n", LLREGSTR(src1));
        }
        else
        {
            OUTPUT_PARAMSTRING("sub %s, %s, %i << 8\n", LLREGSTR(dst), LLREGSTR(src1), ((int32_t)uvalue) >> 24);
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff00\n", LLREGSTR(dst));
        }

        Tflags_to_write = 0;

        return 1;
    }

    if (mnemonic == UD_Iadd)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

    if (src2 != LR_NONE)
    {
        value = 0;

        if ((src1 != src2) || (src2shift == 0))
        {
            if ((Tflags_to_write & (FL_ADJUST | FL_OVERFLOW | FL_CARRY)) || LLTEMPREG(dst))
            {
                if (src2shift)
                {
                    OUTPUT_PARAMSTRING("and tmp5, %s, 0xff00\n", LLREGSTR(src2));
                }
                else
                {
                    OUTPUT_PARAMSTRING("shl tmp5, %s, 8\n", LLREGSTR(src2));
                }

                if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
                {
                    OUTPUT_PARAMSTRING("xor tmp4, %s, tmp5\n", LLREGSTR(src1));
                }

                if ((Tflags_to_write & FL_CARRY) && (mnemonic != UD_Iadd))
                {
                    OUTPUT_PARAMSTRING("and tmp3, %s, 0xff00\n", LLREGSTR(src1));
                    if (!src2shift)
                    {
                        OUTPUT_STRING("and tmp5, tmp5, 0xff00\n");
                    }
                    OUTPUT_STRING("cmovult tmp3, tmp5, tmp3, CF, 0\n");
                    OUTPUT_STRING("or eflags, eflags, tmp3\n")
                }

                if (LLTEMPREG(dst))
                {
                    OUTPUT_PARAMSTRING("%s %s, %s, tmp5\n", instr, LLREGSTR(dst), LLREGSTR(src1));
                    dstreg = dst;
                }
                else
                {
                    OUTPUT_PARAMSTRING("%s tmp3, %s, tmp5\n", instr, LLREGSTR(src1));
                    OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
                    dstreg = LR_TMP3;
                }

                if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadd))
                {
                    OUTPUT_PARAMSTRING("and tmp3, %s, 0xff00\n", LLREGSTR(dstreg));
                    if (!src2shift)
                    {
                        OUTPUT_STRING("and tmp5, tmp5, 0xff00\n");
                    }
                    OUTPUT_STRING("cmovult tmp3, tmp5, tmp3, CF, 0\n");
                    OUTPUT_STRING("or eflags, eflags, tmp3\n")
                }

                if (Tflags_to_write & FL_OVERFLOW)
                {
                    if (mnemonic == UD_Iadd)
                    {
                        OUTPUT_PARAMSTRING("xor tmp3, %s, tmp5\n", LLREGSTR(dst));
                        OUTPUT_STRING("xor tmp5, tmp4, 0x8000\n");
                        OUTPUT_STRING("and tmp3, tmp3, tmp5\n");
                    }
                    else
                    {
                        if (dst == src1)
                        {
                            OUTPUT_PARAMSTRING("xor tmp3, %s, tmp5\n", LLREGSTR(dst));
                            OUTPUT_STRING("xor tmp3, tmp3, 0x8000\n");
                        }
                        else
                        {
                            OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1));
                        }
                        OUTPUT_STRING("and tmp3, tmp3, tmp4\n");
                    }
                    OUTPUT_STRING("and tmp3, tmp3, 0x8000\n");
                    OUTPUT_STRING("lshr tmp3, tmp3, 15 - OF_SHIFT\n");
                    OUTPUT_STRING("or eflags, eflags, tmp3\n")
                }
            }
            else
            {
                if (src2shift)
                {
                    OUTPUT_PARAMSTRING("and tmp3, %s, 0xff00\n", LLREGSTR(src2));
                }
                else
                {
                    OUTPUT_PARAMSTRING("shl tmp3, %s, 8\n", LLREGSTR(src2));
                }
                OUTPUT_PARAMSTRING("%s tmp3, %s, tmp3\n", instr, LLREGSTR(src1));
                OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            }
        }
        else
        {
            if (Tflags_to_write & FL_ADJUST)
            {
                OUTPUT_STRING("mov tmp4, 0\n");
            }

            if ((Tflags_to_write & FL_CARRY) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("lshr tmp3, %s, 15 - CF_SHIFT\n", LLREGSTR(src1));
                OUTPUT_STRING("and tmp3, tmp3, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }

            OUTPUT_PARAMSTRING("and tmp5, %s, 0xff00\n", LLREGSTR(src2));
            if (dst == src2)
            {
                origsrc = LR_TMP5;
            }
            else
            {
                origsrc = src2;
            }

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, tmp5, tmp5\n", instr, LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("%s tmp3, tmp5, tmp5\n", instr);
                OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            }

            if ((Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iadd))
            {
                OUTPUT_PARAMSTRING("xor tmp3, %s, %s\n", LLREGSTR(dst), LLREGSTR(origsrc));

                OUTPUT_STRING("and tmp3, tmp3, 0x8000\n");
                OUTPUT_STRING("lshr tmp3, tmp3, 15 - OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n")
            }
        }
    }
    else
    {
        value = uvalue;

        if ((Tflags_to_write & FL_ADJUST) && (value != 0))
        {
            OUTPUT_PARAMSTRING("xor tmp4, %s, 0x%x & (AF << 8)\n", LLREGSTR(src1), (uvalue >> 16) & 0xff00);
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value != 0))
        {
            if (((mnemonic == UD_Iadd) && (value >= 0)) || ((mnemonic != UD_Iadd) && (value < 0)))
            {
                if (value >= 0)
                {
                    overflow_value = 127 - (value >> 24);
                }
                else
                {
                    overflow_value = 127 + (value >> 24);
                }

                OUTPUT_PARAMSTRING("lshr tmp3, %s, 8\n", LLREGSTR(src1));
                OUTPUT_STRING("ext8s tmp3, tmp3\n");
                OUTPUT_PARAMSTRING("cmovsgt tmp3, %i, tmp3, OF, 0\n", overflow_value);
            }
            else
            {
                if (value >= 0)
                {
                    overflow_value = -128 + (value >> 24);
                }
                else
                {
                    overflow_value = -128 - (value >> 24);
                }

                OUTPUT_PARAMSTRING("lshr tmp3, %s, 8\n", LLREGSTR(src1));
                OUTPUT_STRING("ext8s tmp3, tmp3\n");
                OUTPUT_PARAMSTRING("cmovslt tmp3, %i, tmp3, OF, 0\n", overflow_value);
            }
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        if ((Tflags_to_write & FL_CARRY) && (value != 0) && (mnemonic != UD_Iadd))
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, 0xff00\n", LLREGSTR(src1));
            OUTPUT_PARAMSTRING("cmovult tmp3, 0x%x, tmp3, CF, 0\n", (uvalue >> 16) & 0xff00);
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }

        if (LLTEMPREG(dst) || ((value == 0) && (dst == src1)))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, %i << 8\n", instr, LLREGSTR(dst), LLREGSTR(src1), value >> 24);
            dstreg = dst;
        }
        else
        {
            OUTPUT_PARAMSTRING("%s tmp3, %s, %i << 8\n", instr, LLREGSTR(src1), value >> 24);
            OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            dstreg = LR_TMP3;
        }

        if ((Tflags_to_write & FL_CARRY) && (value != 0) && (mnemonic == UD_Iadd))
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, 0xff00\n", LLREGSTR(dstreg));
            OUTPUT_PARAMSTRING("cmovult tmp3, 0x%x, tmp3, CF, 0\n", (uvalue >> 16) & 0xff00);
            OUTPUT_STRING("or eflags, eflags, tmp3\n")
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 8, 8, mnemonic, Tflags_to_write & ~( ((src2 != LR_NONE) || (value != 0))?0:FL_ADJUST ));

    return 0;

#undef uvalue
#undef src2shift
}

// and, or, xor, test
// trashes LR_TMP4
static int SR_llasm_helper_and_32(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2, int32_t value)
{
    const char *instr;
    enum ll_regs result_reg;

    int retval;
    int operation_skipped;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP4), dst, src1, src2);

    if (mnemonic == UD_Ior)
    {
        instr = "or";
    }
    else if (mnemonic == UD_Ixor)
    {
        instr = "xor";
    }
    else
    {
        instr = "and";
    }

    result_reg = dst;
    operation_skipped = 0;

    if (src2 != LR_NONE)
    {
        if ((src1 == src2) && ((mnemonic == UD_Itest) || ((mnemonic != UD_Ixor) && (dst == src1))))
        {
            result_reg = src1;
            operation_skipped = 1;
        }
        else
        {
            OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
        }
    }
    else
    {
        OUTPUT_PARAMSTRING("%s %s, %s, 0x%x\n", instr, LLREGSTR(dst), LLREGSTR(src1), value);
    }


    retval = 0;

    switch (Tflags_to_write & FL_INST_MASK)
    {
        case FL_INST_Z:
        case FL_INST_A:
            retval = 2;
            OUTPUT_PARAMSTRING("mov tmpcnd, %s\n", LLREGSTR(result_reg));
            break;
        case FL_INST_S:
        case FL_INST_L:
            retval = 3;
            OUTPUT_PARAMSTRING("cmovslt %s, 0, tmpcnd, 0, 1\n", LLREGSTR(result_reg));
            break;

        case FL_INST_B:
            retval = 1;
            OUTPUT_STRING("mov tmpcnd, 1\n");
            break;
        case FL_INST_G:
            retval = 4;
            OUTPUT_PARAMSTRING("cmovsgt %s, 0, tmpcnd, 0, 1\n", LLREGSTR(result_reg));
            break;
        default:
            break;
    }

    if (retval)
    {
        Tflags_to_write = 0;
    }

    if (Tflags_to_write & ~FL_ADJUST)
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

        SR_disassemble_set_flags_AZSP(pOutput, result_reg, LR_TMP4, 32, 0, mnemonic, Tflags_to_write & ~FL_ADJUST);
    }

    if (operation_skipped && !retval && !(Tflags_to_write & (FL_CARRY | FL_PARITY | FL_ZERO | FL_SIGN | FL_OVERFLOW)))
    {
        /* the operation leaves the result register unchanged and no flag it
           writes is wanted, so nothing was written -- leave a comment instead, so the
           instruction still has llasm text for the caller to pick up */
        OUTPUT_PARAMSTRING("; %s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
    }

    return retval;
}

// and, or, xor, test
// trashes LR_TMP4
static int SR_llasm_helper_and_16(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2, int32_t value)
{
    const char *instr;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP4), dst, src1, src2);

#define uvalue ((uint32_t) value)

    if ((mnemonic == UD_Itest) && (((Tflags_to_write & FL_INST_MASK) == FL_INST_Z) || ((Tflags_to_write & FL_INST_MASK) == FL_INST_A)))
    {
        if (src1 == src2)
        {
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xffff\n", LLREGSTR(src1));
        }
        else if (src2 != LR_NONE)
        {
            OUTPUT_PARAMSTRING("and %s, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xffff\n", LLREGSTR(dst));
        }
        else
        {
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0x%x\n", LLREGSTR(src1), uvalue >> 16);
        }

        Tflags_to_write = 0;

        return 1;
    }

    if (mnemonic == UD_Ior)
    {
        instr = "or";
    }
    else if (mnemonic == UD_Ixor)
    {
        instr = "xor";
    }
    else
    {
        instr = "and";
    }

    if (src2 != LR_NONE)
    {
        if ((src1 == src2) && (mnemonic == UD_Ixor) && !LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", LLREGSTR(dst), LLREGSTR(src1));
        }
        else if (LLTEMPREG(dst) || (src1 == src2))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
        }
        else if ((mnemonic == UD_Ior) || (mnemonic == UD_Ixor))
        {
            OUTPUT_PARAMSTRING("and tmp4, %s, 0xffff\n", LLREGSTR(src2));
            OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
        }
        else
        {
            OUTPUT_PARAMSTRING("or tmp4, %s, 0xffff0000\n", LLREGSTR(src2));
            OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
        }
    }
    else
    {
        if ((mnemonic == UD_Ior) || (mnemonic == UD_Ixor) || LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, 0x%x\n", instr, LLREGSTR(dst), LLREGSTR(src1), uvalue >> 16);
        }
        else
        {
            OUTPUT_PARAMSTRING("%s %s, %s, 0x%x\n", instr, LLREGSTR(dst), LLREGSTR(src1), 0xffff0000 | (uvalue >> 16));
        }
    }

    if (Tflags_to_write & ~FL_ADJUST)
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

        SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 16, 0, mnemonic, Tflags_to_write & ~FL_ADJUST);
    }

    return 0;

#undef uvalue
}

// and, or, xor, test
// trashes LR_TMP4
static int SR_llasm_helper_and_8l(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2, unsigned int src2shiftvalue)
{
    const char *instr;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP4), dst, src1, src2);

#define src2shift src2shiftvalue
#define value src2shiftvalue

    if ((mnemonic == UD_Itest) && (((Tflags_to_write & FL_INST_MASK) == FL_INST_Z) || ((Tflags_to_write & FL_INST_MASK) == FL_INST_A)))
    {
        if (src2 != LR_NONE)
        {
            if (src2shift)
            {
                OUTPUT_PARAMSTRING("lshr tmp4, %s, 8\n", LLREGSTR(src2));
                OUTPUT_PARAMSTRING("and %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(src1));
                OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff\n", LLREGSTR(dst));
            }
            else if (src1 == src2)
            {
                OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff\n", LLREGSTR(src1));
            }
            else
            {
                OUTPUT_PARAMSTRING("and %s, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
                OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff\n", LLREGSTR(dst));
            }
        }
        else
        {
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0x%x\n", LLREGSTR(src1), value >> 24);
        }

        Tflags_to_write = 0;

        return 1;
    }

    if (mnemonic == UD_Ior)
    {
        instr = "or";
    }
    else if (mnemonic == UD_Ixor)
    {
        instr = "xor";
    }
    else
    {
        instr = "and";
    }

    if (src2 != LR_NONE)
    {
        if (src2shift)
        {
            OUTPUT_PARAMSTRING("lshr tmp4, %s, 8\n", LLREGSTR(src2));

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
            else if ((mnemonic == UD_Ior) || (mnemonic == UD_Ixor))
            {
                OUTPUT_STRING("and tmp4, tmp4, 0xff\n");
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
            else
            {
                OUTPUT_STRING("or tmp4, tmp4, 0xffffff00\n");
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
        }
        else
        {
            if ((src1 == src2) && (mnemonic == UD_Ixor) && !LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", LLREGSTR(dst), LLREGSTR(src1));
            }
            else if (LLTEMPREG(dst) || (src1 == src2))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
            }
            else if ((mnemonic == UD_Ior) || (mnemonic == UD_Ixor))
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, 0xff\n", LLREGSTR(src2));
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
            else
            {
                OUTPUT_PARAMSTRING("or tmp4, %s, 0xffffff00\n", LLREGSTR(src2));
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
        }
    }
    else
    {
        if ((mnemonic == UD_Ior) || (mnemonic == UD_Ixor) || LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, 0x%x\n", instr, LLREGSTR(dst), LLREGSTR(src1), value >> 24);
        }
        else
        {
            OUTPUT_PARAMSTRING("%s %s, %s, 0x%x\n", instr, LLREGSTR(dst), LLREGSTR(src1), 0xffffff00 | (value >> 24));
        }
    }

    if (Tflags_to_write & ~FL_ADJUST)
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

        SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 8, 0, mnemonic, Tflags_to_write & ~FL_ADJUST);
    }

    return 0;

#undef src2shift
#undef value
}

// and, or, xor, test
// trashes LR_TMP4
static int SR_llasm_helper_and_8h(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src1, enum ll_regs src2, unsigned int src2shiftvalue)
{
    const char *instr;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP4), dst, src1, src2);

#define src2shift src2shiftvalue
#define value src2shiftvalue

    if ((mnemonic == UD_Itest) && (((Tflags_to_write & FL_INST_MASK) == FL_INST_Z) || ((Tflags_to_write & FL_INST_MASK) == FL_INST_A)))
    {
        if (src2 != LR_NONE)
        {
            if (src2shift)
            {
                if (src1 == src2)
                {
                    OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff00\n", LLREGSTR(src1));
                }
                else
                {
                    OUTPUT_PARAMSTRING("and %s, %s, %s\n", LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
                    OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff00\n", LLREGSTR(dst));
                }
            }
            else
            {
                OUTPUT_PARAMSTRING("shl tmp4, %s, 8\n", LLREGSTR(src2));
                OUTPUT_PARAMSTRING("and %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(src1));
                OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xff00\n", LLREGSTR(dst));
            }
        }
        else
        {
            OUTPUT_PARAMSTRING("and tmpcnd, %s, 0x%x\n", LLREGSTR(src1), (value >> 16) & 0xff00);
        }

        Tflags_to_write = 0;

        return 1;
    }

    if (mnemonic == UD_Ior)
    {
        instr = "or";
    }
    else if (mnemonic == UD_Ixor)
    {
        instr = "xor";
    }
    else
    {
        instr = "and";
    }

    if (src2 != LR_NONE)
    {
        if (src2shift)
        {
            if ((src1 == src2) && (mnemonic == UD_Ixor) && !LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("and %s, %s, 0xffff00ff\n", LLREGSTR(dst), LLREGSTR(src1));
            }
            else if (LLTEMPREG(dst) || (src1 == src2))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, %s\n", instr, LLREGSTR(dst), LLREGSTR(src1), LLREGSTR(src2));
            }
            else if ((mnemonic == UD_Ior) || (mnemonic == UD_Ixor))
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, 0xff00\n", LLREGSTR(src2));
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
            else
            {
                OUTPUT_PARAMSTRING("or tmp4, %s, 0xffff00ff\n", LLREGSTR(src2));
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
        }
        else
        {
            OUTPUT_PARAMSTRING("shl tmp4, %s, 8\n", LLREGSTR(src2));

            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
            else if ((mnemonic == UD_Ior) || (mnemonic == UD_Ixor))
            {
                OUTPUT_STRING("and tmp4, tmp4, 0xff00\n");
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
            else
            {
                OUTPUT_STRING("or tmp4, tmp4, 0xffff00ff\n");
                OUTPUT_PARAMSTRING("%s %s, %s, tmp4\n", instr, LLREGSTR(dst), LLREGSTR(src1));
            }
        }
    }
    else
    {
        if ((mnemonic == UD_Ior) || (mnemonic == UD_Ixor) || LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, 0x%x\n", instr, LLREGSTR(dst), LLREGSTR(src1), (value >> 16) & 0xff00);
        }
        else
        {
            OUTPUT_PARAMSTRING("%s %s, %s, 0x%x\n", instr, LLREGSTR(dst), LLREGSTR(src1), 0xffff00ff | ((value >> 16) & 0xff00));
        }
    }

    if (Tflags_to_write & ~FL_ADJUST)
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

        SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 8, 8, mnemonic, Tflags_to_write & ~FL_ADJUST);
    }

    return 0;

#undef src2shift
#undef value
}

// dec, inc
// trashes LR_TMP3, LR_TMP4
static int SR_llasm_helper_dec_32(enum ud_mnemonic_code mnemonic, enum ll_regs dst)
{
    const char *instr, *condsufix;
    int retval;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    retval = 0;

    switch (Tflags_to_write & FL_INST_MASK)
    {
        case FL_INST_Z:
            retval = 2;
            break;
        case FL_INST_S:
            retval = 3;
            break;

        case FL_INST_L:
            if (mnemonic == UD_Idec)
            {
                retval = 1;
                condsufix = "slt";
            }
            break;
        case FL_INST_G:
            if (mnemonic == UD_Idec)
            {
                retval = 1;
                condsufix = "sgt";
            }
            break;

        default:
            break;
    }

    if (retval)
    {
        if (retval == 1)
        {
            OUTPUT_PARAMSTRING("cmov%s %s, 1, tmpcnd, 0, 1\n", condsufix, LLREGSTR(dst));
        }

        Tflags_to_write = 0;
    }

    if (mnemonic == UD_Iinc)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    SR_disassemble_change_flags(pOutput, Tflags_to_write & ~FL_CARRY, 0, 0);

    if ( Tflags_to_write & FL_ADJUST )
    {
        OUTPUT_PARAMSTRING("mov tmp4, %s\n", LLREGSTR(dst));
    }

    if ( (Tflags_to_write & FL_OVERFLOW) && (mnemonic != UD_Iinc))
    {
        OUTPUT_PARAMSTRING("cmoveq %s, 0x80000000, tmp3, OF, 0\n", LLREGSTR(dst));
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    OUTPUT_PARAMSTRING("%s %s, %s, 1\n", instr, LLREGSTR(dst), LLREGSTR(dst));

    if ( (Tflags_to_write & FL_OVERFLOW) && (mnemonic == UD_Iinc))
    {
        OUTPUT_PARAMSTRING("cmoveq %s, 0x80000000, tmp3, OF, 0\n", LLREGSTR(dst));
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 32, 0, mnemonic, Tflags_to_write);

    if (retval == 2)
    {
        OUTPUT_PARAMSTRING("mov tmpcnd, %s\n", LLREGSTR(dst));
    }
    else if (retval == 3)
    {
        OUTPUT_PARAMSTRING("cmovslt %s, 0, tmpcnd, 0, 1\n", LLREGSTR(dst));
    }

    return retval;
}

// dec, inc
// trashes LR_TMP3, LR_TMP4
static int SR_llasm_helper_dec_16(enum ud_mnemonic_code mnemonic, enum ll_regs dst)
{
    const char *instr;
    int retval;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    retval = 0;

    if ((Tflags_to_write & FL_INST_MASK) == FL_INST_Z)
    {
        retval = 2;
        Tflags_to_write = 0;
    }

    if (mnemonic == UD_Iinc)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    SR_disassemble_change_flags(pOutput, Tflags_to_write & ~FL_CARRY, 0, 0);

    if ( Tflags_to_write & FL_ADJUST )
    {
        OUTPUT_PARAMSTRING("mov tmp4, %s\n", LLREGSTR(dst));
    }

    if (LLTEMPREG(dst))
    {
        OUTPUT_PARAMSTRING("%s %s, %s, 1\n", instr, LLREGSTR(dst), LLREGSTR(dst));
    }
    else
    {
        OUTPUT_PARAMSTRING("%s tmp3, %s, 1\n", instr, LLREGSTR(dst));
        OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
    }

    if (Tflags_to_write & FL_OVERFLOW)
    {
        OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff\n", LLREGSTR(dst));
        OUTPUT_PARAMSTRING("cmoveq tmp3, 0x%x, tmp3, OF, 0\n", (mnemonic == UD_Iinc)?0x8000:0x7fff);
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 16, 0, mnemonic, Tflags_to_write);

    if (retval == 2)
    {
        OUTPUT_PARAMSTRING("and tmpcnd, %s, 0xffff\n", LLREGSTR(dst));
    }

    return retval;
}

// dec, inc
// trashes LR_TMP3, LR_TMP4
static int SR_llasm_helper_dec_8(enum ud_mnemonic_code mnemonic, enum ll_regs dst, unsigned int dstshift)
{
    const char *instr;
    int retval;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    retval = 0;

    if ((Tflags_to_write & FL_INST_MASK) == FL_INST_Z)
    {
        retval = 2;
        Tflags_to_write = 0;
    }

    if (mnemonic == UD_Iinc)
    {
        instr = "add";
    }
    else
    {
        instr = "sub";
    }

    SR_disassemble_change_flags(pOutput, Tflags_to_write & ~FL_CARRY, 0, 0);

    if ( Tflags_to_write & FL_ADJUST )
    {
        OUTPUT_PARAMSTRING("mov tmp4, %s\n", LLREGSTR(dst));
    }


    if (!dstshift)
    {
        if (LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, 1\n", instr, LLREGSTR(dst), LLREGSTR(dst));
        }
        else
        {
            OUTPUT_PARAMSTRING("%s tmp3, %s, 1\n", instr, LLREGSTR(dst));
            OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
        }
    }
    else
    {
        if (LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("%s %s, %s, 0x100\n", instr, LLREGSTR(dst), LLREGSTR(dst));
        }
        else
        {
            OUTPUT_PARAMSTRING("%s tmp3, %s, 0x100\n", instr, LLREGSTR(dst));
            OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
        }
    }

    if (Tflags_to_write & FL_OVERFLOW)
    {
        OUTPUT_PARAMSTRING("and tmp3, %s, 0x%x\n", LLREGSTR(dst), 0xff << dstshift);
        OUTPUT_PARAMSTRING("cmoveq tmp3, 0x%x, tmp3, OF, 0\n", ((mnemonic == UD_Iinc)?0x80:0x7f) << dstshift);
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 8, dstshift, mnemonic, Tflags_to_write);

    if (retval == 2)
    {
        OUTPUT_PARAMSTRING("and tmpcnd, %s, 0x%x\n", LLREGSTR(dst), 0xff << dstshift);
    }

    return retval;
}

// neg
// trashes LR_TMP3, LR_TMP4
static void SR_llasm_helper_neg_32(enum ll_regs dst)
{
    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

    if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
    {
        OUTPUT_PARAMSTRING("mov tmp4, %s\n", LLREGSTR(dst));
    }

    if (Tflags_to_write & FL_CARRY)
    {
        OUTPUT_PARAMSTRING("cmovz %s, tmp3, 0, CF\n", LLREGSTR(dst));
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    OUTPUT_PARAMSTRING("sub %s, 0, %s\n", LLREGSTR(dst), LLREGSTR(dst));

    if (Tflags_to_write & FL_OVERFLOW)
    {
        OUTPUT_PARAMSTRING("and tmp3, %s, tmp4\n", LLREGSTR(dst));
        OUTPUT_STRING("and tmp3, tmp3, 0x80000000\n");
        OUTPUT_STRING("cmovz tmp3, tmp3, 0, OF\n");
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 32, 0, UD_Ineg, Tflags_to_write);
}

// neg
// trashes LR_TMP3, LR_TMP4
static void SR_llasm_helper_neg_16(enum ll_regs dst)
{
    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

    if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
    {
        OUTPUT_PARAMSTRING("mov tmp4, %s\n", LLREGSTR(dst));
    }

    if (Tflags_to_write & FL_CARRY)
    {
        OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff\n", LLREGSTR(dst));
        OUTPUT_STRING("cmovz tmp3, tmp3, 0, CF\n");
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    if (LLTEMPREG(dst))
    {
        OUTPUT_PARAMSTRING("sub %s, 0, %s\n", LLREGSTR(dst), LLREGSTR(dst));
    }
    else
    {
        OUTPUT_PARAMSTRING("sub tmp3, 0, %s\n", LLREGSTR(dst));
        OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
    }

    if (Tflags_to_write & FL_OVERFLOW)
    {
        OUTPUT_PARAMSTRING("and tmp3, %s, tmp4\n", LLREGSTR(dst));
        OUTPUT_STRING("and tmp3, tmp3, 0x8000\n");
        OUTPUT_STRING("cmovz tmp3, tmp3, 0, OF\n");
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 16, 0, UD_Ineg, Tflags_to_write);
}

// neg
// trashes LR_TMP3, LR_TMP4
static void SR_llasm_helper_neg_8(enum ll_regs dst, unsigned int dstshift)
{
    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);

    if (Tflags_to_write & (FL_ADJUST | FL_OVERFLOW))
    {
        OUTPUT_PARAMSTRING("mov tmp4, %s\n", LLREGSTR(dst));
    }

    if (Tflags_to_write & FL_CARRY)
    {
        OUTPUT_PARAMSTRING("and tmp3, %s, 0x%x\n", LLREGSTR(dst), 0xff << dstshift);
        OUTPUT_STRING("cmovz tmp3, tmp3, 0, CF\n");
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    if (!dstshift)
    {
        if (LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("sub %s, 0, %s\n", LLREGSTR(dst), LLREGSTR(dst));
        }
        else
        {
            OUTPUT_PARAMSTRING("sub tmp3, 0, %s\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
        }
    }
    else
    {
        OUTPUT_PARAMSTRING("and tmp3, %s, 0xff00\n", LLREGSTR(dst));
        OUTPUT_STRING("sub tmp3, 0, tmp3\n");
        OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
    }

    if ( Tflags_to_write & FL_OVERFLOW )
    {
        OUTPUT_PARAMSTRING("and tmp3, %s, tmp4\n", LLREGSTR(dst));
        OUTPUT_PARAMSTRING("and tmp3, tmp3, 0x%x\n", 0x80 << dstshift);
        OUTPUT_STRING("cmovz tmp3, tmp3, 0, OF\n");
        OUTPUT_STRING("or eflags, eflags, tmp3\n")
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 8, dstshift, UD_Ineg, Tflags_to_write);
}

// rol, ror
// trashes LR_TMP3, LR_TMP4
static void SR_llasm_helper_rol_32(enum ud_mnemonic_code mnemonic, enum ll_regs dst, uint32_t value)
{
    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    if (value == 0) return;

    if ((Tflags_to_write & FL_CARRY) || ((Tflags_to_write & FL_OVERFLOW) && (value == 1)))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
    }

    if (mnemonic == UD_Iror)
    {
        if ((Tflags_to_write & FL_CARRY) && (value == 1))
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, CF\n", LLREGSTR(dst));
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, 31\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("xor tmp3, tmp3, %s\n", LLREGSTR(dst));
            OUTPUT_STRING("and tmp3, tmp3, 1\n");
            OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT\n");
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        OUTPUT_PARAMSTRING("lshr tmp3, %s, %i\n", LLREGSTR(dst), value);
        OUTPUT_PARAMSTRING("shl tmp4, %s, %i\n", LLREGSTR(dst), 32 - value);
        OUTPUT_PARAMSTRING("or %s, tmp3, tmp4\n", LLREGSTR(dst));

        if ((Tflags_to_write & FL_CARRY) && (value != 1))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, 31 - CF_SHIFT\n", LLREGSTR(dst));
            OUTPUT_STRING(";and tmp3, tmp3, CF\n");
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }
    }
    else
    {
        OUTPUT_PARAMSTRING("shl tmp3, %s, %i\n", LLREGSTR(dst), value);
        OUTPUT_PARAMSTRING("lshr tmp4, %s, %i\n", LLREGSTR(dst), 32 - value);
        OUTPUT_PARAMSTRING("or %s, tmp3, tmp4\n", LLREGSTR(dst));

        if (Tflags_to_write & FL_CARRY)
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, CF\n", LLREGSTR(dst));
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, 31\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("xor tmp3, tmp3, %s\n", LLREGSTR(dst));
            OUTPUT_STRING("and tmp3, tmp3, 1\n");
            OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT\n");
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }
    }
}

// rol, ror
// trashes LR_TMP3, LR_TMP4
static void SR_llasm_helper_rol_16(enum ud_mnemonic_code mnemonic, enum ll_regs dst, uint32_t value)
{
    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    if (value == 0) return;

    if ((Tflags_to_write & FL_CARRY) || ((Tflags_to_write & FL_OVERFLOW) && (value == 1)))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
    }

    if (mnemonic == UD_Iror)
    {
        if ((Tflags_to_write & FL_CARRY) && (value == 1))
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, CF\n", LLREGSTR(dst));
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, 15\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("xor tmp3, tmp3, %s\n", LLREGSTR(dst));
            OUTPUT_STRING("and tmp3, tmp3, 1\n");
            OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT\n");
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        OUTPUT_PARAMSTRING("and tmp3, %s, 0xffff\n", LLREGSTR(dst));
        OUTPUT_PARAMSTRING("lshr tmp3, tmp3, %i\n", value);
        OUTPUT_PARAMSTRING("shl tmp4, %s, %i\n", LLREGSTR(dst), 16 - value);
        if (LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("or %s, tmp3, tmp4\n", LLREGSTR(dst));
        }
        else
        {
            OUTPUT_STRING("or tmp3, tmp3, tmp4\n");
            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
        }

        if ((Tflags_to_write & FL_CARRY) && (value != 1))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, 15 - CF_SHIFT\n", LLREGSTR(dst));
            OUTPUT_STRING("and tmp3, tmp3, CF\n");
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }
    }
    else
    {
        OUTPUT_PARAMSTRING("shl tmp3, %s, %i\n", LLREGSTR(dst), value);
        OUTPUT_PARAMSTRING("and tmp4, %s, 0xffff\n", LLREGSTR(dst));
        OUTPUT_PARAMSTRING("lshr tmp4, tmp4, %i\n", 16 - value);
        if (LLTEMPREG(dst))
        {
            OUTPUT_PARAMSTRING("or %s, tmp3, tmp4\n", LLREGSTR(dst));
        }
        else
        {
            OUTPUT_STRING("or tmp3, tmp3, tmp4\n");
            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
        }

        if (Tflags_to_write & FL_CARRY)
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, CF\n", LLREGSTR(dst));
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, 15\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("xor tmp3, tmp3, %s\n", LLREGSTR(dst));
            OUTPUT_STRING("and tmp3, tmp3, 1\n");
            OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT\n");
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }
    }
}

// rol, ror
// trashes LR_TMP3, LR_TMP4
static void SR_llasm_helper_rol_8(enum ud_mnemonic_code mnemonic, enum ll_regs dst, unsigned int dstshift, uint32_t value)
{
    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    if (value == 0) return;

    if ((Tflags_to_write & FL_CARRY) || ((Tflags_to_write & FL_OVERFLOW) && (value == 1)))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write & (FL_CARRY | FL_OVERFLOW), 0, 0);
    }

    if (mnemonic == UD_Iror)
    {
        if ((Tflags_to_write & FL_CARRY) && (value == 1) && !dstshift)
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, CF\n", LLREGSTR(dst));
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, 7\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("xor tmp3, tmp3, %s\n", LLREGSTR(dst));
            if (dstshift)
            {
                OUTPUT_STRING("and tmp3, tmp3, 0x100\n");
                OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT - 8\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n");
            }
            else
            {
                OUTPUT_STRING("and tmp3, tmp3, 1\n");
                OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n");
            }
        }

        if (dstshift)
        {
            OUTPUT_PARAMSTRING("and tmp4, %s, 0xff00\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("lshr tmp3, tmp4, %i\n", value);
            OUTPUT_PARAMSTRING("shl tmp4, tmp4, %i\n", 8 - value);
            OUTPUT_STRING("or tmp3, tmp3, tmp4\n");
            OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
        }
        else
        {
            OUTPUT_PARAMSTRING("and tmp3, %s, 0xff\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("lshr tmp3, tmp3, %i\n", value);
            OUTPUT_PARAMSTRING("shl tmp4, %s, %i\n", LLREGSTR(dst), 8 - value);
            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("or %s, tmp3, tmp4\n", LLREGSTR(dst));
            }
            else
            {
                OUTPUT_STRING("or tmp3, tmp3, tmp4\n");
                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            }
        }

        if ((Tflags_to_write & FL_CARRY) && ((value != 1) || dstshift))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, %i - CF_SHIFT\n", LLREGSTR(dst), 7 + dstshift);
            OUTPUT_STRING("and tmp3, tmp3, CF\n");
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }
    }
    else
    {
        if (dstshift)
        {
            OUTPUT_PARAMSTRING("and tmp4, %s, 0xff00\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("shl tmp3, tmp4, %i\n", value);
            OUTPUT_PARAMSTRING("lshr tmp4, tmp4, %i\n", 8 - value);
            OUTPUT_STRING("or tmp3, tmp3, tmp4\n");
            OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
        }
        else
        {
            OUTPUT_PARAMSTRING("shl tmp3, %s, %i\n", LLREGSTR(dst), value);
            OUTPUT_PARAMSTRING("and tmp4, %s, 0xff\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("lshr tmp4, tmp4, %i\n", 8 - value);
            if (LLTEMPREG(dst))
            {
                OUTPUT_PARAMSTRING("or %s, tmp3, tmp4\n", LLREGSTR(dst));
            }
            else
            {
                OUTPUT_STRING("or tmp3, tmp3, tmp4\n");
                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp3\n", LLREGSTR(dst), LLREGSTR(dst));
            }
        }

        if (Tflags_to_write & FL_CARRY)
        {
            if (dstshift)
            {
                OUTPUT_PARAMSTRING("lshr tmp3, %s, %i\n", LLREGSTR(dst), dstshift);
                OUTPUT_STRING("and tmp3, tmp3, CF\n");
            }
            else
            {
                OUTPUT_PARAMSTRING("and tmp3, %s, CF\n", LLREGSTR(dst));
            }
            OUTPUT_STRING("or eflags, eflags, tmp3\n");
        }

        if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
        {
            OUTPUT_PARAMSTRING("lshr tmp3, %s, 7\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("xor tmp3, tmp3, %s\n", LLREGSTR(dst));
            if (dstshift)
            {
                OUTPUT_STRING("and tmp3, tmp3, 0x100\n");
                OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT - 8\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n");
            }
            else
            {
                OUTPUT_STRING("and tmp3, tmp3, 1\n");
                OUTPUT_STRING("shl tmp3, tmp3, OF_SHIFT\n");
                OUTPUT_STRING("or eflags, eflags, tmp3\n");
            }
        }
    }
}

// sal, sar, shl, shr
// trashes LR_TMP4
static void SR_llasm_helper_sal_32(enum ud_mnemonic_code mnemonic, enum ll_regs dst, uint32_t value)
{
    const char *instr;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    if (mnemonic == UD_Isar) instr = "ashr";
    else if (mnemonic == UD_Ishr) instr = "lshr";
    else instr = "shl";

    if ((Tflags_to_write & ~(FL_ADJUST | FL_OVERFLOW)) || ((Tflags_to_write & FL_OVERFLOW) && (value == 1)))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);
    }

    if (Tflags_to_write & FL_CARRY)
    {
        if ((mnemonic == UD_Isar) || (mnemonic == UD_Ishr))
        {
            if (value == 1)
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, CF\n", LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("lshr tmp4, %s, %i\n", LLREGSTR(dst), value - 1);
                OUTPUT_STRING("and tmp4, tmp4, CF\n");
            }
        }
        else
        {
            OUTPUT_PARAMSTRING("lshr tmp4, %s, %i\n", LLREGSTR(dst), 32 - value);
            if (value != 1)
            {
                OUTPUT_STRING("and tmp4, tmp4, CF\n");
            }
        }
        OUTPUT_STRING("or eflags, eflags, tmp4\n")
    }

    if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
    {
        if (mnemonic == UD_Isar)
        {
        }
        else if (mnemonic == UD_Ishr)
        {
            OUTPUT_PARAMSTRING("and tmp4, %s, 0x80000000\n", LLREGSTR(dst));
            OUTPUT_STRING("cmovz tmp4, tmp4, 0, OF\n");
            OUTPUT_STRING("or eflags, eflags, tmp4\n");
        }
        else
        {
            OUTPUT_PARAMSTRING("mov tmp4, %s\n", LLREGSTR(dst));
        }
    }

    OUTPUT_PARAMSTRING("%s %s, %s, %i\n", instr, LLREGSTR(dst), LLREGSTR(dst), value);

    if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
    {
        if (mnemonic == UD_Isar)
        {
        }
        else if (mnemonic == UD_Ishr)
        {
        }
        else
        {
            OUTPUT_PARAMSTRING("xor tmp4, tmp4, %s\n", LLREGSTR(dst));
            OUTPUT_STRING("and tmp4, tmp4, 0x80000000\n");
            OUTPUT_STRING("cmovz tmp4, tmp4, 0, OF\n");
            OUTPUT_STRING("or eflags, eflags, tmp4\n");
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 32, 0, mnemonic, Tflags_to_write & ~FL_ADJUST);
}

// sal, sar, shl, shr
// trashes LR_TMP4
static void SR_llasm_helper_sal_16(enum ud_mnemonic_code mnemonic, enum ll_regs dst, uint32_t value)
{
    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    if ((Tflags_to_write & ~(FL_ADJUST | FL_OVERFLOW)) || ((Tflags_to_write & FL_OVERFLOW) && (value == 1)))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);
    }

    if (Tflags_to_write & FL_CARRY)
    {
        if ((mnemonic == UD_Isar) || (mnemonic == UD_Ishr))
        {
            if (value == 1)
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, CF\n", LLREGSTR(dst));
                OUTPUT_STRING("or eflags, eflags, tmp4\n")
            }
            else if (value <= 16)
            {
                OUTPUT_PARAMSTRING("lshr tmp4, %s, %i\n", LLREGSTR(dst), value - 1);
                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp4\n")
            }
            else
            {
                if (mnemonic == UD_Isar)
                {
                    OUTPUT_PARAMSTRING("lshr tmp4, %s, 15\n", LLREGSTR(dst));
                    OUTPUT_STRING("and tmp4, tmp4, CF\n");
                    OUTPUT_STRING("or eflags, eflags, tmp4\n")
                }
            }
        }
        else
        {
            if (value == 16)
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, CF\n", LLREGSTR(dst));
                OUTPUT_STRING("or eflags, eflags, tmp4\n")
            }
            else if (value < 16)
            {
                OUTPUT_PARAMSTRING("lshr tmp4, %s, %i\n", LLREGSTR(dst), 16 - value);
                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp4\n")
            }
        }
    }

    if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
    {
        if (mnemonic == UD_Isar)
        {
        }
        else if (mnemonic == UD_Ishr)
        {
            OUTPUT_PARAMSTRING("and tmp4, %s, 0x8000\n", LLREGSTR(dst));
            OUTPUT_STRING("cmovz tmp4, tmp4, 0, OF\n");
            OUTPUT_STRING("or eflags, eflags, tmp4\n");
        }
        else
        {
            OUTPUT_PARAMSTRING("shl tmp4, %s, 1\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("xor tmp4, tmp4, %s\n", LLREGSTR(dst));
            OUTPUT_STRING("and tmp4, tmp4, 0x8000\n");
            OUTPUT_STRING("cmovz tmp4, tmp4, 0, OF\n");
            OUTPUT_STRING("or eflags, eflags, tmp4\n");
        }
    }

    if (LLTEMPREG(dst))
    {
        if (mnemonic == UD_Isar)
        {
            OUTPUT_PARAMSTRING("ext16s %s, %s\n", LLREGSTR(dst), LLREGSTR(dst));
            OUTPUT_PARAMSTRING("ashr %s, %s, %i\n", LLREGSTR(dst), LLREGSTR(dst), value);
        }
        else if (mnemonic == UD_Ishr)
        {
            if (value >= 16)
            {
                OUTPUT_PARAMSTRING("mov %s, 0\n", LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("and %s, %s, 0xffff\n", LLREGSTR(dst), LLREGSTR(dst));
                OUTPUT_PARAMSTRING("lshr %s, %s, %i\n", LLREGSTR(dst), LLREGSTR(dst), value);
            }
        }
        else
        {
            if (value >= 16)
            {
                OUTPUT_PARAMSTRING("mov %s, 0\n", LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("shl %s, %s, %i\n", LLREGSTR(dst), LLREGSTR(dst), value);
            }
        }
    }
    else
    {
        if (mnemonic == UD_Isar)
        {
            OUTPUT_PARAMSTRING("ext16s tmp4, %s\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("ashr tmp4, tmp4, %i\n", value);
            OUTPUT_PARAMSTRING("ins16 %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
        }
        else if (mnemonic == UD_Ishr)
        {
            if (value >= 16)
            {
                OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", LLREGSTR(dst), LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, 0xffff\n", LLREGSTR(dst));
                OUTPUT_PARAMSTRING("lshr tmp4, tmp4, %i\n", value);
                OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", LLREGSTR(dst), LLREGSTR(dst));
                OUTPUT_PARAMSTRING("or %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
            }
        }
        else
        {
            if (value >= 16)
            {
                OUTPUT_PARAMSTRING("and %s, %s, 0xffff0000\n", LLREGSTR(dst), LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("shl tmp4, %s, %i\n", LLREGSTR(dst), value);
                OUTPUT_PARAMSTRING("ins16 %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
            }
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 16, 0, mnemonic, Tflags_to_write & ~FL_ADJUST);
}

// sal, sar, shl, shr
// trashes LR_TMP4
static void SR_llasm_helper_sal_8(enum ud_mnemonic_code mnemonic, enum ll_regs dst, unsigned int dstshift, uint32_t value)
{
    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP4), dst, LR_NONE, LR_NONE);

    if ((Tflags_to_write & ~(FL_ADJUST | FL_OVERFLOW)) || ((Tflags_to_write & FL_OVERFLOW) && (value == 1)))
    {
        SR_disassemble_change_flags(pOutput, Tflags_to_write, 0, 0);
    }

    if (Tflags_to_write & FL_CARRY)
    {
        if ((mnemonic == UD_Isar) || (mnemonic == UD_Ishr))
        {
            if ((value == 1) && (dstshift == 0))
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, CF\n", LLREGSTR(dst));
                OUTPUT_STRING("or eflags, eflags, tmp4\n")
            }
            else if (value <= 8)
            {
                OUTPUT_PARAMSTRING("lshr tmp4, %s, %i\n", LLREGSTR(dst), dstshift + value - 1);
                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp4\n")
            }
            else
            {
                if (mnemonic == UD_Isar)
                {
                    OUTPUT_PARAMSTRING("lshr tmp4, %s, %i\n", LLREGSTR(dst), 7 + dstshift);
                    OUTPUT_STRING("and tmp4, tmp4, CF\n");
                    OUTPUT_STRING("or eflags, eflags, tmp4\n")
                }
            }
        }
        else
        {
            if ((value == 8) && (dstshift == 0))
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, CF\n", LLREGSTR(dst));
                OUTPUT_STRING("or eflags, eflags, tmp4\n")
            }
            else if (value <= 8)
            {
                OUTPUT_PARAMSTRING("lshr tmp4, %s, %i\n", LLREGSTR(dst), dstshift + 8 - value);
                OUTPUT_STRING("and tmp4, tmp4, CF\n");
                OUTPUT_STRING("or eflags, eflags, tmp4\n")
            }
        }
    }

    if ((Tflags_to_write & FL_OVERFLOW) && (value == 1))
    {
        if (mnemonic == UD_Isar)
        {
        }
        else if (mnemonic == UD_Ishr)
        {
            OUTPUT_PARAMSTRING("and tmp4, %s, 0x%x\n", LLREGSTR(dst), 0x80 << dstshift);
            OUTPUT_STRING("cmovz tmp4, tmp4, 0, OF\n");
            OUTPUT_STRING("or eflags, eflags, tmp4\n");
        }
        else
        {
            OUTPUT_PARAMSTRING("shl tmp4, %s, 1\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("xor tmp4, tmp4, %s\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("and tmp4, tmp4, 0x%x\n", 0x80 << dstshift);
            OUTPUT_STRING("cmovz tmp4, tmp4, 0, OF\n");
            OUTPUT_STRING("or eflags, eflags, tmp4\n");
        }
    }


    if (dstshift)
    {
        if (mnemonic == UD_Isar)
        {
            OUTPUT_PARAMSTRING("ext16s tmp4, %s\n", LLREGSTR(dst));
            OUTPUT_PARAMSTRING("ashr tmp4, tmp4, %i\n", value);
            OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
        }
        else if (mnemonic == UD_Ishr)
        {
            if (value >= 8)
            {
                OUTPUT_PARAMSTRING("and %s, %s, 0xffff00ff\n", LLREGSTR(dst), LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, 0xff00\n", LLREGSTR(dst));
                OUTPUT_PARAMSTRING("lshr tmp4, tmp4, %i\n", value);
                OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
            }
        }
        else
        {
            if (value >= 8)
            {
                OUTPUT_PARAMSTRING("and %s, %s, 0xffff00ff\n", LLREGSTR(dst), LLREGSTR(dst));
            }
            else
            {
                OUTPUT_PARAMSTRING("and tmp4, %s, 0xff00\n", LLREGSTR(dst));
                OUTPUT_PARAMSTRING("shl tmp4, tmp4, %i\n", value);
                OUTPUT_PARAMSTRING("ins8hh %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
            }
        }
    }
    else
    {
        if (LLTEMPREG(dst))
        {
            if (mnemonic == UD_Isar)
            {
                OUTPUT_PARAMSTRING("ext8s %s, %s\n", LLREGSTR(dst), LLREGSTR(dst));
                OUTPUT_PARAMSTRING("ashr %s, %s, %i\n", LLREGSTR(dst), LLREGSTR(dst), value);
            }
            else if (mnemonic == UD_Ishr)
            {
                if (value >= 8)
                {
                    OUTPUT_PARAMSTRING("mov %s, 0\n", LLREGSTR(dst));
                }
                else
                {
                    OUTPUT_PARAMSTRING("and %s, %s, 0xff\n", LLREGSTR(dst), LLREGSTR(dst));
                    OUTPUT_PARAMSTRING("lshr %s, %s, %i\n", LLREGSTR(dst), LLREGSTR(dst), value);
                }
            }
            else
            {
                if (value >= 8)
                {
                    OUTPUT_PARAMSTRING("mov %s, 0\n", LLREGSTR(dst));
                }
                else
                {
                    OUTPUT_PARAMSTRING("shl %s, %s, %i\n", LLREGSTR(dst), LLREGSTR(dst), value);
                }
            }
        }
        else
        {
            if (mnemonic == UD_Isar)
            {
                OUTPUT_PARAMSTRING("ext8s tmp4, %s\n", LLREGSTR(dst));
                OUTPUT_PARAMSTRING("ashr tmp4, tmp4, %i\n", value);
                OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
            }
            else if (mnemonic == UD_Ishr)
            {
                if (value >= 8)
                {
                    OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", LLREGSTR(dst), LLREGSTR(dst));
                }
                else
                {
                    OUTPUT_PARAMSTRING("and tmp4, %s, 0xff\n", LLREGSTR(dst));
                    OUTPUT_PARAMSTRING("lshr tmp4, tmp4, %i\n", value);
                    OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", LLREGSTR(dst), LLREGSTR(dst));
                    OUTPUT_PARAMSTRING("or %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
                }
            }
            else
            {
                if (value >= 8)
                {
                    OUTPUT_PARAMSTRING("and %s, %s, 0xffffff00\n", LLREGSTR(dst), LLREGSTR(dst));
                }
                else
                {
                    OUTPUT_PARAMSTRING("shl tmp4, %s, %i\n", LLREGSTR(dst), value);
                    OUTPUT_PARAMSTRING("ins8ll %s, %s, tmp4\n", LLREGSTR(dst), LLREGSTR(dst));
                }
            }
        }
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 8, dstshift, mnemonic, Tflags_to_write & ~FL_ADJUST);
}

// shld, shrd of 32 bits: dst = dst shifted by the count, filled from src
// value: the count (1-31), or 0 when the count (1-31) is in LR_TMP1
// sets CF (the last bit shifted out of dst), OF (a change of the sign bit;
// defined for a count of 1), SF, ZF, PF; AF is undefined
// dst, src != LR_TMP1, LR_TMP2, LR_TMP3 (src may be dst)
// trashes LR_TMP1, LR_TMP2, LR_TMP3
static void SR_llasm_helper_shxd_32(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src, uint32_t value)
{
    uint_fast32_t flags;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP1) | LR_MASK(LR_TMP2) | LR_MASK(LR_TMP3), dst, src, LR_NONE);

    flags = Tflags_to_write & ~FL_ADJUST;
    if ((value > 1) && !(flags & ~FL_OVERFLOW))
    {
        // OF is undefined for a count above 1
        flags = 0;
    }

    if (flags)
    {
        SR_disassemble_change_flags(pOutput, flags, 0, 0);
    }

    if (flags & FL_CARRY)
    {
        if (mnemonic == UD_Ishld)
        {
            if (value)
            {
                OUTPUT_PARAMSTRING("lshr tmp3, %s, %i\n", LLREGSTR(dst), 32 - value);
            }
            else
            {
                OUTPUT_STRING("sub tmp3, 32, tmp1\n");
                OUTPUT_PARAMSTRING("lshr tmp3, %s, tmp3\n", LLREGSTR(dst));
            }
        }
        else
        {
            if (value)
            {
                OUTPUT_PARAMSTRING("lshr tmp3, %s, %i\n", LLREGSTR(dst), value - 1);
            }
            else
            {
                OUTPUT_STRING("sub tmp3, tmp1, 1\n");
                OUTPUT_PARAMSTRING("lshr tmp3, %s, tmp3\n", LLREGSTR(dst));
            }
        }
        OUTPUT_STRING("and tmp3, tmp3, CF\n");
        OUTPUT_STRING("or eflags, eflags, tmp3\n");
    }

    if (flags & FL_OVERFLOW)
    {
        OUTPUT_PARAMSTRING("mov tmp3, %s\n", LLREGSTR(dst));
    }

    if (value)
    {
        OUTPUT_PARAMSTRING("%s tmp1, %s, %i\n", (mnemonic == UD_Ishld) ? "shl" : "lshr", LLREGSTR(dst), value);
        OUTPUT_PARAMSTRING("%s tmp2, %s, %i\n", (mnemonic == UD_Ishld) ? "lshr" : "shl", LLREGSTR(src), 32 - value);
    }
    else
    {
        OUTPUT_STRING("sub tmp2, 32, tmp1\n");
        OUTPUT_PARAMSTRING("%s tmp1, %s, tmp1\n", (mnemonic == UD_Ishld) ? "shl" : "lshr", LLREGSTR(dst));
        OUTPUT_PARAMSTRING("%s tmp2, %s, tmp2\n", (mnemonic == UD_Ishld) ? "lshr" : "shl", LLREGSTR(src));
    }
    OUTPUT_PARAMSTRING("or %s, tmp1, tmp2\n", LLREGSTR(dst));

    if (flags & FL_OVERFLOW)
    {
        OUTPUT_PARAMSTRING("xor tmp3, tmp3, %s\n", LLREGSTR(dst));
        OUTPUT_STRING("and tmp3, tmp3, 0x80000000\n");
        OUTPUT_STRING("cmovz tmp3, tmp3, 0, OF\n");
        OUTPUT_STRING("or eflags, eflags, tmp3\n");
    }

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP3, 32, 0, mnemonic, flags);
}

// rcl, rcr of the size-bit value in LR_TMP1 (zero-extended) through CF; the result
// is in LR_TMP1 (zero-extended)
// value: the count masked to 5 bits, or -1 for the count in cl
// sets CF (the last bit rotated out), OF (defined for a count of 1)
// returns 0 when the count is a constant that rotates by nothing
// trashes LR_TMP2, LR_TMP3, LR_TMP4, LR_TMP5, LR_TMP6
static int SR_llasm_helper_rcx(enum ud_mnemonic_code mnemonic, unsigned int size, int value)
{
    uint_fast32_t flags;
    int count;

    flags = Tflags_to_write & (FL_CARRY | FL_OVERFLOW);

    if (value >= 0)
    {
        // the rotation goes through size + 1 bits
        count = value % (size + 1);
        if (count == 0)
        {
            OUTPUT_STRING("; rotate by 0: no operation\n");
            return 0;
        }
    }
    else
    {
        count = 0;

        OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
        if (size == 16)
        {
            OUTPUT_STRING("sub tmp3, tmp2, 17\n");
            OUTPUT_STRING("cmovugt tmp2, 16, tmp2, tmp3, tmp2\n");
        }
        else if (size == 8)
        {
            OUTPUT_STRING("sub tmp3, tmp2, 18\n");
            OUTPUT_STRING("cmovugt tmp2, 17, tmp2, tmp3, tmp2\n");
            OUTPUT_STRING("sub tmp3, tmp2, 9\n");
            OUTPUT_STRING("cmovugt tmp2, 8, tmp2, tmp3, tmp2\n");
        }
        // a count of 0 changes neither the value nor the flags
        OUTPUT_STRING("ifnz tmp2\n");
    }

    // tmp6: CF before
    OUTPUT_STRING("and tmp6, eflags, CF\n");

    if (size < 32)
    {
        // tmp3: CF:value, size + 1 bits
        OUTPUT_PARAMSTRING("shl tmp3, tmp6, %i\n", size);
        OUTPUT_STRING("or tmp3, tmp3, tmp1\n");

        if (count)
        {
            OUTPUT_PARAMSTRING("%s tmp4, tmp3, %i\n", (mnemonic == UD_Ircl) ? "shl" : "lshr", count);
            OUTPUT_PARAMSTRING("%s tmp5, tmp3, %i\n", (mnemonic == UD_Ircl) ? "lshr" : "shl", size + 1 - count);
        }
        else
        {
            OUTPUT_PARAMSTRING("sub tmp5, %i, tmp2\n", size + 1);
            OUTPUT_PARAMSTRING("%s tmp4, tmp3, tmp2\n", (mnemonic == UD_Ircl) ? "shl" : "lshr");
            OUTPUT_PARAMSTRING("%s tmp5, tmp3, tmp5\n", (mnemonic == UD_Ircl) ? "lshr" : "shl");
        }
        OUTPUT_STRING("or tmp3, tmp4, tmp5\n");

        // tmp4: CF after (bit size), tmp3: the value
        OUTPUT_PARAMSTRING("lshr tmp4, tmp3, %i\n", size);
        OUTPUT_STRING("and tmp4, tmp4, 1\n");
        OUTPUT_PARAMSTRING("and tmp3, tmp3, 0x%x\n", (1u << size) - 1);
    }
    else
    {
        // a rotation of 33 bits by count = t + 1 (t: 0-31), with no shift by 32
        if (count)
        {
            OUTPUT_PARAMSTRING("mov tmp2, %i\n", count - 1);
        }
        else
        {
            OUTPUT_STRING("sub tmp2, tmp2, 1\n");
        }

        if (mnemonic == UD_Ircl)
        {
            OUTPUT_STRING("shl tmp3, tmp1, tmp2\n");
            OUTPUT_STRING("shl tmp3, tmp3, 1\n");
            OUTPUT_STRING("shl tmp4, tmp6, tmp2\n");
            OUTPUT_STRING("or tmp3, tmp3, tmp4\n");
            OUTPUT_STRING("sub tmp5, 31, tmp2\n");
            OUTPUT_STRING("lshr tmp5, tmp1, tmp5\n");
            OUTPUT_STRING("and tmp4, tmp5, 1\n");
            OUTPUT_STRING("lshr tmp5, tmp5, 1\n");
            OUTPUT_STRING("or tmp3, tmp3, tmp5\n");
        }
        else
        {
            OUTPUT_STRING("lshr tmp3, tmp1, tmp2\n");
            OUTPUT_STRING("and tmp4, tmp3, 1\n");
            OUTPUT_STRING("lshr tmp3, tmp3, 1\n");
            OUTPUT_STRING("sub tmp2, 31, tmp2\n");
            OUTPUT_STRING("shl tmp5, tmp6, tmp2\n");
            OUTPUT_STRING("or tmp3, tmp3, tmp5\n");
            OUTPUT_STRING("shl tmp5, tmp1, tmp2\n");
            OUTPUT_STRING("shl tmp5, tmp5, 1\n");
            OUTPUT_STRING("or tmp3, tmp3, tmp5\n");
        }
    }

    if (flags & FL_OVERFLOW)
    {
        if (mnemonic == UD_Ircl)
        {
            // the sign of the result xor CF after
            OUTPUT_PARAMSTRING("lshr tmp5, tmp3, %i\n", size - 1);
            OUTPUT_STRING("xor tmp5, tmp5, tmp4\n");
        }
        else
        {
            // the sign of the value xor CF before
            OUTPUT_PARAMSTRING("lshr tmp5, tmp1, %i\n", size - 1);
            OUTPUT_STRING("xor tmp5, tmp5, tmp6\n");
        }
        OUTPUT_STRING("and tmp5, tmp5, 1\n");
        OUTPUT_STRING("cmovz tmp5, tmp5, 0, OF\n");
    }

    if (flags)
    {
        SR_disassemble_change_flags(pOutput, flags, 0, 0);
    }
    if (flags & FL_CARRY)
    {
        OUTPUT_STRING("or eflags, eflags, tmp4\n");
    }
    if (flags & FL_OVERFLOW)
    {
        OUTPUT_STRING("or eflags, eflags, tmp5\n");
    }

    OUTPUT_STRING("mov tmp1, tmp3\n");

    if (value < 0)
    {
        OUTPUT_STRING("endif\n");
    }

    return 1;
}

// the value of a general register of 32, 16 or 8 bits into dst, zero-extended
static void SR_llasm_helper_get_reg(enum ud_type base, enum ll_regs dst)
{
    if (base >= UD_R_EAX && base <= UD_R_EDI)
    {
        OUTPUT_PARAMSTRING("mov %s, %s\n", LLREGSTR(dst), X86REGSTR(base));
    }
    else if (base >= UD_R_AX && base <= UD_R_DI)
    {
        OUTPUT_PARAMSTRING("and %s, %s, 0xffff\n", LLREGSTR(dst), X862LLSTR(base));
    }
    else if (base >= UD_R_AH && base <= UD_R_BH)
    {
        OUTPUT_PARAMSTRING("lshr %s, %s, 8\n", LLREGSTR(dst), X862LLSTR(base));
        OUTPUT_PARAMSTRING("and %s, %s, 0xff\n", LLREGSTR(dst), LLREGSTR(dst));
    }
    else
    {
        OUTPUT_PARAMSTRING("and %s, %s, 0xff\n", LLREGSTR(dst), X862LLSTR(base));
    }
}

// the low 32, 16 or 8 bits of src into a general register of that size
static void SR_llasm_helper_set_reg(enum ud_type base, enum ll_regs src)
{
    if (base >= UD_R_EAX && base <= UD_R_EDI)
    {
        OUTPUT_PARAMSTRING("mov %s, %s\n", X86REGSTR(base), LLREGSTR(src));
    }
    else if (base >= UD_R_AX && base <= UD_R_DI)
    {
        OUTPUT_PARAMSTRING("ins16 %s, %s, %s\n", X862LLSTR(base), X862LLSTR(base), LLREGSTR(src));
    }
    else if (base >= UD_R_AH && base <= UD_R_BH)
    {
        OUTPUT_PARAMSTRING("ins8hl %s, %s, %s\n", X862LLSTR(base), X862LLSTR(base), LLREGSTR(src));
    }
    else
    {
        OUTPUT_PARAMSTRING("ins8ll %s, %s, %s\n", X862LLSTR(base), X862LLSTR(base), LLREGSTR(src));
    }
}

// a value of 32, 16 or 8 bits from memory into dst, zero-extended
// trashes LR_TMP0
static void SR_llasm_helper_read_mem(const struct madr_result *res, unsigned int size, enum ll_regs dst)
{
    if (size == 32) SR_disassemble_read_mem_word(pOutput, res, dst);
    else if (size == 16) SR_disassemble_read_mem_halfword(pOutput, res, dst, READ16TO32ZERO);
    else SR_disassemble_read_mem_byte(pOutput, res, dst, READ8TO32ZERO);
    pOutput += strlen(pOutput);
}

// the low 32, 16 or 8 bits of src into memory
// trashes LR_TMP0
static void SR_llasm_helper_write_mem(const struct madr_result *res, unsigned int size, enum ll_regs src)
{
    if (size == 32) SR_disassemble_write_mem_word(pOutput, res, src);
    else if (size == 16) SR_disassemble_write_mem_halfword(pOutput, res, src);
    else SR_disassemble_write_mem_byte(pOutput, res, src, WRITE8LOW);
    pOutput += strlen(pOutput);
}

// shld, shrd of 16 bits: the value in dst (zero-extended) shifted by the count, filled from
// src (zero-extended); the result in dst (zero-extended)
// value: the count (1-31), or 0 when the count (1-31) is in LR_TMP1; a count above 16 gives
// an undefined result (and flags), here without a shift by 32 or more
// sets CF, OF (defined for a count of 1), SF, ZF, PF; AF is undefined
// dst, src != LR_TMP1 - LR_TMP5
// trashes LR_TMP1 - LR_TMP5
static void SR_llasm_helper_shxd_16(enum ud_mnemonic_code mnemonic, enum ll_regs dst, enum ll_regs src, uint32_t value)
{
    uint_fast32_t flags;

    SR_llasm_check_trashed(__func__, LR_MASK(LR_TMP1) | LR_MASK(LR_TMP2) | LR_MASK(LR_TMP3) | LR_MASK(LR_TMP4) | LR_MASK(LR_TMP5), dst, src, LR_NONE);

    flags = Tflags_to_write & ~FL_ADJUST;
    if ((value > 1) && !(flags & ~FL_OVERFLOW))
    {
        flags = 0;
    }

    if (value)
    {
        OUTPUT_PARAMSTRING("mov tmp1, %i\n", value);
    }
    // tmp2: 16 - count (masked: a count above 16 is undefined)
    OUTPUT_STRING("sub tmp2, 16, tmp1\n");
    OUTPUT_STRING("and tmp2, tmp2, 31\n");

    if (flags & FL_CARRY)
    {
        // the last bit shifted out: shld bit 16 - count, shrd bit count - 1
        if (mnemonic == UD_Ishld)
        {
            OUTPUT_PARAMSTRING("lshr tmp4, %s, tmp2\n", LLREGSTR(dst));
        }
        else
        {
            OUTPUT_STRING("sub tmp4, tmp1, 1\n");
            OUTPUT_PARAMSTRING("lshr tmp4, %s, tmp4\n", LLREGSTR(dst));
        }
        OUTPUT_STRING("and tmp4, tmp4, CF\n");
    }

    if (mnemonic == UD_Ishld)
    {
        OUTPUT_PARAMSTRING("shl tmp3, %s, tmp1\n", LLREGSTR(dst));
        OUTPUT_PARAMSTRING("lshr tmp5, %s, tmp2\n", LLREGSTR(src));
    }
    else
    {
        OUTPUT_PARAMSTRING("lshr tmp3, %s, tmp1\n", LLREGSTR(dst));
        OUTPUT_PARAMSTRING("shl tmp5, %s, tmp2\n", LLREGSTR(src));
    }
    OUTPUT_STRING("or tmp3, tmp3, tmp5\n");
    OUTPUT_STRING("and tmp3, tmp3, 0xffff\n");

    if (flags & FL_OVERFLOW)
    {
        // a change of the sign bit
        OUTPUT_PARAMSTRING("xor tmp5, tmp3, %s\n", LLREGSTR(dst));
        OUTPUT_STRING("and tmp5, tmp5, 0x8000\n");
        OUTPUT_STRING("cmovz tmp5, tmp5, 0, OF\n");
    }

    if (flags)
    {
        SR_disassemble_change_flags(pOutput, flags, 0, 0);
    }
    if (flags & FL_CARRY)
    {
        OUTPUT_STRING("or eflags, eflags, tmp4\n");
    }
    if (flags & FL_OVERFLOW)
    {
        OUTPUT_STRING("or eflags, eflags, tmp5\n");
    }

    OUTPUT_PARAMSTRING("mov %s, tmp3\n", LLREGSTR(dst));

    SR_disassemble_set_flags_AZSP(pOutput, dst, LR_TMP4, 16, 0, mnemonic, flags);
}

// shl, shr, sar, rol, ror by cl of the size-bit value in LR_TMP1 (zero-extended); the result
// in LR_TMP1 (zero-extended)
// the count is cl masked to 5 bits: 0 changes neither the value nor the flags
// shifts: CF (the last bit shifted out; 0 for a shl/shr of 8 or 16 bits by more than the size),
// OF (defined for a count of 1: shl - the sign xor CF, shr - the sign before, sar - 0), SF, ZF,
// PF; AF is undefined
// rotations: CF, OF (defined for a count of 1: rol - the sign xor CF, ror - the two top bits xored)
// trashes LR_TMP2 - LR_TMP6
static void SR_llasm_helper_shift_cl(enum ud_mnemonic_code mnemonic, unsigned int size)
{
    uint_fast32_t flags;
    uint32_t mask;

    mask = (size == 32) ? 0xffffffff : ((1u << size) - 1);

    if ((mnemonic == UD_Irol) || (mnemonic == UD_Iror))
    {
        flags = Tflags_to_write & (FL_CARRY | FL_OVERFLOW);
    }
    else
    {
        flags = Tflags_to_write & (FL_CARRY | FL_OVERFLOW | FL_SIGN | FL_ZERO | FL_PARITY);
    }

    OUTPUT_STRING("and tmp2, ecx, 0x1f\n");
    OUTPUT_STRING("ifnz tmp2\n");

    if ((mnemonic == UD_Irol) || (mnemonic == UD_Iror))
    {
        // tmp3: the result, tmp4: CF
        OUTPUT_PARAMSTRING("and tmp5, tmp2, %i\n", size - 1);
        OUTPUT_PARAMSTRING("sub tmp6, %i, tmp5\n", size);
        OUTPUT_PARAMSTRING("and tmp6, tmp6, %i\n", size - 1);
        OUTPUT_PARAMSTRING("%s tmp3, tmp1, tmp5\n", (mnemonic == UD_Irol) ? "shl" : "lshr");
        OUTPUT_PARAMSTRING("%s tmp6, tmp1, tmp6\n", (mnemonic == UD_Irol) ? "lshr" : "shl");
        OUTPUT_STRING("or tmp3, tmp3, tmp6\n");
        if (size != 32)
        {
            OUTPUT_PARAMSTRING("and tmp3, tmp3, 0x%x\n", mask);
        }

        if (mnemonic == UD_Irol)
        {
            OUTPUT_STRING("and tmp4, tmp3, 1\n");
        }
        else
        {
            OUTPUT_PARAMSTRING("lshr tmp4, tmp3, %i\n", size - 1);
        }

        if (flags & FL_OVERFLOW)
        {
            // tmp5: OF
            if (mnemonic == UD_Irol)
            {
                OUTPUT_PARAMSTRING("lshr tmp5, tmp3, %i\n", size - 1);
                OUTPUT_STRING("xor tmp5, tmp5, tmp4\n");
            }
            else
            {
                OUTPUT_PARAMSTRING("lshr tmp5, tmp3, %i\n", size - 2);
                OUTPUT_STRING("xor tmp5, tmp5, tmp4\n");
                OUTPUT_STRING("and tmp5, tmp5, 1\n");
            }
            OUTPUT_STRING("cmovz tmp5, tmp5, 0, OF\n");
        }
    }
    else
    {
        // tmp6: the value to shift (sign-extended for sar), tmp3: the result, tmp4: CF
        if ((mnemonic == UD_Isar) && (size != 32))
        {
            OUTPUT_PARAMSTRING("shl tmp6, tmp1, %i\n", 32 - size);
            OUTPUT_PARAMSTRING("ashr tmp6, tmp6, %i\n", 32 - size);
        }
        else
        {
            OUTPUT_STRING("mov tmp6, tmp1\n");
        }

        OUTPUT_PARAMSTRING("%s tmp3, tmp6, tmp2\n", (mnemonic == UD_Ishl) ? "shl" : ((mnemonic == UD_Ishr) ? "lshr" : "ashr"));
        if (size != 32)
        {
            OUTPUT_PARAMSTRING("and tmp3, tmp3, 0x%x\n", mask);
        }

        // the last bit out: shl - bit (size - 1) of the value shifted by count - 1,
        // shr, sar - bit 0 of the value shifted by count - 1
        OUTPUT_STRING("sub tmp5, tmp2, 1\n");
        OUTPUT_PARAMSTRING("%s tmp4, tmp6, tmp5\n", (mnemonic == UD_Ishl) ? "shl" : ((mnemonic == UD_Ishr) ? "lshr" : "ashr"));
        if (mnemonic == UD_Ishl)
        {
            OUTPUT_PARAMSTRING("lshr tmp4, tmp4, %i\n", size - 1);
        }
        OUTPUT_STRING("and tmp4, tmp4, 1\n");

        if (flags & FL_OVERFLOW)
        {
            // tmp5: OF
            if (mnemonic == UD_Ishl)
            {
                OUTPUT_PARAMSTRING("lshr tmp5, tmp3, %i\n", size - 1);
                OUTPUT_STRING("xor tmp5, tmp5, tmp4\n");
                OUTPUT_STRING("cmovz tmp5, tmp5, 0, OF\n");
            }
            else if (mnemonic == UD_Ishr)
            {
                OUTPUT_PARAMSTRING("lshr tmp5, tmp1, %i\n", size - 1);
                OUTPUT_STRING("cmovz tmp5, tmp5, 0, OF\n");
            }
            else
            {
                OUTPUT_STRING("mov tmp5, 0\n");
            }
        }
    }

    if (flags)
    {
        SR_disassemble_change_flags(pOutput, flags, 0, 0);
        pOutput += strlen(pOutput);
    }
    if (flags & FL_CARRY)
    {
        OUTPUT_STRING("or eflags, eflags, tmp4\n");
    }
    if (flags & FL_OVERFLOW)
    {
        OUTPUT_STRING("or eflags, eflags, tmp5\n");
    }

    OUTPUT_STRING("mov tmp1, tmp3\n");

    SR_disassemble_set_flags_AZSP(pOutput, LR_TMP1, LR_TMP3, size, 0, mnemonic, flags);
    pOutput += strlen(pOutput);

    OUTPUT_STRING("endif\n");
}

// rep lods of 8, 16 or 32 bits: al/ax/eax = the last element; esi moves by ecx elements,
// ecx = 0 (repe, repne act as rep: lods does not change the flags)
// trashes LR_TMP1, LR_TMP2, LR_TMP3
static void SR_llasm_helper_rep_lods(unsigned int size)
{
    OUTPUT_STRING("ifnz ecx\n");
    OUTPUT_STRING("and tmp2, eflags, DF\n");
    OUTPUT_PARAMSTRING("cmovz tmp2, tmp2, %i, %i\n", size / 8, -(int)(size / 8));
    // tmp3: the address of the last element
    OUTPUT_STRING("sub tmp3, ecx, 1\n");
    OUTPUT_STRING("mul tmp3, tmp3, tmp2\n");
    OUTPUT_STRING("add tmp3, esi, tmp3\n");
    if (size == 32)
    {
        OUTPUT_STRING("load eax, tmp3, 1\n");
    }
    else
    {
        OUTPUT_PARAMSTRING("load%iz tmp1, tmp3, 1\n", size);
        OUTPUT_PARAMSTRING("%s eax, eax, tmp1\n", (size == 16) ? "ins16" : "ins8ll");
    }
    OUTPUT_STRING("add esi, tmp3, tmp2\n");
    OUTPUT_STRING("mov ecx, 0\n");
    OUTPUT_STRING("endif\n");
}

#undef OUTPUT_PARAMSTRING
#undef OUTPUT_STRING

// index of the least significant set bit

#include "d3d8/format.h"
#include "d3d8/section.h"

// @asm opcode: bsf
unsigned int __fastcall lowest_set_bit(unsigned int value)
{
    // clang-format off
    __asm {
        mov ecx, value
        bsf eax, ecx
    }
    // clang-format on
}

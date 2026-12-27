// debugger string output

#include <string.h>
#include <winbase.h>
#include "xboxkrnl/types.h"

// asks the kernel's debug service to print the STRING at ecx
#define BREAKPOINT_PRINT 1

void __stdcall OutputDebugStringA(const char *output)
{
    STRING string;

    string.Buffer = (char *)output;
    string.Length = (unsigned short)strlen(output);
    string.MaximumLength = string.Length + 1;
    // @asm opcode: int 2dh, the kernel's debug service
    // clang-format off
    __asm {
        lea ecx, string
        mov eax, BREAKPOINT_PRINT
        int 2dh
        int 3
    }
    // clang-format on
}

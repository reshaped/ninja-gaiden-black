// GPU error reporting through the debugger

#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/section.h"
#include "d3d8/gpu/error/text.inc"

void __stdcall gpu_error_report(int type, unsigned int source,
                                unsigned int method, unsigned int data)
{
    d3d_debug_print(ERROR_HEADING_TEXT);
    unsigned int object_class =
        register_read(GPU_REGISTERS, PGRAPH_CTX_SWITCH1) &
        PGRAPH_CTX_SWITCH1_GRCLASS;
    d3d_debug_print(ERROR_LINE_END_TEXT);
    d3d_debug_print(ERROR_FIELDS_TEXT, type, source, object_class, method,
                    data);
    // @asm opcode: int 3
    // clang-format off
    __asm int 3
    // clang-format on
}

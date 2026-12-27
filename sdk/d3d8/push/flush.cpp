// flush write-combined CPU stores so the GPU can see pending commands

#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"

#define PFB_WBC 0x100410 // the memory interface's write-combine buffer
#define PFB_WBC_FLUSH 0x10000

void write_combine_flush()
{
    unsigned char *registers = D3D__pDevice->gpu.registers;
    // @asm opcode: sfence orders the CPU stores before the hardware flush
    // clang-format off
    __asm {
        sfence
    }
    // clang-format on
    register_write(registers, PFB_WBC,
                   register_read(registers, PFB_WBC) | PFB_WBC_FLUSH);
    while (register_read(registers, PFB_WBC) & PFB_WBC_FLUSH)
        ;
}

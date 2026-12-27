// a simple render state fits in two push buffer words, command and value

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#ifdef NGB_ARM64
void __fastcall D3DDevice_SetRenderState_Simple(unsigned int command,
                                                unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    while (device->put + 2 >= device->limit) {
        push_make_usual_space_inline();
    }
    device->put = command_write(device->put, command, value);
}
#else
// @asm abi: preserve both fastcall arguments on the stack across
// push_make_usual_space, then retry the write
__declspec(naked) void __fastcall
D3DDevice_SetRenderState_Simple(unsigned int command, unsigned int value)
{
    // clang-format off
    __asm {
    again:
        mov eax, d3d_device.put
        add eax, 8
        cmp eax, d3d_device.limit
        jae full
        mov d3d_device.put, eax
        mov [eax - 8], ecx
        mov [eax - 4], edx
        ret
    full:
        push edx
        push ecx
        call push_make_usual_space
        pop ecx
        pop edx
        jmp again
    }
    // clang-format on
}
#endif

// vertex shader binding and constant updates

#ifdef NGB_ARM64
#include <assert.h>
#endif
#include <d3d8.h>
#ifdef NGB_ARM64
#include <string.h>
#endif
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

VertexShader fvf_vertex_shader;

// a colour the vertices lack takes its default: white for the diffuse
// colours, black for the specular
#define DIFFUSE_DEFAULT 0xffffffff
#define SPECULAR_DEFAULT 0

void __stdcall D3DDevice_SetVertexShader(VertexShaderHandle handle)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int old_flags = device->vertex_shader->flags;
    unsigned int old_counts = device->vertex_shader->texcoord_counts;
    VertexShader *shader;
    if (handle & 1) {
        shader = (VertexShader *)(handle - 1);
        if (shader->flags & VERTEX_SHADER_PROGRAM) {
            D3DDevice_LoadVertexShader(handle, 0);
            D3DDevice_SelectVertexShader(handle, 0);
            return;
        }
    } else {
        shader = &fvf_vertex_shader;
        vertex_shader_from_fvf(shader, handle);
    }
    D3D__DirtyFlags |= DIRTY_STREAMS;
    if (old_counts != shader->texcoord_counts) {
        D3D__DirtyFlags |= DIRTY_TEXTURE_TRANSFORMS;
    }
    if (old_flags != shader->flags) {
        D3D__DirtyFlags |=
            DIRTY_TRANSFORMS | DIRTY_TEXTURE_TRANSFORMS | DIRTY_LIGHTING;
    }
    device->vertex_shader_handle = handle;
    device->vertex_shader = shader;
    device->vertex_shader_address = 0;
    PushWord *put = push_begin(device);
    if (!(shader->flags & VERTEX_SHADER_DIFFUSE)) {
        put = command_write(
            put,
            PUSH_COMMAND(NV097_SET_VERTEX_DATA4UB + VERTEX_INPUT_DIFFUSE * 4,
                         1),
            DIFFUSE_DEFAULT);
    }
    if (!(shader->flags & VERTEX_SHADER_SPECULAR)) {
        put = command_write(
            put,
            PUSH_COMMAND(NV097_SET_VERTEX_DATA4UB + VERTEX_INPUT_SPECULAR * 4,
                         1),
            SPECULAR_DEFAULT);
    }
    if (!(shader->flags & VERTEX_SHADER_BACK_DIFFUSE)) {
        put = command_write(put,
                            PUSH_COMMAND(NV097_SET_VERTEX_DATA4UB +
                                             VERTEX_INPUT_BACK_DIFFUSE * 4,
                                         1),
                            DIFFUSE_DEFAULT);
    }
    if (!(shader->flags & VERTEX_SHADER_BACK_SPECULAR)) {
        put = command_write(put,
                            PUSH_COMMAND(NV097_SET_VERTEX_DATA4UB +
                                             VERTEX_INPUT_BACK_SPECULAR * 4,
                                         1),
                            SPECULAR_DEFAULT);
    }
    if (shader->flags & VERTEX_SHADER_PRETRANSFORMED) {
        put = viewport_write(put, device);
        put = command_write(
            put, PUSH_COMMAND(NV097_SET_TRANSFORM_PROGRAM_START, 1), 0);
        put = command_write_two(
            put, PUSH_COMMAND(NV097_SET_TRANSFORM_EXECUTION_MODE, 2),
            EXECUTION_MODE_PROGRAM, 0);
        device->put = put;
        passthrough_program_load(device);
        return;
    }
    // restore fixed pipeline mode and the viewport if
    // VERTEX_SHADER_PRETRANSFORMED or VERTEX_SHADER_PROGRAM changed
    if ((shader->flags ^ old_flags) &
        (VERTEX_SHADER_PRETRANSFORMED | VERTEX_SHADER_PROGRAM)) {
        put = command_write(put,
                            PUSH_COMMAND(NV097_SET_TRANSFORM_EXECUTION_MODE, 1),
                            EXECUTION_MODE_FIXED);
        put = viewport_write(put, device);
    }
    device->put = put;
}

#ifdef NGB_ARM64
static void vertex_constants_write(unsigned int index, const float *value,
                                   unsigned int count)
{
    const unsigned int words = count * 4;
    D3DDevice *device = D3D__pDevice;
    assert(value && index <= 192 - count);
    while (device->put + words + 3 >= device->limit) {
        push_make_usual_space_inline();
    }
    PushWord *put = device->put;
    put[0] = PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT_LOAD, 1);
    put[1] = index;
    put[2] = PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT, words);
    // the MMX path snapshots the inputs before changing the register file
    memcpy((void *)(put + 3), value, words * sizeof(float));
    memcpy(vertex_shader_constants[index], (const void *)(put + 3),
           words * sizeof(float));
    device->put = put + words + 3;
}

void __fastcall D3DDevice_SetVertexShaderConstant1(unsigned int index,
                                                   const float *value)
{
    vertex_constants_write(index, value, 1);
}

void __fastcall D3DDevice_SetVertexShaderConstant4(unsigned int index,
                                                   const float *value)
{
    vertex_constants_write(index, value, 4);
}
#else
// @asm abi: the index and the floats' address are kept across the call that
// makes room by pushing them and popping them back, a use of the stack no
// compiled function makes
__declspec(naked) void __fastcall
D3DDevice_SetVertexShaderConstant1(unsigned int index, const float *value)
{
    // clang-format off
    __asm {
        push ebx
    again:
        mov eax, d3d_device.put
        add eax, 0x1c
        cmp eax, d3d_device.limit
        jae full
        mov d3d_device.put, eax
        mov dword ptr [eax - 0x1c], PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT_LOAD, 1)
        mov [eax - 0x18], ecx
        mov dword ptr [eax - 0x14], PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT, 4)
        shl ecx, 4
        lea ecx, vertex_shader_constants[ecx]
        mov ebx, [edx]
        mov [eax - 0x10], ebx
        mov [ecx], ebx
        mov ebx, [edx + 4]
        mov [eax - 0xc], ebx
        mov [ecx + 4], ebx
        mov ebx, [edx + 8]
        mov [eax - 8], ebx
        mov [ecx + 8], ebx
        mov ebx, [edx + 0xc]
        mov [eax - 4], ebx
        mov [ecx + 0xc], ebx
        pop ebx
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

// @asm abi: the index and the floats' address are kept across the call that
// makes room by pushing them and popping them back, a use of the stack no
// compiled function makes
__declspec(naked) void __fastcall
D3DDevice_SetVertexShaderConstant4(unsigned int index, const float *value)
{
    // clang-format off
    __asm {
    again:
        mov eax, d3d_device.put
        add eax, 0x4c
        cmp eax, d3d_device.limit
        jae full
        mov d3d_device.put, eax
        movq mm0, [edx]
        movq mm1, [edx + 8]
        movq mm2, [edx + 0x10]
        movq mm3, [edx + 0x18]
        movq mm4, [edx + 0x20]
        movq mm5, [edx + 0x28]
        movq mm6, [edx + 0x30]
        movq mm7, [edx + 0x38]
        mov dword ptr [eax - 0x4c], PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT_LOAD, 1)
        mov [eax - 0x48], ecx
        shl ecx, 4
        lea ecx, vertex_shader_constants[ecx]
        mov dword ptr [eax - 0x44], PUSH_COMMAND(NV097_SET_TRANSFORM_CONSTANT, 16)
        movq [eax - 0x40], mm0
        movq [ecx], mm0
        movq [eax - 0x38], mm1
        movq [ecx + 8], mm1
        movq [eax - 0x30], mm2
        movq [ecx + 0x10], mm2
        movq [eax - 0x28], mm3
        movq [ecx + 0x18], mm3
        movq [eax - 0x20], mm4
        movq [ecx + 0x20], mm4
        movq [eax - 0x18], mm5
        movq [ecx + 0x28], mm5
        movq [eax - 0x10], mm6
        movq [ecx + 0x30], mm6
        movq [eax - 8], mm7
        movq [ecx + 0x38], mm7
        emms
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

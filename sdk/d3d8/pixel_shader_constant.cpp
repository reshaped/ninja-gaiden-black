// pack each group of four floats into a 32-bit color and update every combiner
// factor mapped to that constant

#include <d3d8.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

// these four tables lie in the program's default sections, not in Direct3D's
#pragma code_seg()
#pragma data_seg()
#pragma const_seg()
#pragma bss_seg()

// upper clamp for each component of a pixel shader constant
float clamp_high[4] = {
#include "d3d8/pixel_shader_constant/clamp_high.inc"
};

// what each clamped float is multiplied by for its byte
float byte_scale[4] = {
#include "d3d8/pixel_shader_constant/byte_scale.inc"
};

// each number from 0 to 15 in all eight nibbles of a word
unsigned int nibble_fills[16] = {
#include "d3d8/pixel_shader_constant/nibble_fills.inc"
};

// the low clamp of a constant's floats. it is zeros, since nothing writes it
float clamp_low[4];
#ifndef NGB_ARM64
#pragma code_seg("D3D")
#pragma data_seg("D3D_RW")
#pragma const_seg("D3D_RD")
#pragma bss_seg("D3D_ZI")
#endif

#define NV097_SET_EYE_VECTOR 0x181c

// each nibble selects a constant for one factor, starting with the low nibble.
// XOR with nibble_fills[index] leaves zero in each nibble that uses this
// constant
void __stdcall D3DDevice_SetPixelShaderConstant(unsigned int index,
                                                const float *data,
                                                unsigned int count)
{
    D3DDevice *device = D3D__pDevice;
    PixelShader *shader = device->pixel_shader;
    const D3DPIXELSHADERDEF *definition = shader->definition;
    const float *from = data;
    unsigned int color;
    D3DDevice *const &bound_device = device;
    while (count--) {
#ifdef NGB_ARM64
        if (index >= 16) {
            __builtin_trap();
        }
        // minps and maxps select their second operand on an unordered
        // comparison. cvtss2si rounds the scaled channels to nearest even
        unsigned int channels[4];
        for (unsigned int i = 0; i < 4; i++) {
            float c = from[i] < clamp_high[i] ? from[i] : clamp_high[i];
            c = c > clamp_low[i] ? c : clamp_low[i];
            channels[i] = (unsigned int)__builtin_roundevenf(c * byte_scale[i]);
        }
        color = channels[3] << 24 | channels[0] << 16 | channels[1] << 8 |
                channels[2];
#else
        // @asm operand: from is loaded from the stack into eax, and the
        // colour is stored from eax to color
        // clang-format off
        __asm {
            mov eax, from
            movups xmm0, [eax]
            minps xmm0, clamp_high
            maxps xmm0, clamp_low
            mulps xmm0, byte_scale
            cvtss2si eax, xmm0
            shl eax, 16
            shufps xmm0, xmm0, 0x39
            cvtss2si ebx, xmm0
            shl ebx, 8
            or eax, ebx
            shufps xmm0, xmm0, 0x39
            cvtss2si ebx, xmm0
            or eax, ebx
            shufps xmm0, xmm0, 0x39
            cvtss2si ebx, xmm0
            shl ebx, 24
            or eax, ebx
            mov color, eax
        }
        // clang-format on
#endif
        bound_device->shader_constants[index] = color;
        PushWord *put = push_begin(device);
        unsigned int differs = definition->PSC0Mapping ^ nibble_fills[index];
        if (!(differs & 0xf)) {
            D3D__RenderState[D3DRS_PSCONSTANT0_0] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0, 1), color);
        }
        if (!(differs & 0xf0)) {
            D3D__RenderState[D3DRS_PSCONSTANT0_0 + 1] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0 + 4, 1), color);
        }
        if (!(differs & 0xf00)) {
            D3D__RenderState[D3DRS_PSCONSTANT0_0 + 2] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0 + 8, 1), color);
        }
        if (!(differs & 0xf000)) {
            D3D__RenderState[D3DRS_PSCONSTANT0_0 + 3] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0 + 12, 1), color);
        }
        if (!(differs & 0xf0000)) {
            D3D__RenderState[D3DRS_PSCONSTANT0_0 + 4] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0 + 16, 1), color);
        }
        if (!(differs & 0xf00000)) {
            D3D__RenderState[D3DRS_PSCONSTANT0_0 + 5] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0 + 20, 1), color);
        }
        if (!(differs & 0xf000000)) {
            D3D__RenderState[D3DRS_PSCONSTANT0_0 + 6] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0 + 24, 1), color);
        }
        if (!(differs & 0xf0000000)) {
            D3D__RenderState[D3DRS_PSCONSTANT0_0 + 7] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0 + 28, 1), color);
        }
        differs = definition->PSC1Mapping ^ nibble_fills[index];
        if (!(differs & 0xf)) {
            D3D__RenderState[D3DRS_PSCONSTANT1_0] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR1, 1), color);
        }
        if (!(differs & 0xf0)) {
            D3D__RenderState[D3DRS_PSCONSTANT1_0 + 1] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR1 + 4, 1), color);
        }
        if (!(differs & 0xf00)) {
            D3D__RenderState[D3DRS_PSCONSTANT1_0 + 2] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR1 + 8, 1), color);
        }
        if (!(differs & 0xf000)) {
            D3D__RenderState[D3DRS_PSCONSTANT1_0 + 3] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR1 + 12, 1), color);
        }
        if (!(differs & 0xf0000)) {
            D3D__RenderState[D3DRS_PSCONSTANT1_0 + 4] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR1 + 16, 1), color);
        }
        if (!(differs & 0xf00000)) {
            D3D__RenderState[D3DRS_PSCONSTANT1_0 + 5] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR1 + 20, 1), color);
        }
        if (!(differs & 0xf000000)) {
            D3D__RenderState[D3DRS_PSCONSTANT1_0 + 6] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR1 + 24, 1), color);
        }
        if (!(differs & 0xf0000000)) {
            D3D__RenderState[D3DRS_PSCONSTANT1_0 + 7] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_COMBINER_FACTOR1 + 28, 1), color);
        }
        differs = definition->PSFinalCombinerConstants ^ nibble_fills[index];
        if (!(differs & 0xf)) {
            D3D__RenderState[D3DRS_PSFINALCOMBINERCONSTANT0] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_SPECULAR_FOG_FACTOR, 1), color);
        }
        if (!(differs & 0xf0)) {
            D3D__RenderState[D3DRS_PSFINALCOMBINERCONSTANT0 + 1] = color;
            put = command_write(
                put, PUSH_COMMAND(NV097_SET_SPECULAR_FOG_FACTOR + 4, 1), color);
        }
        // constant 0's first three floats are the eye vector too
        if (index == 0) {
            put[0] = PUSH_COMMAND(NV097_SET_EYE_VECTOR, 3);
            memcpy((void *)(put + 1), from, 3 * sizeof(float));
            put += 4;
        }
        device->put = put;
        index++;
        from += 4;
    }
}

// texture coordinate selection and bump mapping parameters

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

#pragma code_seg()
#pragma data_seg()
#pragma const_seg()
#pragma bss_seg()

unsigned char vertex_input_maps[2 * VERTEX_INPUTS] = {
#include "d3d8/state/texcoord_index/vertex_input_maps.inc"
};
#ifndef NGB_ARM64
#pragma code_seg("D3D")
#pragma data_seg("D3D_RW")
#pragma const_seg("D3D_RD")
#pragma bss_seg("D3D_ZI")
#endif

// D3DTSS_TEXCOORDINDEX has the set of coordinates the stage reads in its low
// word, or a D3DTSS_TCI_ generation in its high
#define TEXCOORD_GENERATION 0xffff0000

// the coordinates 0, 0, 0 and 1, as NV097_SET_VERTEX_DATA4UB takes them
#define TEXCOORD_DEFAULT 0xff000000

// stage 0's s. its t and r are the next two methods
#define NV097_SET_TEXGEN_S 0x3c0
#define TEXGEN_STRIDE 0x10 // from a stage's method to the next stage's
#define NV097_SET_TEXGEN_S_DISABLE 0
#define NV097_SET_TEXGEN_S_EYE_LINEAR 0x2400
#define NV097_SET_TEXGEN_S_OBJECT_LINEAR 0x2401
#define NV097_SET_TEXGEN_S_NORMAL_MAP 0x8511
#define NV097_SET_TEXGEN_S_REFLECTION_MAP 0x8512

// a stage whose coordinates are generated reads the set of its own number,
// which is given TEXCOORD_DEFAULT
void __stdcall D3DDevice_SetTextureState_TexCoordIndex(unsigned int stage,
                                                       unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__TextureState[stage][D3DTSS_TEXCOORDINDEX] = value;
    unsigned int from_normals = 0;
    unsigned int mode = NV097_SET_TEXGEN_S_DISABLE;
    unsigned int coordinate_set = value;
    PushWord *put = push_begin(device);
    unsigned int generation = value & TEXCOORD_GENERATION;
    if (generation) {
        put = command_write(put,
                            PUSH_COMMAND(NV097_SET_VERTEX_DATA4UB, 1) +
                                (VERTEX_INPUT_TEXCOORD0 + stage) * 4,
                            TEXCOORD_DEFAULT);
        coordinate_set = stage;
        switch (generation) {
        case D3DTSS_TCI_CAMERASPACENORMAL:
            from_normals = 1;
            mode = NV097_SET_TEXGEN_S_NORMAL_MAP;
            break;
        case D3DTSS_TCI_CAMERASPACEPOSITION:
            mode = NV097_SET_TEXGEN_S_EYE_LINEAR;
            break;
        case D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR:
            from_normals = 1;
            mode = NV097_SET_TEXGEN_S_REFLECTION_MAP;
            break;
        case D3DTSS_TCI_OBJECT:
            mode = NV097_SET_TEXGEN_S_OBJECT_LINEAR;
            break;
        default:
            __assume(0);
        }
    }
    vertex_input_maps[VERTEX_INPUT_TEXCOORD0 + stage] =
        coordinate_set + VERTEX_INPUT_TEXCOORD0;
    device->put = command_write_three(
        put, PUSH_COMMAND(NV097_SET_TEXGEN_S, 3) + stage * TEXGEN_STRIDE, mode,
        mode, mode);
    // send the normal matrix only if lighting is enabled or a stage generates
    // texture coordinates from normals
    if (!device->texgen_normal_stages && from_normals) {
        D3D__DirtyFlags |= DIRTY_TRANSFORMS;
    }
    device->texgen_normal_stages =
        (device->texgen_normal_stages & ~(1 << stage)) |
        (from_normals << stage);
    D3D__DirtyFlags |= DIRTY_STAGES | DIRTY_STREAMS | DIRTY_TEXTURE_TRANSFORMS;
}

// only the chip's stages 1 to 3 take a bump environment
void __stdcall D3DDevice_SetTextureState_BumpEnv(unsigned int stage, int state,
                                                 unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int chip_stage = device->pixel_shader ? stage : stage + 1;
    if (chip_stage & 3) {
        PushWord *put = push_begin(device);
        device->put =
            command_write(put,
                          PUSH_COMMAND(NV097_SET_TEXTURE_SET_BUMP_ENV_MAT, 1) +
                              chip_stage * TEXTURE_STAGE_STRIDE +
                              (state - D3DTSS_BUMPENVMAT00) * 4,
                          value);
    }
    D3D__TextureState[stage][state] = value;
}

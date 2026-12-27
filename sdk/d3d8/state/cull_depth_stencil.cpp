// culling, depth and stencil tests, fog color, normal normalization and texture
// factor

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

#define NV097_SET_FOG_COLOR 0x2a8

// the chip takes this colour with red in its low byte, not blue
void __stdcall D3DDevice_SetRenderState_FogColor(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put = command_write(
        put, PUSH_COMMAND(NV097_SET_FOG_COLOR, 1),
        ((value & 0xff) << 16) | ((value >> 16) & 0xff) | (value & 0xff00ff00));
    D3D__RenderState[D3DRS_FOGCOLOR] = value;
}

#define NV097_SET_CULL_FACE_ENABLE 0x308
#define NV097_SET_CULL_FACE 0x39c
#define NV097_SET_CULL_FACE_V_FRONT 0x404
#define NV097_SET_CULL_FACE_V_BACK 0x405

// Direct3D culls a winding, and the chip a face, front or back
void __stdcall D3DDevice_SetRenderState_CullMode(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    if (value == D3DCULL_NONE) {
        put =
            command_write(put, PUSH_COMMAND(NV097_SET_CULL_FACE_ENABLE, 1), 0);
    } else {
        put =
            command_write(put, PUSH_COMMAND(NV097_SET_CULL_FACE_ENABLE, 1), 1);
        put = command_write(put, PUSH_COMMAND(NV097_SET_CULL_FACE, 1),
                            value == D3D__RenderState[D3DRS_FRONTFACE]
                                ? NV097_SET_CULL_FACE_V_FRONT
                                : NV097_SET_CULL_FACE_V_BACK);
    }
    device->put = put;
    D3D__RenderState[D3DRS_CULLMODE] = value;
}

#define NV097_SET_FRONT_FACE 0x3a0

void __stdcall D3DDevice_SetRenderState_FrontFace(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put =
        command_write(put, PUSH_COMMAND(NV097_SET_FRONT_FACE, 1), value);
    D3D__RenderState[D3DRS_FRONTFACE] = value;
    D3DDevice_SetRenderState_CullMode(D3D__RenderState[D3DRS_CULLMODE]);
}

#define NV097_SET_NORMALIZATION_ENABLE 0x3a4

// the transforms are sent again, as the matrix for normals is scaled only while
// the chip doesn't normalize them
void __stdcall D3DDevice_SetRenderState_NormalizeNormals(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put = command_write(
        put, PUSH_COMMAND(NV097_SET_NORMALIZATION_ENABLE, 1), value);
    D3D__DirtyFlags |= DIRTY_TRANSFORMS;
    D3D__RenderState[D3DRS_NORMALIZENORMALS] = value;
}

#define NV097_SET_ZMIN_MAX_CONTROL 0x1d78

void __stdcall D3DDevice_SetRenderState_ZEnable(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    put = command_write(put, PUSH_COMMAND(NV097_SET_DEPTH_TEST_ENABLE, 1),
                        value && device->depth_buffer);
    device->put =
        command_write(put, PUSH_COMMAND(NV097_SET_ZMIN_MAX_CONTROL, 1),
                      D3D__RenderState[D3DRS_DEPTHCLIPCONTROL]);
    unsigned int old = D3D__RenderState[D3DRS_ZENABLE];
    D3D__RenderState[D3DRS_ZENABLE] = value;
    // these all depend on whether depths come from w
    if (old == D3DZB_USEW || value == D3DZB_USEW) {
        viewport_matrix_update();
        passthrough_program_load(device);
        put = push_begin(device);
        put = control0_write(put, device);
        device->put = viewport_write(put, device);
    }
}

void __stdcall D3DDevice_SetRenderState_StencilEnable(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_STENCILENABLE] = value;
    PushWord *put = push_begin(device);
    put = command_write(put, PUSH_COMMAND(NV097_SET_OCCLUDE_ZSTENCIL_EN, 1),
                        occlude_word());
    device->put =
        command_write(put, PUSH_COMMAND(NV097_SET_STENCIL_TEST_ENABLE, 1),
                      value && device->depth_buffer);
}

#define NV097_SET_STENCIL_OP_FAIL 0x370

void __stdcall D3DDevice_SetRenderState_StencilFail(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_STENCILFAIL] = value;
    PushWord *put = push_begin(device);
    put = command_write(put, PUSH_COMMAND(NV097_SET_OCCLUDE_ZSTENCIL_EN, 1),
                        occlude_word());
    device->put =
        command_write(put, PUSH_COMMAND(NV097_SET_STENCIL_OP_FAIL, 1), value);
}

#define COMBINER_FACTORS 16

// without a pixel shader, every combiner constant is the texture factor
void __stdcall D3DDevice_SetRenderState_TextureFactor(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    if (!device->pixel_shader) {
        PushWord *put = push_begin(device);
        *put++ = PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0, COMBINER_FACTORS);
        for (int i = 0; i < COMBINER_FACTORS; i++) {
            *put++ = value;
        }
        device->put = put;
    }
    D3D__RenderState[D3DRS_TEXTUREFACTOR] = value;
}

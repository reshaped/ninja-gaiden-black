// changing targets updates scale, clipping, antialiasing and the viewport
// matrix

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/math.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

// add one of Direct3D's references to resource. the first of them adds one
// to a surface's parent too
static inline void resource_internal_add_ref(D3DResource *resource)
{
    if (!(resource->Common & D3DCOMMON_INTREFCOUNT_MASK)) {
        D3DResource *parent = resource_parent(resource);
        if (parent) {
            parent->Common += D3DCOMMON_INTREFCOUNT_1;
        }
    }
    resource->Common += D3DCOMMON_INTREFCOUNT_1;
}

// log2 of a scale, indexed by the scale times 2, rounded: entry 1 is log2
// of 0.5. entry 0 is 0
float line_scale_logs[7] = {
#include "d3d8/render_target/line_scale_logs.inc"
};

// a viewport larger than any target. D3DDevice_SetViewport cuts it to fit
D3DVIEWPORT8 viewport_largest = {
#include "d3d8/render_target/viewport_largest.inc"
};

#define ANTI_ALIASING_ENABLE 0x1

void antialiasing_control_send(D3DDevice *device)
{
    unsigned int control = D3D__RenderState[D3DRS_MULTISAMPLEMASK] << 16 |
                           D3D__RenderState[D3DRS_SAMPLEALPHA];
    if (half_pixel_is_on(device)) {
        control |= ANTI_ALIASING_ENABLE;
    }
    PushWord *put = push_begin(device);
    device->put = command_write(
        put, PUSH_COMMAND(NV097_SET_ANTI_ALIASING_CONTROL, 1), control);
}

// the first ROP-Z bit goes in PGRAPH_DEBUG_5 and the rest in PGRAPH_DEBUG_6
#define ROP_Z_DO_NOT_CULL_UNCOMPRESSED 0x8
#define ROP_Z_COMPARE_ALWAYS_READ 0x100000
#define ROP_Z_READ 0x8000000

void rop_z_registers_send()
{
    D3DDevice *device = D3D__pDevice;
    Gpu *gpu = &device->gpu;
    gpu->pgraph_debug[5] &= ~ROP_Z_DO_NOT_CULL_UNCOMPRESSED;
    if (D3D__RenderState[D3DRS_DONOTCULLUNCOMPRESSED]) {
        gpu->pgraph_debug[5] |= ROP_Z_DO_NOT_CULL_UNCOMPRESSED;
    }
    // 0x10000000 is no state's bit, and nothing sets it
    gpu->pgraph_debug[6] &=
        ~(ROP_Z_COMPARE_ALWAYS_READ | ROP_Z_READ | 0x10000000);
    if (D3D__RenderState[D3DRS_ROPZCMPALWAYSREAD]) {
        gpu->pgraph_debug[6] |= ROP_Z_COMPARE_ALWAYS_READ;
    }
    if (D3D__RenderState[D3DRS_ROPZREAD]) {
        gpu->pgraph_debug[6] |= ROP_Z_READ;
    }
    PushWord *put = push_begin(device);
    put = command_write(put, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
    put =
        command_write_two(put, PUSH_COMMAND(NV097_SET_ZSTENCIL_CLEAR_VALUE, 2),
                          PGRAPH_DEBUG_5, gpu->pgraph_debug[5]);
    put = command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1),
                        SOFTWARE_METHOD_REGISTER_WRITE);
    put =
        command_write_two(put, PUSH_COMMAND(NV097_SET_ZSTENCIL_CLEAR_VALUE, 2),
                          PGRAPH_DEBUG_6, gpu->pgraph_debug[6]);
    put = command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1),
                        SOFTWARE_METHOD_REGISTER_WRITE);
    device->put = put;
}

// the surface format word's samples: two a pixel, side by side, or four
#define SURFACE_FORMAT_SAMPLES_2 0x1000
#define SURFACE_FORMAT_SAMPLES_4 0x2000

// for buffers[0], scale the front buffer dimensions by target_scale_x and
// target_scale_y, then clamp to the size of buffers[0]. D3DMULTISAMPLEMODE_2X
// halves the horizontal scale and D3DMULTISAMPLEMODE_4X halves both scales.
// swizzled targets skip multisampling
void __stdcall render_target_scale_set(D3DDevice *device,
                                       const D3DVIEWPORT8 *viewport)
{
    float scale_x, scale_y;
    unsigned int mode;
    // @hack type: width and height are int, as float_truncate returns them,
    // with casts to unsigned for halving. unsigned sides with / 2 need no casts
    int width, height;
    D3DSurface *target = device->render_target;
    if (target == device->buffers[0]) {
        float x = device->target_scale_x;
        float y = device->target_scale_y;
        mode = D3D__RenderState[D3DRS_MULTISAMPLEMODE];
        width = float_truncate(surface_width(device->buffers[1]) * x + 0.5F);
        height = float_truncate(surface_height(device->buffers[1]) * y + 0.5F);
        scale_x = x;
        scale_y = y;
        width = width < surface_width(device->buffers[0])
                    ? width
                    : surface_width(device->buffers[0]);
        height = height < surface_height(device->buffers[0])
                     ? height
                     : surface_height(device->buffers[0]);
    } else {
        scale_x = 1.0F;
        scale_y = 1.0F;
        mode = D3D__RenderState[D3DRS_MULTISAMPLERENDERTARGETMODE];
        width = surface_width(target);
        height = surface_height(target);
    }
    unsigned int format = device->surface_format;
    device->flags &= ~DEVICE_TARGET_MULTISAMPLED;
    if (mode && !(format & SURFACE_FORMAT_SWIZZLE)) {
        device->flags |= DEVICE_TARGET_MULTISAMPLED;
        scale_x *= 0.5F;
        width = (unsigned int)(width + 1) >> 1;
        if (mode == D3DMULTISAMPLEMODE_4X) {
            scale_y *= 0.5F;
            height = (unsigned int)(height + 1) >> 1;
            format |= SURFACE_FORMAT_SAMPLES_4;
        } else {
            format |= SURFACE_FORMAT_SAMPLES_2;
        }
    }
    device->clip_width = width;
    device->clip_height = height;
    device->scale_x = scale_x;
    device->scale_y = scale_y;
    float line_scale = scale_x < scale_y ? scale_x : scale_y;
    PushWord *put = push_begin(device);
    put = command_write(put, PUSH_COMMAND(NV097_SET_SURFACE_FORMAT, 1), format);
    // the points' sizes and the stages' levels of detail follow the scale,
    // and so does the line width
    if (device->line_scale != line_scale) {
        device->line_scale = line_scale;
        device->scale_log =
            line_scale_logs[float_truncate(line_scale * 2 + 0.5F)];
        D3D__DirtyFlags |= DIRTY_POINTS | DIRTY_STAGES;
        unsigned int line_width =
            line_width_scaled(D3D__RenderState[D3DRS_LINEWIDTH], line_scale);
        put = command_write(put, PUSH_COMMAND(NV097_SET_LINE_WIDTH, 1),
                            line_width);
    }
    device->put = put;
    antialiasing_control_send(device);
    if (device->vertex_shader->flags & VERTEX_SHADER_PRETRANSFORMED) {
        passthrough_program_load(device);
    }
    D3DDevice_SetViewport(viewport);
}

// map clip space to pixels relative to the viewport origin. viewport_write
// sends the origin as a separate offset. with depth from w, multiply the entire
// matrix by scale_w * scale_z
void viewport_matrix_update()
{
    D3DDevice *device = D3D__pDevice;
    // @hack spelling: terms holds the scales and offsets as two arrays, and
    // memcpy puts the offsets in the matrix's last row, instead of six floats
    // each assigned to its element
    struct {
        float scale[3];
        float offset[3];
    } terms;
    terms.scale[0] = device->viewport.Width * device->scale_x * 0.5F;
    terms.offset[0] = terms.scale[0];
    terms.scale[1] = device->viewport.Height * device->scale_y * -0.5F;
    terms.offset[1] = -terms.scale[1];
    terms.scale[2] =
        (device->viewport.MaxZ - device->viewport.MinZ) * device->scale_z;
    terms.offset[2] = device->scale_z * device->viewport.MinZ;
    float w;
    if (D3D__RenderState[D3DRS_ZENABLE] == D3DZB_USEW) {
        w = device->scale_w * device->scale_z;
        terms.scale[0] *= w;
        terms.scale[1] *= w;
        terms.scale[2] *= w;
        terms.offset[0] *= w;
        terms.offset[1] *= w;
        terms.offset[2] *= w;
    } else {
        w = 1.0F;
    }
    __declspec(align(16)) D3DMATRIX viewport;
    memset(&viewport, 0, sizeof(viewport));
    viewport.m[0][0] = terms.scale[0];
    viewport.m[1][1] = terms.scale[1];
    viewport.m[2][2] = terms.scale[2];
    viewport.m[3][3] = w;
    memcpy(viewport.m[3], terms.offset, sizeof(terms.offset));
    d3d_matrix_multiply(&device->projection_viewport,
                        &device->transforms[D3DTS_PROJECTION], &viewport);
    D3D__DirtyFlags |= DIRTY_TRANSFORMS;
}

unsigned int surface_pitch(D3DSurface *surface)
{
    if (surface->Size == 0) {
        unsigned int width = 1 << ((surface->Format & D3DFORMAT_USIZE_MASK) >>
                                   D3DFORMAT_USIZE_SHIFT);
        int format =
            (surface->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
        switch (format) {
        case D3DFMT_DXT1:
            return width * (DXT1_BLOCK_BYTES >> COMPRESSED_BLOCK_SIDE_LOG);
        case D3DFMT_DXT3:
        case D3DFMT_DXT5:
            return width * (DXT3_DXT5_BLOCK_BYTES >> COMPRESSED_BLOCK_SIDE_LOG);
        default:
            return width *
                   (format_info[(surface->Format & D3DFORMAT_FORMAT_MASK) >>
                                D3DFORMAT_FORMAT_SHIFT] &
                    FORMAT_PIXEL_BITS) /
                   8;
        }
    }
    // @hack spelling: D3DSIZE_PITCH_MASK applies before the shift, although the
    // shift alone isolates the pitch
    return (((surface->Size & D3DSIZE_PITCH_MASK) >> D3DSIZE_PITCH_SHIFT) + 1) *
           D3DTEXTURE_PITCH_ALIGNMENT;
}

unsigned int texture_slice_bytes(D3DTexture *texture)
{
    int format =
        (texture->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
    unsigned int bits = format_info[format] & FORMAT_PIXEL_BITS;
    unsigned int size = texture->Size;
    // @hack spelling: compute least_log before the size test instead of at
    // its first use
    unsigned int least_log =
        format_is_compressed(format) ? COMPRESSED_BLOCK_SIDE_LOG : 0;
    if (size == 0) {
        unsigned int width_log =
            larger(least_log, (texture->Format & D3DFORMAT_USIZE_MASK) >>
                                  D3DFORMAT_USIZE_SHIFT);
        unsigned int height_log =
            larger(least_log, (texture->Format & D3DFORMAT_VSIZE_MASK) >>
                                  D3DFORMAT_VSIZE_SHIFT);
        return (1 << (width_log + height_log)) * bits / 8;
    }
    return (((size >> D3DSIZE_HEIGHT_SHIFT) &
             (D3DSIZE_HEIGHT_MASK >> D3DSIZE_HEIGHT_SHIFT)) +
            1) *
           ((size >> D3DSIZE_PITCH_SHIFT) + 1) * D3DTEXTURE_PITCH_ALIGNMENT;
}

#ifndef NGB_ARM64
long D3DDevice_Reset(D3DPRESENT_PARAMETERS *parameters)
{
    D3DDevice *device = D3D__pDevice;
    time_wait(device->time, TIME_WAIT_ALL);
    Gpu *gpu = &device->gpu;
    unsigned int next = gpu->flip_count & 1;
    while (gpu->flips[next].pending)
        ;
    frame_buffers_free(device);
    long result = frame_buffers_make(device, parameters);
    if (result < 0) {
        frame_buffers_free(device);
        return result;
    }
    result = gpu_display_mode_set(
        gpu, parameters->BackBufferWidth, parameters->BackBufferHeight,
        parameters->FullScreen_RefreshRateInHz, parameters->Flags,
        parameters->BackBufferFormat, surface_pitch(device->buffers[1]));
    if (result < 0) {
        return result;
    }
    D3DDevice_SetRenderTarget(device->buffers[0], device->depth_surface);
    D3DDevice_Clear(0, 0, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0F, 0);
    return 0;
}

#endif

#define NV097_SET_SURFACE_PITCH 0x20c
#define NV097_SET_SURFACE_ZETA_OFFSET 0x214

void __stdcall D3DDevice_SetRenderTarget(D3DSurface *target, D3DSurface *depth)
{
    D3DDevice *device = D3D__pDevice;
    if (!target) {
        target = device->render_target;
    }
    resource_internal_add_ref(target);
    if (device->render_target) {
        surface_stamp(device, device->render_target);
        resource_internal_release_with_parent(device->render_target);
    }
    device->render_target = target;
    if (device->depth_buffer) {
        surface_stamp(device, device->depth_buffer);
        resource_internal_release_with_parent(device->depth_buffer);
    }
    device->depth_buffer = depth;
    if (depth) {
        resource_internal_add_ref(depth);
        depth_format_max(depth, &device->scale_z);
        device->depth_pitch = surface_pitch(depth);
    }
    PushWord *put = push_begin(device);
    unsigned int color = target->Data;
    unsigned int zeta = depth ? depth->Data : 0;
    // @hack spelling: each command goes at an offset in a group of four, and
    // put moves once per group, here and in the depth and stencil test commands
    // after, though put could advance past each command. those later commands
    // reread the depth buffer from device, although depth already holds it
    for (int i = 0; i < 2; i++) {
        command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
        command_write(put + 2, PUSH_COMMAND(NV097_SET_SURFACE_PITCH, 1),
                      device->depth_pitch << 16 |
                          (surface_pitch(target) & 0xffff));
        command_write(put + 4, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
        command_write(put + 6, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
        put += 8;
        command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
        command_write(put + 2, PUSH_COMMAND(NV097_SET_SURFACE_COLOR_OFFSET, 1),
                      color);
        command_write(put + 4, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
        command_write(put + 6, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
        put += 8;
        command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
        command_write(put + 2, PUSH_COMMAND(NV097_SET_SURFACE_ZETA_OFFSET, 1),
                      zeta);
        command_write(put + 4, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
        command_write(put + 6, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
        put += 8;
    }
    put = control0_write(put, device);
    command_write(put, PUSH_COMMAND(NV097_SET_DEPTH_TEST_ENABLE, 1),
                  D3D__RenderState[D3DRS_ZENABLE] && device->depth_buffer);
    command_write(put + 2, PUSH_COMMAND(NV097_SET_STENCIL_TEST_ENABLE, 1),
                  D3D__RenderState[D3DRS_STENCILENABLE] &&
                      device->depth_buffer);
    put += 4;
    if ((device->flags & DEVICE_FLIP_STALL_OWED) &&
        target == device->buffers[0]) {
        device->flags &= ~DEVICE_FLIP_STALL_OWED;
        put = command_write(put, PUSH_COMMAND(NV097_FLIP_STALL, 1), 0);
    }
    device->put = put;
    device->surface_format = surface_format_word(target, depth);
    render_target_scale_set(device, &viewport_largest);
    // the noise is kept off for a target of fewer than 32 bits a pixel
    D3DDevice_SetRenderState_Dxt1NoiseEnable(
        D3D__RenderState[D3DRS_DXT1NOISEENABLE]);
}

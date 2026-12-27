// many Xbox Direct3D calls write GPU commands inline. names ending in _inline
// duplicate a library function. see d3d8/device.h for D3DDevice_SetTransform
// and d3d8/state.h for render and texture stage state
#ifndef D3D8_H
#define D3D8_H
#include <d3d8types.h>

#ifdef __cplusplus
extern "C" {
#endif
// the one call that C sources make. it waits for the next vertical blank
void D3DDevice_BlockUntilVerticalBlank(void);
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include <xbox.h>
#include <xboxkrnl.h>

#include "d3d8/device.h"
#include "d3d8/format.h"
#ifdef NGB_ARM64
#include "graphics_memory.h"
#include "push_commands.h"
#endif
#include "d3d8/pixel_shader.h"
#include "d3d8/resource.h"

#define D3DCREATE_PUREDEVICE 0x10 // keep no copy of the chip's state
#define D3DCREATE_HARDWARE_VERTEXPROCESSING 0x40

// the private data is an IUnknown, which is released with its resource
#define D3DSPD_IUNKNOWN 0x1

// create the device and return zero on success or a negative value on failure.
// D3D__pDevice and any supplied *device_out receive the device on success or
// null on failure. only D3DCREATE_PUREDEVICE matters in flags
long __stdcall Direct3D_CreateDevice(unsigned int flags,
                                     D3DPRESENT_PARAMETERS *parameters,
                                     D3DDevice **device_out);
// wait for the chip to idle, recreate the frame buffers from parameters and
// clear depth on the new target. the next swap changes the display mode. return
// zero on success. a negative result can leave the device without a render
// target
long D3DDevice_Reset(D3DPRESENT_PARAMETERS *parameters);

// what D3DDevice_Swap does. the last three split a swap that copies the back
// buffer to the front, so that the caller can draw the copy itself. a swap that
// turns the buffers, and copies nothing, needs only D3DSWAP_FINISH
#define D3DSWAP_DEFAULT 0 // copy, then finish
#define D3DSWAP_COPY 0x1 // draw the copy
#define D3DSWAP_BYPASSCOPY 0x2 // set the targets for the caller to draw it
#define D3DSWAP_FINISH 0x4 // set the targets back, and end the swap

// show what has been drawn, once the picture before last is shown. it returns
// the swaps so far. after a swap that turns the buffers, the chip draws to the
// back buffer until D3DDevice_SetRenderTarget, even while another target is
// set
unsigned int D3DDevice_Swap(unsigned int flags);
// have callback run at each vertical blank, or nothing for null. it runs in a
// deferred call, where it must not wait
inline void D3DDevice_SetVerticalBlankCallback(D3DVBLANKCALLBACK callback)
{
    D3D__pDevice->gpu.vblank_callback = callback;
}
// set the gamma ramp, at once for D3DSGR_IMMEDIATE, else with the next flip
void __stdcall D3DDevice_SetGammaRamp(unsigned int flags,
                                      const D3DGAMMARAMP *ramp);
// keep the displayed frame across a reboot or device recreation. return zero on
// success or E_FAIL if the copy cannot be allocated
long D3DDevice_PersistDisplay();
// offset what is drawn by x and y pixels, in place of the last offset
void __stdcall D3DDevice_SetScreenSpaceOffset(float x, float y);

// the first swap after Direct3D_CreateDevice or D3DDevice_Reset sets the
// display mode, discarding both video encoder filter settings

// set how strongly the video encoder filters flicker, from 0 for none to 5
void D3DDevice_SetFlickerFilter(unsigned int filter);
// enable video softening with a nonzero value or disable it with zero
// @hack link: plain inline leaves an out-of-line call in device_hardware_init,
// hence __forceinline
__forceinline void D3DDevice_SetSoftDisplayFilter(unsigned int enable)
{
    // @hack spelling: read device before the test even though only the later
    // path uses it
    D3DDevice *device = D3D__pDevice;
    if (soft_display_filter_sent && soft_display_filter == enable) {
        return;
    }
    AvSendTVEncoderOption(device->gpu.registers, AV_OPTION_ENABLE_LUMA_FILTER,
                          enable, 0);
    soft_display_filter_sent = 1;
    soft_display_filter = enable;
}

// draw to the entire target with the supplied depth buffer. a null target keeps
// the current target. a null depth disables the depth buffer. Direct3D holds a
// reference to each bound surface
void __stdcall D3DDevice_SetRenderTarget(D3DSurface *target, D3DSurface *depth);
// clear count rectangles within the viewport or the entire viewport for a zero
// count. D3DCLEAR_ flags select colour, depth and stencil. without a depth
// buffer, a clear that omits colour leaves a swizzled target in linear mode
void __stdcall D3DDevice_Clear(unsigned int count, const D3DRECT *rects,
                               unsigned int flags, unsigned int color, float z,
                               unsigned int stencil);
// restrict drawing to the supplied rectangles (at most eight) or to the area
// outside them if exclusive is nonzero. a zero count restores the viewport
// clip, as does D3DDevice_SetViewport
void __stdcall D3DDevice_SetScissors(unsigned int count, unsigned int exclusive,
                                     const D3DRECT *rects);
// copy count rectangles from source to points in dest. if rects is null, copy
// the entire source. if points is null, preserve each position. swizzled and
// compressed sources copy as one block and overwrite the supplied rects array
void __stdcall D3DDevice_CopyRects(D3DSurface *source, const D3DRECT *rects,
                                   unsigned int count, D3DSurface *dest,
                                   const POINT *points);
// set tile index, or clear it for a null tile
void D3DDevice_SetTile(unsigned int index, const D3DTILE *tile);
// count the pixels drawn until D3DDevice_EndVisibilityTest. it returns 0
inline long D3DDevice_BeginVisibilityTest(void)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put =
        command_write_two(put, PUSH_COMMAND(NV097_CLEAR_REPORT_VALUE, 2), 1, 1);
    return 0;
}
// end the test and write the pixel count to report index. index must be less
// than VISIBILITY_PAGE * VISIBILITY_PAGES. return zero or E_OUTOFMEMORY
int D3DDevice_EndVisibilityTest(unsigned int index);

// clip the viewport to the render target, or resend the previous viewport for
// null. the upper left corner must lie within the target. either call disables
// scissoring
void __stdcall D3DDevice_SetViewport(const D3DVIEWPORT8 *viewport);
// set light index, without turning it on. it returns 0, or E_OUTOFMEMORY
long __stdcall D3DDevice_SetLight(unsigned int index, const D3DLIGHT8 *light);
// switch light index on or off. at most eight lights can be active (unchecked).
// an unset light defaults to white along the positive z axis. return zero or
// E_OUTOFMEMORY
long __stdcall D3DDevice_LightEnable(unsigned int index, int enable);

// set a stage's texture or palette, or none for null. Direct3D holds a
// reference to each while it is set
void __stdcall D3DDevice_SetTexture(unsigned int stage, D3DTexture *texture);
void __stdcall D3DDevice_SetPalette(unsigned int stage, D3DResource *palette);
// create a surface for a texture level. the surface holds a reference to the
// texture. return null on allocation failure. the caller releases the surface
D3DSurface *__stdcall D3DTexture_GetSurfaceLevel2(D3DTexture *texture,
                                                  unsigned int level);

// make a vertex shader. a null declaration takes no inputs, and a null function
// runs the fixed pipeline. usage is 0 or VERTEX_SHADER_ bits. it returns 0, or
// E_OUTOFMEMORY
long __stdcall D3DDevice_CreateVertexShader(const unsigned int *declaration,
                                            const unsigned int *function,
                                            VertexShaderHandle *handle,
                                            unsigned int usage);
// set the vertex shader: a handle from D3DDevice_CreateVertexShader, which is
// odd, or a D3DFVF_ format, which is even. a shader's program is loaded at
// instruction 0
void __stdcall D3DDevice_SetVertexShader(VertexShaderHandle handle);
// load a shader's program at instruction address, and its constants, without
// setting it
void __stdcall D3DDevice_LoadVertexShader(VertexShaderHandle handle,
                                          unsigned int address);
// select the program at instruction address for the shader identified by
// handle. a zero handle keeps the current shader
void D3DDevice_SelectVertexShader(VertexShaderHandle handle,
                                  unsigned int address);

// how the 192 vertex constants are shared
#define D3DSCM_96CONSTANTS 0 // the fixed pipeline keeps half
#define D3DSCM_192CONSTANTS 1 // programs may use them all
// or'ed in, leaves the viewport's offset and scale out of the constants
#define D3DSCM_NORESERVEDCONSTANTS 0x10

void D3DDevice_SetShaderConstantMode(unsigned int mode);
// set the vertex constant at index, or the four from it, from value's floats,
// four to a constant
void __fastcall D3DDevice_SetVertexShaderConstant1(unsigned int index,
                                                   const float *value);
void __fastcall D3DDevice_SetVertexShaderConstant4(unsigned int index,
                                                   const float *value);
// make a pixel shader from a copy of definition, with one reference. it returns
// 0, or E_OUTOFMEMORY
int __stdcall D3DDevice_CreatePixelShader(const D3DPIXELSHADERDEF *definition,
                                          PixelShader **shader_out);
// set the pixel shader, or none for null. Direct3D holds no reference to it
void D3DDevice_SetPixelShader(PixelShader *shader);
// release a reference to shader and free it on final release. shader must not
// be the current pixel shader
inline void D3DDevice_DeletePixelShader(PixelShader *shader)
{
    if (--shader->references == 0 && shader->owned) {
        XMemFreeDefault(shader,
                        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
    }
}
// set count constants of the pixel shader that is set, from index. each is four
// floats, red, green, blue and alpha, clamped to 0 to 1. there are 16
void __stdcall D3DDevice_SetPixelShaderConstant(unsigned int index,
                                                const float *data,
                                                unsigned int count);

// set a stream's vertex buffer, and the bytes from one vertex to the next.
// Direct3D holds a reference to the buffer while it is set
void __stdcall D3DDevice_SetStreamSource(unsigned int index,
                                         D3DResource *buffer,
                                         unsigned int stride);
// make a vertex buffer of size bytes, or return null when there is no memory
D3DResource *__stdcall D3DDevice_CreateVertexBuffer2(unsigned int size);
// create a vertex buffer of length bytes in *out. usage, fvf and pool are
// ignored. return zero on success or E_OUTOFMEMORY with *out set to null
inline long D3DDevice_CreateVertexBuffer(unsigned int length,
                                         unsigned int usage, unsigned int fvf,
                                         unsigned int pool, D3DResource **out)
{
    D3DResource *buffer = D3DDevice_CreateVertexBuffer2(length);
    *out = buffer;
    return buffer ? 0 : E_OUTOFMEMORY;
}
// draw count vertices, 1 or more, as primitives of type, a D3DPRIMITIVETYPE:
// from data, stride bytes apart, or from the streams, in order from start or by
// indices
void __stdcall D3DDevice_DrawVerticesUP(unsigned int type, unsigned int count,
                                        const void *data, unsigned int stride);
void __stdcall D3DDevice_DrawVertices(unsigned int type, unsigned int start,
                                      unsigned int count);
void __stdcall D3DDevice_DrawIndexedVertices(unsigned int type,
                                             unsigned int count,
                                             const unsigned short *indices);
// run a recorded push buffer, with fixup's patches unless it is null. a
// D3DPUSHBUFFER_RUN_USING_CPU_COPY buffer runs without them
void __stdcall D3DDevice_RunPushBuffer(D3DPushBuffer *buffer, D3DFixup *fixup);

typedef void (*D3DCALLBACK)(unsigned int context);
// run callback with context after the GPU finishes all earlier commands. the
// callback runs in a deferred call and must never wait
// @hack link: plain inline leaves a call to D3DDevice_InsertCallback in
// glare_test_end
__forceinline void D3DDevice_InsertCallback(D3DCALLBACK callback,
                                            unsigned int context)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    put[0] = PUSH_COMMAND(NV097_SET_ZSTENCIL_CLEAR_VALUE, 2);
#ifdef NGB_ARM64
    put[1] = ngb::callback_word(callback);
#else
    put[1] = (unsigned int)callback;
#endif
    put[2] = context;
    put[3] = PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1);
    put[4] = 0;
    put[5] = PUSH_COMMAND(NV097_NO_OPERATION, 1);
    put[6] = SOFTWARE_METHOD_CALLBACK;
    device->put = put + 7;
}

// add or release a reference and return the game reference count. the final
// game release destroys the resource unless Direct3D still holds a reference
unsigned long __stdcall D3DResource_AddRef(D3DResource *resource);
unsigned long __stdcall D3DResource_Release(D3DResource *resource);
// a D3DRESOURCETYPE
int __fastcall D3DResource_GetType(D3DResource *resource);
// return whether Direct3D has resource set, or the chip is still to use it
int __fastcall D3DResource_IsBusy(D3DResource *resource);
// wait until the chip is done with resource
void D3DResource_BlockUntilNotBusy(D3DResource *resource);

// return the render target or depth buffer, or null. the caller releases it
inline D3DSurface *D3DDevice_GetRenderTarget()
{
    D3DSurface *target = D3D__pDevice->render_target;
    if (target) {
        D3DResource_AddRef(target);
    }
    return target;
}

inline D3DSurface *D3DDevice_GetDepthStencilSurface()
{
    D3DSurface *depth = D3D__pDevice->depth_buffer;
    if (!depth) {
        return 0;
    }
    D3DResource_AddRef(depth);
    return depth;
}

// describe a level of a texture, or a surface
inline void D3DTexture_GetLevelDesc(D3DTexture *texture, unsigned int level,
                                    D3DSURFACE_DESC *description)
{
    texture_level_describe(texture, level, description);
}

inline void D3DSurface_GetDesc(D3DSurface *surface,
                               D3DSURFACE_DESC *description)
{
    texture_level_describe((D3DTexture *)surface, 0, description);
}

// store the result of D3DTexture_GetSurfaceLevel2 in *out. return zero even if
// the result is null
inline long D3DTexture_GetSurfaceLevel(D3DTexture *texture, unsigned int level,
                                       D3DSurface **out)
{
    *out = D3DTexture_GetSurfaceLevel2(texture, level);
    return 0;
}

// @hack link: plain inline leaves out-of-line calls in caster_shadow_draw and
// screen_capture_draw, hence __forceinline
__forceinline D3DSurface *
D3DTexture_GetSurfaceLevel2_inline(D3DTexture *texture, unsigned int level)
{
    unsigned int data, pitch, slice, format, size;
    texture_level_layout(texture, 0, level, &data, &pitch, &slice, &format,
                         &size);
    return surface_create((void *)data, format, size, texture);
}

// make a texture of one level. it returns null when there is no memory
// @hack link: marking this inline leaves out-of-line calls in
// screen_shade_create, screen_buffers_create and the callers of
// device_create_texture, so it takes __forceinline
__forceinline D3DTexture *
texture_create(unsigned int width, unsigned int height, unsigned int format)
{
    unsigned int format_word, size_word;
    unsigned int bytes = texture_header_encode(width, height, 1, 1, format, 0,
                                               0, 0, &format_word, &size_word);
#ifdef NGB_ARM64
    D3DTexture *texture = ngb::allocate_texture(bytes);
    if (!texture) {
        return 0;
    }
#else
    D3DTexture *texture = (D3DTexture *)XMemAllocDefault(
        sizeof(D3DTexture), D3D_ALLOC(0, 1, 4, XALLOC_MEMPROTECT_READWRITE));
    if (!texture) {
        return 0;
    }
    void *data = XMemAllocDefault(
        bytes, D3D_ALLOC(1, 0, 7, XALLOC_MEMPROTECT_WRITECOMBINE));
    if (!data) {
        XMemFreeDefault(texture,
                        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
        return 0;
    }
    texture->Data = (unsigned int)data & PHYSICAL_MASK;
#endif
    texture->Common = D3DCOMMON_D3DCREATED | D3DCOMMON_TYPE_TEXTURE | 1;
    texture->Format = format_word;
    texture->Size = size_word;
    texture->Lock = 0;
    return texture;
}

// make a one-level texture and store it in *out. it returns 0, or E_OUTOFMEMORY
// with *out null
// @hack link: plain inline leaves out-of-line calls in ripple_texture_create
// and shadow_resources_create
__forceinline long device_create_texture(unsigned int width,
                                         unsigned int height,
                                         unsigned int format, D3DTexture **out)
{
    D3DTexture *texture = texture_create(width, height, format);
    *out = texture;
    return texture ? 0 : E_OUTOFMEMORY;
}

#ifdef NGB_ARM64
unsigned char *source_vertex_data(D3DResource *buffer);
#endif

// wait for the chip to finish with buffer, then return the buffer memory
// for writing
// @hack link: plain inline leaves out-of-line calls in ripple_strip_project,
// ripple_strip_buffer_create, stage_mesh_colors_scale and point_buffer_next
__forceinline unsigned char *vertex_buffer_lock(D3DResource *buffer)
{
#ifdef NGB_ARM64
    return source_vertex_data(buffer);
#else
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    put[0] = PUSH_COMMAND(NV097_BREAK_VERTEX_BUFFER_CACHE, 1);
    put[1] = 0;
    device->put = put + 2;
    resource_block_until_not_busy(buffer);
    return (unsigned char *)(buffer->Data | PHYSICAL_MAP);
#endif
}

// return buffer's memory without waiting for the chip
inline unsigned char *vertex_buffer_data(D3DResource *buffer)
{
#ifdef NGB_ARM64
    return source_vertex_data(buffer);
#else
    return (unsigned char *)(buffer->Data | PHYSICAL_MAP);
#endif
}
#endif

#endif

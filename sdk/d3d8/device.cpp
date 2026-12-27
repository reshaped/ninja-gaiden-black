// GPU startup and shutdown, default render state and frame buffers

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/math.h"
#include "d3d8/own_draw.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "xapi/debug.h"
#include "xboxkrnl/thread.h"

// the handles the chip finds the device's objects by. those up to
// REPORTS_HANDLE are DMA objects, each a stretch of memory the chip reads
// or writes, and the rest are graphics objects
#define NOTIFIES_HANDLE 2
#define MEMORY_HANDLE 3
#define STATE_HANDLE 4
#define FROM_MEMORY_HANDLE 5
#define PUSH_BUFFER_HANDLE 6
#define COPY_NOTIFIES_HANDLE 7
#define SEMAPHORE_HANDLE 8
#define COLOR_HANDLE 9
#define ZETA_HANDLE 10
#define DESTINATION_HANDLE 11
#define REPORTS_HANDLE 12
#define KELVIN_HANDLE 13
#define MEMORY_COPY_HANDLE 14
#define BLIT_HANDLE 16
#define SURFACES_HANDLE 17
#define PATTERN_HANDLE 18
#define COLOR_KEY_HANDLE 19
#define ROP_HANDLE 20
#define BETA1_HANDLE 21
#define BETA4_HANDLE 22
#define CLIP_HANDLE 24
#define NULL_OBJECT_HANDLE 25

// the graphics objects' classes
#define KELVIN_CLASS 0x97
#define MEMORY_COPY_CLASS 0x39
#define BLIT_CLASS 0x9f
#define SURFACES_CLASS 0x62
#define PATTERN_CLASS 0x44
#define COLOR_KEY_CLASS 0x57
#define ROP_CLASS 0x43
#define BETA1_CLASS 0x12
#define BETA4_CLASS 0x72
#define CLIP_CLASS 0x19
#define NULL_OBJECT_CLASS 0x30

// the count a spin counts down from between two reads of the channel's get
#define POLL_DELAY 400

// tile indices passed to D3DDevice_SetTile for frame and depth buffers
#define FRAME_TILE 0
#define DEPTH_TILE 1

// the engine that RAMHT, the chip's table of objects by handle, gives a
// graphics object. a DMA object's is 0
#define ENGINE_GRAPHICS 1

// device_hardware_init writes these fields into a debug monitor record
struct DebugMonitorInfo {
    unsigned int *flip_count;
    GpuChannelMemory *channel_memory;
    D3DSurface *shown; // the buffer shown
    Gpu *gpu;
    unsigned int unk_10;
    // the bounds of the movie capture's words, movie_command and movie_state
    volatile unsigned int *movie_words;
    volatile unsigned int *movie_words_end;
    long (*state_query)(unsigned int id, unsigned int *out);
    // DEBUG_INFO_SIGNATURE marks the record complete. write it last
    unsigned int signature;
};

// what the debug monitor finds in its record once the device fills it
#define DEBUG_INFO_SIGNATURE 0xabcdef00

// each texture-stage state's value as a device starts, in every stage
unsigned char texture_stage_state_defaults[D3DTSS_MAX] = {
#include "d3d8/device/texture_stage_state_defaults.inc"
};

// each render state's value as a device starts, from PIXEL_SHADER_STATES
// on. the entries of D3DRS_SWAPFILTER, D3DRS_PRESENTATIONINTERVAL and
// D3DRS_MULTISAMPLEMODE are never read. frame_buffers_make sets those three
// states instead
unsigned int render_state_defaults[D3DRS_MAX - PIXEL_SHADER_STATES] = {
#include "d3d8/device/render_state_defaults.inc"
};

unsigned int D3D__TextureState[D3DTSS_MAXSTAGES][D3DTSS_MAX];

D3DDevice d3d_device;

D3DDevice *D3D__pDevice;

unsigned int D3D__DirtyFlags;

unsigned int D3D__RenderState[D3DRS_MAX];

// device_hardware_init saves the mapped register address here. the game never
// reads it
unsigned char *D3D__GpuReg;

unsigned int index_base;

unsigned int soft_display_filter;

// the size and flag offset suggest a VertexShader. device_hardware_init clears
// the record and sets the second word to VERTEX_SHADER_PROGRAM. nothing else
// accesses it
VertexShader unread_3d9468;

// reset the section pragmas so these tables use the default constant section
// instead of D3D_RD
#pragma code_seg()
#pragma data_seg()
#pragma const_seg()
#pragma bss_seg()

const unsigned int
    D3DDIRTYFROMRENDERSTATE[D3DRS_DEFERRED_MAX - D3DRS_SIMPLE_MAX] = {
#include "d3d8/device/D3DDIRTYFROMRENDERSTATE.inc"
};

const unsigned int D3DSIMPLERENDERSTATEENCODE[D3DRS_SIMPLE_MAX] = {
#include "d3d8/device/D3DSIMPLERENDERSTATEENCODE.inc"
};
#pragma code_seg("D3D")
#pragma data_seg("D3D_RW")
#pragma const_seg("D3D_RD")
#pragma bss_seg("D3D_ZI")

#define NV097_SET_CONTEXT_DMA_NOTIFIES 0x180
#define NV097_SET_CONTEXT_DMA_STATE 0x190
#define NV097_SET_CONTEXT_DMA_REPORT 0x1a8
#define NV097_SET_FLAT_SHADE_OP 0x9fc
#define NV097_SET_EDGE_FLAG 0x16bc
#define NV097_SET_SEMAPHORE_OFFSET 0x1d6c
#define NV097_SET_COMPRESS_ZBUFFER_EN 0x1d80
#define NV097_SET_SHADOW_ZSLOPE_THRESHOLD 0x1e68

// +infinity, as a float's bits
#define FLOAT_INFINITY_BITS 0x7f800000

// give the 3D object its DMA objects and its first states
void device_initial_commands_write()
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    put = command_write_three(put,
                              PUSH_COMMAND(NV097_SET_CONTEXT_DMA_NOTIFIES, 3),
                              NOTIFIES_HANDLE, MEMORY_HANDLE, MEMORY_HANDLE);
    put[0] = PUSH_COMMAND(NV097_SET_CONTEXT_DMA_STATE, 6);
    put[1] = STATE_HANDLE;
    put[2] = COLOR_HANDLE;
    put[3] = ZETA_HANDLE;
    put[4] = MEMORY_HANDLE;
    put[5] = MEMORY_HANDLE;
    put[6] = SEMAPHORE_HANDLE;
    put += 7;
    put = command_write(put, PUSH_COMMAND(NV097_SET_CONTEXT_DMA_REPORT, 1),
                        REPORTS_HANDLE);
    put = command_write(put, PUSH_COMMAND(NV097_SET_SEMAPHORE_OFFSET, 1), 0);
    device->put = put;
    put = push_begin(device);
    put = command_write(put, PUSH_COMMAND(NV097_SET_FLAT_SHADE_OP, 1), 1);
    put = command_write_four_floats(
        put, PUSH_COMMAND(NV097_SET_EYE_POSITION, 4), 0.0F, 0.0F, 0.0F, 1.0F);
    put = command_write(put, PUSH_COMMAND(NV097_SET_EDGE_FLAG, 1), 1);
    put =
        command_write(put, PUSH_COMMAND(NV097_SET_SHADER_OTHER_STAGE_INPUT, 1),
                      STAGE_INPUTS_DEFAULT);
    put = command_write(put, PUSH_COMMAND(NV097_SET_COMPRESS_ZBUFFER_EN, 1), 1);
    put = command_write(put, PUSH_COMMAND(NV097_SET_SHADOW_ZSLOPE_THRESHOLD, 1),
                        FLOAT_INFINITY_BITS);
    device->put = put;
    D3DDevice_SetShaderConstantMode(D3DSCM_96CONSTANTS);
}

#define NV039_SET_CONTEXT_DMA_NOTIFIES 0x180
#define NV062_SET_CONTEXT_DMA_IMAGE_SOURCE 0x184
#define NV09F_SET_CONTEXT_COLOR_KEY 0x184
#define NV09F_SET_OPERATION 0x2fc
#define NV09F_SET_OPERATION_SRCCOPY 3

// bind each subchannel to its object, connect the 2D objects and send the
// initial 3D commands. the device caches the blit operation in its copy state
void device_objects_bind()
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    put = command_write(put, PUSH_COMMAND(SET_OBJECT, 1), KELVIN_HANDLE);
    put =
        command_write(put, PUSH_COMMAND(MEMORY_COPY_SUBCHANNEL | SET_OBJECT, 1),
                      MEMORY_COPY_HANDLE);
    put = command_write(put, PUSH_COMMAND(BLIT_SUBCHANNEL | SET_OBJECT, 1),
                        BLIT_HANDLE);
    put = command_write(put, PUSH_COMMAND(SURFACES_SUBCHANNEL | SET_OBJECT, 1),
                        SURFACES_HANDLE);
    put = command_write(put, PUSH_COMMAND(PATTERN_SUBCHANNEL | SET_OBJECT, 1),
                        PATTERN_HANDLE);
    // @hack spelling: the next three commands written at put, put + 2 and put +
    // 4 and put moved past them once, rather than put = command_write(put, ...)
    // for each. copy_rop_state cleared before copy_state rather than in the
    // device's order of the two
    command_write(
        put,
        PUSH_COMMAND(MEMORY_COPY_SUBCHANNEL | NV039_SET_CONTEXT_DMA_NOTIFIES,
                     1),
        COPY_NOTIFIES_HANDLE);
    command_write(put + 2,
                  PUSH_COMMAND(BLIT_SUBCHANNEL | NV09F_SET_OPERATION, 1),
                  NV09F_SET_OPERATION_SRCCOPY);
    memset(&device->copy_rop_state, 0, sizeof(device->copy_rop_state));
    memset(&device->copy_state, 0, sizeof(device->copy_state));
    // @hack redundant: ColorFormat cleared again after the memset
    device->copy_state.ColorFormat = 0;
    device->copy_state.Operation = NV09F_SET_OPERATION_SRCCOPY;
    command_write_two(
        put + 4,
        PUSH_COMMAND(SURFACES_SUBCHANNEL | NV062_SET_CONTEXT_DMA_IMAGE_SOURCE,
                     2),
        MEMORY_HANDLE, DESTINATION_HANDLE);
    put += 7;
    // the blit's colour key, clip, pattern, raster operation, two blends and
    // surfaces: the null object for each but the surfaces
    put[0] = PUSH_COMMAND(BLIT_SUBCHANNEL | NV09F_SET_CONTEXT_COLOR_KEY, 7);
    put[1] = NULL_OBJECT_HANDLE;
    put[2] = NULL_OBJECT_HANDLE;
    put[3] = NULL_OBJECT_HANDLE;
    put[4] = NULL_OBJECT_HANDLE;
    put[5] = NULL_OBJECT_HANDLE;
    put[6] = NULL_OBJECT_HANDLE;
    put[7] = SURFACES_HANDLE;
    device->put = put + 8;
    device_initial_commands_write();
}

// set a new device's default transforms and states, through their setters
void device_default_states_set()
{
    D3DDevice *device = D3D__pDevice;
    for (unsigned int i = 0; i < D3DTS_MAX; i++) {
        D3DDevice_SetTransform(i, &identity_transform);
    }
    for (unsigned int state = PIXEL_SHADER_STATES; state < D3DRS_MAX; state++) {
        if (state == D3DRS_MULTISAMPLEMODE || state == D3DRS_SWAPFILTER ||
            state == D3DRS_PRESENTATIONINTERVAL) {
            continue;
        }
        D3DDevice_SetRenderStateNotInline(
            state, render_state_defaults[state - PIXEL_SHADER_STATES]);
    }
    D3DDevice_SetRenderStateNotInline(D3DRS_ZENABLE,
                                      device->depth_surface != 0);
    for (unsigned int stage = 0; stage < D3DTSS_MAXSTAGES; stage++) {
        for (unsigned int state = 0; state < D3DTSS_MAX; state++) {
            D3DDevice_SetTextureStageStateNotInline(
                stage, state, texture_stage_state_defaults[state]);
        }
        D3DDevice_SetTextureState_TexCoordIndex(stage, stage);
        D3DDevice_SetTexture(stage, 0);
    }
    D3DDevice_SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    D3DDevice_SetScreenSpaceOffset_inline(0.0F, 0.0F);
}

#define CHANNEL_MEMORY_PART 8 // the words of each of its three parts

// the last byte of the DMA objects over memory
#define MEMORY_LIMIT 0x7ffafff

// reserve these instances and create the 3D object in the first one
#define KELVIN_INSTANCES 0x33

// the device's depth_pitch, which NV097_SET_SURFACE_PITCH sends, until a
// depth buffer is first set: 64 bytes, the least pitch a surface's Size
// word holds
#define DEPTH_PITCH_NONE 0x40

// replaces the jump at physical address zero once the GPU reaches the buffer
#define JUMP_TAKEN 0xdeadbeef

// RAMHT starts at gpu->ramht. each RAMHT_ENTRY_SIZE entry holds a handle and a
// context word. the high byte of the context combines the channel number and
// RAMHT_VALID. the next byte identifies the engine and the low 16 bits hold the
// instance
#define RAMHT_HASH_BITS 11
#define RAMHT_ENTRY_SIZE 8
#define RAMHT_VALID 0x80

#define FLICKER_FILTER_START 5

// enter handle in RAMHT for instance and engine on the gpu's channel, at the
// entry that the xor of handle's RAMHT_HASH_BITS-bit pieces gives
// @hack spelling: the handle's first fold kept in fold and bound to slot by a
// reference, rather than one expression. the mapping read into area first and
// named again as registers, and the channel read between the folds, rather than
// gpu->registers and gpu->channel at their uses
// @hack link: __forceinline, as plain inline would make device_hardware_init
// call this function out of line
static __forceinline void gpu_object_enter(Gpu *gpu, unsigned int handle,
                                           unsigned int engine,
                                           unsigned int instance)
{
    unsigned char *area = gpu->registers;
    unsigned int fold = (handle >> RAMHT_HASH_BITS) ^ handle;
    unsigned int channel = gpu->channel;
    unsigned int &slot = fold;
    slot = ((slot >> RAMHT_HASH_BITS) ^ handle) & ((1 << RAMHT_HASH_BITS) - 1);
    unsigned char *registers = area;
    unsigned int entry = slot * RAMHT_ENTRY_SIZE + gpu->ramht;
    register_write(registers, entry, handle);
    register_write(registers, entry + 4,
                   ((channel | RAMHT_VALID) << 24) | (engine << 16) |
                       (instance & 0xffff));
}

// @hack link: plain inline would make device_hardware_init call this function
// out of line, so declare it __forceinline
static __forceinline void gpu_dma_object_enter(Gpu *gpu, GpuDmaObject *object)
{
    gpu_object_enter(gpu, object->handle, object->engine, object->instance);
}

// make instance a graphics object: class_word, flags and two words of 0
static inline void gpu_instance_init(Gpu *gpu, unsigned int instance,
                                     unsigned int class_word,
                                     unsigned int flags)
{
    unsigned char *registers = gpu->registers;
    instance_write(registers, instance, 0, class_word);
    instance_write(registers, instance, 1, flags);
    instance_write(registers, instance, 2, 0);
    instance_write(registers, instance, 3, 0);
}

// make a graphics object in the next free instance, in RAMHT under handle
// @hack link: force inlining with __forceinline. plain inline would leave an
// out-of-line call in device_hardware_init
static __forceinline void gpu_graphics_object_create(Gpu *gpu,
                                                     unsigned int handle,
                                                     unsigned int class_word,
                                                     unsigned int flags)
{
    unsigned int instance = gpu->next_instance++;
    gpu_instance_init(gpu, instance, class_word, flags);
    gpu_object_enter(gpu, handle, ENGINE_GRAPHICS, instance);
}

long __stdcall device_hardware_init(D3DDevice *device,
                                    D3DPRESENT_PARAMETERS *parameters)
{
    unsigned int *memory = (unsigned int *)XMemAllocDefault(
        3 * CHANNEL_MEMORY_PART * sizeof(unsigned int),
        D3D_ALLOC(1, 0, 12, XALLOC_MEMPROTECT_READWRITE));
    device->gpu.channel_memory.memory = memory;
    if (!memory) {
        return E_OUTOFMEMORY;
    }
    device->done = memory;
    device->gpu.channel_memory.notifies = memory + CHANNEL_MEMORY_PART;
    device->gpu.channel_memory.copy_notifies =
        device->gpu.channel_memory.notifies + CHANNEL_MEMORY_PART;
    memset(device->gpu.channel_memory.notifies, 0,
           2 * CHANNEL_MEMORY_PART * sizeof(unsigned int));
    long result = push_buffer_create(device);
    if (result < 0) {
        return result;
    }
    D3D__DirtyFlags |= DIRTY_STAGES | DIRTY_STREAMS | DIRTY_POINTS |
                       DIRTY_TRANSFORMS | DIRTY_TEXTURE_TRANSFORMS |
                       DIRTY_COMBINERS | DIRTY_LIGHTING | DIRTY_FOG |
                       DIRTY_TEXTURE_MODES | DIRTY_LIGHT_SLOTS;
    device->depth_pitch = DEPTH_PITCH_NONE;
    // @bug logic: if the kernel fails to connect the interrupt, initialization
    // continues even though the chip never started
    gpu_create(&device->gpu);

    GpuDmaObject notifies, memory_object, state, from_memory, push_buffer,
        copy_notifies, semaphore, color, zeta, destination, reports;
    gpu_dma_object_create(&device->gpu, &memory_object, MEMORY_HANDLE,
                          GPU_DMA_IN_MEMORY, 0, MEMORY_LIMIT);
    gpu_dma_object_create(&device->gpu, &from_memory, FROM_MEMORY_HANDLE,
                          GPU_DMA_FROM_MEMORY, 0, MEMORY_LIMIT);
    gpu_dma_object_create(&device->gpu, &state, STATE_HANDLE, GPU_DMA_TO_MEMORY,
                          0, MEMORY_LIMIT);
    gpu_dma_object_create(&device->gpu, &color, COLOR_HANDLE, GPU_DMA_IN_MEMORY,
                          0, MEMORY_LIMIT);
    device->gpu.channel_memory.color_instance = color.instance;
    gpu_dma_object_create(&device->gpu, &zeta, ZETA_HANDLE, GPU_DMA_IN_MEMORY,
                          0, MEMORY_LIMIT);
    device->gpu.channel_memory.zeta_instance = zeta.instance;
    gpu_dma_object_create(&device->gpu, &destination, DESTINATION_HANDLE,
                          GPU_DMA_IN_MEMORY, 0, MEMORY_LIMIT);
    device->gpu.channel_memory.destination_instance = destination.instance;
    gpu_dma_object_create(&device->gpu, &notifies, NOTIFIES_HANDLE,
                          GPU_DMA_TO_MEMORY,
                          (unsigned int)device->gpu.channel_memory.notifies,
                          CHANNEL_MEMORY_PART * sizeof(unsigned int) - 1);
    gpu_dma_object_create(
        &device->gpu, &copy_notifies, COPY_NOTIFIES_HANDLE, GPU_DMA_IN_MEMORY,
        (unsigned int)device->gpu.channel_memory.copy_notifies,
        CHANNEL_MEMORY_PART * sizeof(unsigned int) - 1);
    // report and semaphore DMA limits point one byte past their buffers. other
    // limits point to the last byte
    gpu_dma_object_create(&device->gpu, &reports, REPORTS_HANDLE,
                          GPU_DMA_IN_MEMORY, PHYSICAL_MAP, PHYSICAL_MASK + 1);
    gpu_dma_object_create(&device->gpu, &semaphore, SEMAPHORE_HANDLE,
                          GPU_DMA_IN_MEMORY, (unsigned int)device->done,
                          CHANNEL_MEMORY_PART * sizeof(unsigned int));
    gpu_dma_object_create(&device->gpu, &push_buffer, PUSH_BUFFER_HANDLE,
                          GPU_DMA_FROM_MEMORY, 0, MEMORY_LIMIT);
    ChannelControl *channel;
    gpu_channel_create(&device->gpu, &push_buffer, &channel);
    gpu_dma_object_enter(&device->gpu, &push_buffer);
    gpu_dma_object_enter(&device->gpu, &reports);
    gpu_dma_object_enter(&device->gpu, &notifies);
    gpu_dma_object_enter(&device->gpu, &copy_notifies);
    gpu_dma_object_enter(&device->gpu, &state);
    gpu_dma_object_enter(&device->gpu, &from_memory);
    gpu_dma_object_enter(&device->gpu, &memory_object);
    gpu_dma_object_enter(&device->gpu, &color);
    gpu_dma_object_enter(&device->gpu, &zeta);
    gpu_dma_object_enter(&device->gpu, &destination);
    gpu_dma_object_enter(&device->gpu, &semaphore);

    Gpu *gpu = &device->gpu;
    unsigned int kelvin_instance = gpu->next_instance;
    gpu->next_instance = kelvin_instance + KELVIN_INSTANCES;
    gpu->graphics_reset[gpu->channel] = kelvin_instance;
    gpu_graphics_context_init(gpu);
    gpu_instance_init(gpu, kelvin_instance, KELVIN_CLASS, 0xa00);
    gpu_object_enter(gpu, KELVIN_HANDLE, ENGINE_GRAPHICS, kelvin_instance);
    gpu_graphics_object_create(gpu, MEMORY_COPY_HANDLE,
                               MEMORY_COPY_CLASS | 0x1000000, 0);
    gpu_graphics_object_create(gpu, BLIT_HANDLE, BLIT_CLASS, 0);
    gpu_graphics_object_create(gpu, SURFACES_HANDLE, SURFACES_CLASS, 0);
    gpu_graphics_object_create(gpu, PATTERN_HANDLE, PATTERN_CLASS, 0x201);
    gpu_graphics_object_create(gpu, COLOR_KEY_HANDLE, COLOR_KEY_CLASS, 0xb00);
    gpu_graphics_object_create(gpu, ROP_HANDLE, ROP_CLASS, 0);
    gpu_graphics_object_create(gpu, BETA1_HANDLE, BETA1_CLASS, 0);
    gpu_graphics_object_create(gpu, BETA4_HANDLE, BETA4_CLASS, 0);
    gpu_graphics_object_create(gpu, CLIP_HANDLE, CLIP_CLASS, 0);
    gpu_graphics_object_create(gpu, NULL_OBJECT_HANDLE, NULL_OBJECT_CLASS, 0);

    // @hack spelling: the mapping read into mapped and D3D__GpuReg given it
    // through a reference to device->registers, rather than device->registers =
    // device->gpu.registers and then D3D__GpuReg = device->registers
    unsigned char *mapped = device->gpu.registers;
    unsigned char *const &copy = device->registers;
    device->registers = mapped;
    device->channel = channel;
    D3D__GpuReg = copy;
    // the channel starts reading at physical address 0, where a jump sends
    // it to the push buffer. the chip has taken the jump once its get
    // reaches put
    *(unsigned int *)PHYSICAL_MAP =
        ((unsigned int)device->base & PHYSICAL_MASK) + PUSH_JUMP;
    // @asm opcode: wbinvd, which writes the processor's caches back to
    // memory, for the chip to read the jump
    // clang-format off
    __asm {
        wbinvd
    }
    // clang-format on
    push_kick_off(device);
    unsigned int get;
    while (((get = device->channel->get) & PHYSICAL_MASK) !=
           ((unsigned int)device->put & PHYSICAL_MASK)) {
        volatile unsigned int count = POLL_DELAY;
        while (--count)
            ;
    }
    *(unsigned int *)PHYSICAL_MAP = JUMP_TAKEN;
    device_objects_bind();
    result = frame_buffers_make(device, parameters);
    if (result < 0) {
        return result;
    }
    result = gpu_display_mode_set(
        &device->gpu, parameters->BackBufferWidth, parameters->BackBufferHeight,
        parameters->FullScreen_RefreshRateInHz, parameters->Flags,
        parameters->BackBufferFormat, surface_pitch(device->buffers[1]));
    if (result < 0) {
        return result;
    }
    fence_insert(0);
    while (gpu_is_busy())
        ;
    device->vertex_shader = &fvf_vertex_shader;
    D3DDevice_SetVertexShader(D3DFVF_XYZRHW);
    D3DDevice_SetVertexShader(D3DFVF_XYZ);
    memset(&unread_3d9468, 0, sizeof(unread_3d9468));
    unread_3d9468.flags = VERTEX_SHADER_PROGRAM;
    D3DDevice_SetRenderTarget(device->buffers[0], device->depth_surface);
    device_default_states_set();
    D3DDevice_Clear(0, 0, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0F, 0);

    DebugMonitor *monitor = KeGetCurrentPrcb()->DebugMonitorData;
    if (monitor) {
        DebugMonitorInfo *info = monitor->device_info;
        if (info) {
            info->flip_count = &device->gpu.flip_count;
            info->channel_memory = &device->gpu.channel_memory;
            info->shown = device->buffers[1];
            info->gpu = &device->gpu;
            info->movie_words = &device->movie_command;
            info->movie_words_end = &device->movie_state + 1;
            info->state_query = debug_state_query;
            info->signature = DEBUG_INFO_SIGNATURE;
        }
    }
    D3DDevice_SetFlickerFilter(FLICKER_FILTER_START);
    D3DDevice_SetSoftDisplayFilter(FALSE);
    return 0;
}

void device_destroy(D3DDevice *device)
{
    // @bug memory: push_buffer_create sets put before it allocates the ring of
    // fences. if that allocation fails, device_hardware_init returns with the
    // chip registers still unmapped and its channel not yet made. the fence in
    // device_wait_all then writes through both while they are null
    if (device->put) {
        device_wait_all();
        // a jump back to the buffer's start, written at put, ends what the
        // chip reads. the wait is for its get to reach the start
        *device->put = ((unsigned int)device->base & PHYSICAL_MASK) + PUSH_JUMP;
        device->put = device->base;
        push_kick_off(device);
        unsigned int get;
        while (((get = device->channel->get) & PHYSICAL_MASK) !=
               ((unsigned int)device->base & PHYSICAL_MASK)) {
            volatile unsigned int count = POLL_DELAY;
            while (--count)
                ;
        }
    }
    // @hack spelling: access the flips and registers through a separate gpu
    // pointer rather than device->gpu. store the flip index in a local instead
    // of writing gpu->flips[gpu->flip_count & 1]
    Gpu *gpu = &device->gpu;
    unsigned int flip = gpu->flip_count & 1;
    while (gpu->flips[flip].pending)
        ;
    frame_buffers_free(device);
    if (device->base) {
        XMemFreeDefault((void *)device->base,
                        D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
    }
    if (device->fences) {
        XMemFreeDefault(device->fences,
                        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
    }
    if (device->index_buffer) {
        resource_internal_release(device->index_buffer);
    }
    for (unsigned int stage = 0; stage < D3DTSS_MAXSTAGES; stage++) {
        if (device->textures[stage]) {
            resource_internal_release(device->textures[stage]);
        }
        if (device->palettes[stage]) {
            resource_internal_release(device->palettes[stage]);
        }
    }
    for (unsigned int stream = 0; stream < VERTEX_STREAMS; stream++) {
        if (vertex_streams[stream].buffer) {
            resource_internal_release(vertex_streams[stream].buffer);
        }
    }
    for (unsigned int page = 0; page < VISIBILITY_PAGES; page++) {
        if (device->reports[page]) {
            XMemFreeDefault(device->reports[page],
                            D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
        }
    }
    if (device->gpu.channel_memory.memory) {
        XMemFreeDefault(device->gpu.channel_memory.memory,
                        D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
    }
    if (device->lights) {
        XMemFreeDefault(device->lights,
                        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
    }
    if (gpu->registers) {
        register_write(gpu->registers, PMC_INTR_EN_0, 0);
        gpu_shut_down(gpu);
    }
    memset(vertex_streams, 0, sizeof(vertex_streams));
}

void __stdcall frame_buffers_free(D3DDevice *device)
{
    // @bug mismatched-call: if setup fails before gpu_create maps the
    // registers, device_destroy passes null here. only AV_QUERY_ options permit
    // null registers. this call uses AV_OPTION_BLANK_SCREEN
    if (!AvGetSavedDataAddress()) {
        AvSendTVEncoderOption(device->gpu.registers, AV_OPTION_BLANK_SCREEN, 1,
                              0);
    }
    if (device->render_target) {
        surface_stamp(device, device->render_target);
        resource_internal_release_with_parent(device->render_target);
        device->render_target = 0;
    }
    if (device->depth_buffer) {
        surface_stamp(device, device->depth_buffer);
        resource_internal_release_with_parent(device->depth_buffer);
        device->depth_buffer = 0;
    }
    for (unsigned int i = 0; i < device->buffer_count; i++) {
        if (device->buffers[i]) {
            // @bug memory: frame_buffers_make adds a second reference only
            // after all buffers exist. on partial failure this release drops
            // the only reference and resource_destroy passes a surface embedded
            // in the device to XMemFreeDefault
            D3DResource_Release(device->buffers[i]);
            device->buffers[i] = 0;
        }
    }
    if (device->depth_surface) {
        D3DResource_Release(device->depth_surface);
        device->depth_surface = 0;
    }
    if (device->depth_memory) {
        D3DDevice_SetTile(DEPTH_TILE, 0);
        XMemFreeDefault(device->depth_memory,
                        D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
        device->depth_memory = 0;
    }
    if (device->buffer_memory) {
        D3DDevice_SetTile(FRAME_TILE, 0);
        XMemFreeDefault(device->buffer_memory,
                        D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
        device->buffer_memory = 0;
    }
    if (device->front_memory) {
        XMemFreeDefault(device->front_memory,
                        D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
        device->front_memory = 0;
    }
}

// a MultiSampleType's samples across a pixel and down it. buffers[0] is
// drawn that many times wider and taller
#define MULTISAMPLE_SCALE_X(type) ((type) >> 4 & 0xf)
#define MULTISAMPLE_SCALE_Y(type) ((type) & 0xf)
#define MULTISAMPLE_SCALES 0xff
// the scales of two samples across and one down
#define MULTISAMPLE_TWO_SAMPLES 0x21
// both MULTISAMPLE_MULTI and MULTISAMPLE_SUPER cause a filtered copy of
// buffers[0] on every swap. MULTISAMPLE_MULTI determines D3DRS_MULTISAMPLEMODE
#define MULTISAMPLE_MULTI 0x1000
#define MULTISAMPLE_SUPER 0x2000
// the filter each gives D3DRS_SWAPFILTER. with neither it is D3DTEXF_LINEAR
#define MULTISAMPLE_QUINCUNX 0x100
#define MULTISAMPLE_GAUSSIAN 0x200
// the format buffers[0] is drawn in. with none, it is the back buffers'
#define MULTISAMPLE_FORMAT 0xf0000

#define UNTILED_WIDTH 1920

#define NV097_SET_FLIP_READ 0x120

// the frame buffers are the surfaces the game hands in, or memory of their
// own. their own memory is one stretch for all of them, or with
// DEVICE_SWAP_BY_COPY one for buffers[0] and another for the buffers shown,
// which take the parameters' size unscaled
long __stdcall frame_buffers_make(D3DDevice *device,
                                  D3DPRESENT_PARAMETERS *parameters)
{
    unsigned int back_count = 1;
    if (parameters->BackBufferCount >= 1) {
        back_count = parameters->BackBufferCount;
    }
    unsigned int format = format_linear(parameters->BackBufferFormat);
    unsigned int depth_format =
        format_linear(parameters->AutoDepthStencilFormat);
    unsigned int width = parameters->BackBufferWidth;
    unsigned int height = parameters->BackBufferHeight;
    D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
        parameters->FullScreen_PresentationInterval;
    device->swap_effect = parameters->SwapEffect;
    unsigned int buffer_count = back_count + 1;
    device->buffer_count = buffer_count;
    device->flags &= ~DEVICE_SWAP_BY_COPY;
    // @hack type: by_copy is an int rather than a bool
    int by_copy = 0;
    if ((parameters->MultiSampleType &
         (MULTISAMPLE_MULTI | MULTISAMPLE_SUPER)) ||
        parameters->SwapEffect == D3DSWAPEFFECT_COPY) {
        by_copy = 1;
        device->flags |= DEVICE_SWAP_BY_COPY;
    }
    unsigned int multisample = parameters->MultiSampleType;
    if (!multisample) {
        multisample = D3DMULTISAMPLE_NONE;
    }
    unsigned int scale_x = MULTISAMPLE_SCALE_X(multisample);
    unsigned int scale_y = MULTISAMPLE_SCALE_Y(multisample);
    device->multisample = multisample;
    device->target_scale_x = (float)scale_x;
    device->target_scale_y = (float)scale_y;
    unsigned int mode = D3DMULTISAMPLEMODE_1X;
    if (multisample & MULTISAMPLE_MULTI) {
        // @hack spelling: D3DMULTISAMPLEMODE_4X stored before the two-sample
        // test, rather than one mode chosen and stored once
        mode = D3DMULTISAMPLEMODE_4X;
        if ((multisample & MULTISAMPLE_SCALES) == MULTISAMPLE_TWO_SAMPLES) {
            mode = D3DMULTISAMPLEMODE_2X;
        }
    }
    unsigned int filter = D3DTEXF_LINEAR;
    if (multisample & MULTISAMPLE_QUINCUNX) {
        filter = D3DTEXF_QUINCUNX;
    } else if (multisample & MULTISAMPLE_GAUSSIAN) {
        filter = D3DTEXF_GAUSSIANCUBIC;
    }
    D3D__RenderState[D3DRS_MULTISAMPLEMODE] = mode;
    D3D__RenderState[D3DRS_SWAPFILTER] = filter;
    if (parameters->BufferSurfaces[0]) {
        for (unsigned int i = 0; i < buffer_count; i++) {
            device->surfaces[i] = *parameters->BufferSurfaces[i];
            device->buffers[i] = &device->surfaces[i];
        }
        if (parameters->DepthStencilSurface) {
            device->depth = *parameters->DepthStencilSurface;
            device->depth_surface = &device->depth;
        }
    } else {
        unsigned int drawn_format = format;
        switch (parameters->MultiSampleType & MULTISAMPLE_FORMAT) {
        case D3DMULTISAMPLE_PREFILTER_FORMAT_X1R5G5B5:
            drawn_format = D3DFMT_LIN_X1R5G5B5;
            break;
        case D3DMULTISAMPLE_PREFILTER_FORMAT_R5G6B5:
            drawn_format = D3DFMT_LIN_R5G6B5;
            break;
        case D3DMULTISAMPLE_PREFILTER_FORMAT_X8R8G8B8:
            drawn_format = D3DFMT_LIN_X8R8G8B8;
            break;
        case D3DMULTISAMPLE_PREFILTER_FORMAT_A8R8G8B8:
            drawn_format = D3DFMT_LIN_A8R8G8B8;
            break;
        }
        unsigned int drawn_width = scale_x * width;
        unsigned int drawn_height = scale_y * height;
        unsigned int pitch = tile_pitch(drawn_format, drawn_width);
        unsigned int format_word, size_word;
        unsigned int frame_bytes =
            texture_header_encode(drawn_width, drawn_height, 1, 1, drawn_format,
                                  pitch, 0, 0, &format_word, &size_word);
        unsigned int drawn_count = by_copy ? 1 : buffer_count;
        unsigned int size =
            (drawn_count * frame_bytes + pitch - 1) / pitch * pitch;
        // a tile's size is a multiple of D3DTILE_ALIGNMENT, and of its pitch
        while (size & (D3DTILE_ALIGNMENT - 1)) {
            size += pitch;
        }
        char *memory = (char *)contiguous_alloc(size, D3DTILE_ALIGNMENT,
                                                XALLOC_MEMPROTECT_WRITECOMBINE);
        if (!memory) {
            return E_OUTOFMEMORY;
        }
        device->buffer_memory = memory;
        for (unsigned int i = 0; i < drawn_count; i++) {
            D3DSurface *surface = &device->surfaces[i];
            device->buffers[i] = surface;
            surface->Common = D3DCOMMON_D3DCREATED | D3DCOMMON_TYPE_SURFACE | 1;
            surface->Data = (unsigned int)memory & PHYSICAL_MASK;
            surface->Format = format_word;
            surface->Size = size_word;
            surface->Parent = 0;
            surface->Lock = 0;
            memory += frame_bytes;
        }
        if (drawn_width != UNTILED_WIDTH) {
            D3DTILE tile;
            memset(&tile, 0, sizeof(tile));
            tile.pMemory = device->buffer_memory;
            tile.Size = size;
            tile.Pitch = surface_pitch(device->buffers[0]);
            D3DDevice_SetTile(FRAME_TILE, &tile);
        }
        if (by_copy) {
            unsigned int shown_bytes = texture_header_encode(
                width, height, 1, 1, format, 0, 0, 0, &format_word, &size_word);
            memory = (char *)contiguous_alloc(shown_bytes * back_count,
                                              D3DTILE_ALIGNMENT,
                                              XALLOC_MEMPROTECT_WRITECOMBINE);
            if (!memory) {
                return E_OUTOFMEMORY;
            }
            device->front_memory = memory;
            for (unsigned int i = 1; i <= back_count; i++) {
                D3DSurface *surface = &device->surfaces[i];
                device->buffers[i] = surface;
                surface->Common =
                    D3DCOMMON_D3DCREATED | D3DCOMMON_TYPE_SURFACE | 1;
                surface->Data = (unsigned int)memory & PHYSICAL_MASK;
                surface->Format = format_word;
                surface->Size = size_word;
                surface->Parent = 0;
                surface->Lock = 0;
                memory += shown_bytes;
            }
        }
        if (parameters->EnableAutoDepthStencil) {
            unsigned int depth_pitch = tile_pitch(depth_format, drawn_width);
            unsigned int depth_bytes = texture_header_encode(
                drawn_width, drawn_height, 1, 1, depth_format, depth_pitch, 0,
                0, &format_word, &size_word);
            unsigned int depth_size =
                (depth_bytes + depth_pitch - 1) / depth_pitch * depth_pitch;
            while (depth_size & (D3DTILE_ALIGNMENT - 1)) {
                depth_size += depth_pitch;
            }
            memory = (char *)contiguous_alloc(depth_size, D3DTILE_ALIGNMENT,
                                              XALLOC_MEMPROTECT_WRITECOMBINE);
            if (!memory) {
                return E_OUTOFMEMORY;
            }
            device->depth_memory = memory;
            device->depth_surface = &device->depth;
            D3DSurface *depth = &device->depth;
            depth->Common = D3DCOMMON_D3DCREATED | D3DCOMMON_TYPE_SURFACE | 1;
            depth->Data = (unsigned int)memory & PHYSICAL_MASK;
            depth->Format = format_word;
            depth->Size = size_word;
            depth->Parent = 0;
            depth->Lock = 0;
            if (drawn_width != UNTILED_WIDTH) {
                D3DTILE tile;
                memset(&tile, 0, sizeof(tile));
                tile.Flags = D3DTILE_FLAGS_ZBUFFER | D3DTILE_FLAGS_ZCOMPRESS;
                tile.pMemory = memory;
                tile.Size = depth_size;
                tile.Pitch = surface_pitch(device->depth_surface);
                if ((format_info[depth_format] & FORMAT_PIXEL_BITS) == 32) {
                    tile.Flags |= D3DTILE_FLAGS_Z32BITS;
                }
                D3DDevice_SetTile(DEPTH_TILE, &tile);
            }
        }
    }
    for (unsigned int i = 0; i < device->buffer_count; i++) {
        D3DResource_AddRef(device->buffers[i]);
    }
    if (device->depth_surface) {
        D3DResource_AddRef(device->depth_surface);
    }
    // NV097_SET_FLIP_READ starts a sequence of three values. flips start
    // reading buffer 0 and writing buffer 1, then cycle through buffer_count
    // buffers
    PushWord *put = push_begin(device);
    device->put = command_write_three(put, PUSH_COMMAND(NV097_SET_FLIP_READ, 3),
                                      0, 1, device->buffer_count);
    return 0;
}

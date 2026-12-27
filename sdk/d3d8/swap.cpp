// present by flipping buffers or by filtered copy when DEVICE_SWAP_BY_COPY is
// set. swap also rotates frame buffers and applies pending display modes

#include <d3d8.h>
#include <d3d8types.h>
#include <windef.h>
#include <xboxkrnl.h>
#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/movie_capture.h"
#include "d3d8/own_draw.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#define NV097_FLIP_INCREMENT_WRITE 0x12c

// @hack link: display_mode_apply would call an inline version out of line, so
// this uses __forceinline
static __forceinline void display_mode_set_in_steps(unsigned char *registers,
                                                    unsigned int mode,
                                                    unsigned int format,
                                                    unsigned int pitch,
                                                    unsigned int frame_buffer)
{
    unsigned long step = 0;
    do {
        D3DDevice_BlockUntilVerticalBlank();
        step = AvSetDisplayMode(registers, step, mode, format, pitch,
                                frame_buffer);
    } while (step);
}

// wait for the fence of the swap before last, then count this swap
static inline void swap_begin(D3DDevice *device)
{
    fence_insert(0);
    unsigned int fence =
        device->swap_fences[(device->gpu.channel_memory.swap_count - 1) & 1];
    if (fence) {
        time_wait(fence, TIME_WAIT_FLIP);
    }
    device->gpu.channel_memory.swap_count++;
}

// NV097_NO_OPERATION's value that queues a flip to the picture at address,
// waiting as D3DRS_PRESENTATIONINTERVAL asks
unsigned int flip_method_value(unsigned int address)
{
    unsigned int interval = D3D__RenderState[D3DRS_PRESENTATIONINTERVAL];
    if (interval == D3DPRESENT_INTERVAL_DEFAULT) {
        interval = D3DPRESENT_INTERVAL_ONE;
    }
    if (interval & D3DPRESENT_INTERVAL_ONE) {
        address |= 1;
    }
    if (interval & D3DPRESENT_INTERVAL_TWO) {
        address |= 2;
    }
    if (interval & D3DPRESENT_INTERVAL_THREE) {
        address |= 3;
    }
    if (interval & D3DPRESENT_INTERVAL_IMMEDIATE) {
        address |= FLIP_IMMEDIATE;
    }
    return address << SOFTWARE_ARGUMENT_SHIFT | SOFTWARE_METHOD_FLIP;
}

// with three buffers, buffers[1] first swaps memory with buffers[2], so the
// copy draws off screen. D3DSWAP_FINISH then queues the flip to buffers[1].
// with two, the flip to buffers[1] enters the queue before the copy draws into
// that buffer
void __stdcall swap_by_filter_copy(D3DDevice *device, unsigned int flags)
{
    SavedDrawState saved;
    if (flags & (D3DSWAP_COPY | D3DSWAP_BYPASSCOPY)) {
        if (device->buffer_count == 3) {
            D3DSurface *shown = device->buffers[1];
            D3DSurface *spare = device->buffers[2];
            unsigned int data = spare->Data;
            unsigned int lock = spare->Lock;
            spare->Data = shown->Data;
            spare->Lock = shown->Lock;
            shown->Data = data;
            shown->Lock = lock;
        }
        own_targets_save(device);
        own_targets_set(device);
        if (flags & D3DSWAP_COPY) {
            own_states_save(&saved);
            own_states_set();
        }
        PushWord *put = push_begin(device);
        // @hack spelling: both branches write NV097_FLIP_INCREMENT_WRITE, an
        // empty NV097_NO_OPERATION and NV097_FLIP_STALL at fixed offsets. each
        // advances put once for the whole sequence
        if (device->buffer_count < 3) {
            if (D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] !=
                D3DPRESENT_INTERVAL_IMMEDIATE) {
                put =
                    command_write(put, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
            }
            command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1),
                          flip_method_value(device->buffers[1]->Data));
            command_write(put + 2, PUSH_COMMAND(NV097_FLIP_INCREMENT_WRITE, 1),
                          0);
            command_write(put + 4, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
            command_write(put + 6, PUSH_COMMAND(NV097_FLIP_STALL, 1), 0);
            put += 8;
        } else {
            command_write(put, PUSH_COMMAND(NV097_FLIP_INCREMENT_WRITE, 1), 0);
            command_write(put + 2, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
            command_write(put + 4, PUSH_COMMAND(NV097_FLIP_STALL, 1), 0);
            put += 6;
        }
        device->put = put;
    }
    if (flags & D3DSWAP_COPY) {
        own_triangle_draw(device);
        own_states_restore(&saved);
    }
    if (flags & D3DSWAP_FINISH) {
        own_targets_restore(device);
        if (device->buffer_count == 3) {
            PushWord *put = push_begin(device);
            put = command_write(put, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
            put = command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1),
                                flip_method_value(device->buffers[1]->Data));
            device->put = put;
        }
    }
}

void swap_rotate_buffers(D3DDevice *device)
{
    // move the memory and last-use value of each buffer to the next, wrapping
    // the last to buffers[0]. with two or three buffers, buffers[1] now shows
    // what buffers[0] drew
    unsigned int i = device->buffer_count - 1;
    D3DSurface *to = device->buffers[i];
    unsigned int data = to->Data;
    unsigned int lock = to->Lock;
    do {
        D3DSurface *from = device->buffers[i - 1];
        to->Data = from->Data;
        to->Lock = from->Lock;
        to = from;
    } while (--i);
    to->Data = data;
    to->Lock = lock;
    PushWord *put = push_begin(device);
    // @hack spelling: read buffers[1]->Data before the wait command even
    // though only the following command uses it
    unsigned int shown = device->buffers[1]->Data;
    put = command_write(put, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
    put = command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1),
                        flip_method_value(shown));
    put = command_write(put, PUSH_COMMAND(NV097_FLIP_INCREMENT_WRITE, 1), 0);
    put = command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1), 0);
    if (device->render_target != device->buffers[0] &&
        D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] !=
            D3DPRESENT_INTERVAL_IMMEDIATE) {
        device->flags |= DEVICE_FLIP_STALL_OWED;
    } else {
        put = command_write(put, PUSH_COMMAND(NV097_FLIP_STALL, 1), 0);
    }
    // @bug logic: the chip is given buffers[0]'s memory to draw to even while
    // another surface is the render target. until D3DDevice_SetRenderTarget
    // is called again, what is drawn to that target lands in buffers[0]
    put = command_write(put, PUSH_COMMAND(NV097_SET_SURFACE_COLOR_OFFSET, 1),
                        device->buffers[0]->Data);
    device->put = put;
}

void __stdcall display_mode_apply(D3DDevice *device)
{
    Gpu *gpu = &device->gpu;
    unsigned int mode = gpu->av_mode;
    unsigned int format = gpu->format;
    unsigned int pitch = gpu->pitch;
    unsigned char *registers = gpu->registers;
    device_wait_all();
    if (gpu->mode_flags & AV_FLAGS_FIELD) {
        pitch >>= 1;
    }
    unsigned int frame_buffer = device->buffers[1]->Data;
    // for these three AV modes, if AV_QUERY_ENCODER_TYPE returns 2 and the
    // requested format is 16-bit, set the mode with D3DFMT_LIN_X8R8G8B8 first
    // and then with the requested format
    // @hack spelling: sixteen_bits and one_of_three_modes hold the two tests
    // before the code uses either. a single condition could contain both
    int sixteen_bits = format == D3DFMT_LIN_R5G6B5 ||
                       format == D3DFMT_LIN_A1R5G5B5 ||
                       format == D3DFMT_LIN_X1R5G5B5;
    int one_of_three_modes =
        mode == 0x88070701 || mode == 0x88080801 || mode == 0x88110f01;
    if (sixteen_bits && one_of_three_modes) {
        unsigned long encoder;
        AvSendTVEncoderOption(0, AV_QUERY_ENCODER_TYPE, 0, &encoder);
        if (encoder == 2) {
            display_mode_set_in_steps(registers, mode, D3DFMT_LIN_X8R8G8B8,
                                      pitch, frame_buffer);
        }
    }
    display_mode_set_in_steps(registers, mode, format, pitch, frame_buffer);
    if (gpu->mode_flags & AV_FLAGS_FIELD) {
        AvSendTVEncoderOption(gpu->registers, AV_OPTION_FLICKER_FILTER, 0, 0);
    }
    unsigned long field;
    AvSendTVEncoderOption(gpu->registers, AV_OPTION_GUESS_FIELD, 0, &field);
    if (!((gpu->vblank_count ^ field) & 1)) {
        gpu->vblank_count++;
    }
    flicker_filter_sent = 0;
    soft_display_filter_sent = 0;
    gpu_mode_register_set(gpu);
    // the picture D3DDevice_PersistDisplay kept across a reboot is let go
    void *saved = AvGetSavedDataAddress();
    if (saved) {
        unsigned long size = MmQueryAllocationSize(saved);
        MmPersistContiguousMemory(saved, size, FALSE);
        MmFreeContiguousMemory(saved);
        AvSetSavedDataAddress(0);
    }
    AvSendTVEncoderOption(registers, AV_OPTION_BLANK_SCREEN, 0, 0);
    gpu->mode_pending = 0;
}

void swap_finish(D3DDevice *device)
{
    surface_stamp(device, device->buffers[1]);
    device->swap_fences[device->gpu.channel_memory.swap_count & 1] =
        fence_insert(0);
    if (device->gpu.mode_pending) {
        display_mode_apply(device);
    }
}

unsigned int D3DDevice_Swap(unsigned int flags)
{
    D3DDevice *device = D3D__pDevice;
    if (device->movie_command || device->movie_state) {
        movie_interval_override();
    }
    if (flags == D3DSWAP_DEFAULT) {
        flags = D3DSWAP_COPY | D3DSWAP_FINISH;
    }
    if (device->flags & DEVICE_SWAP_BY_COPY) {
        if (flags & (D3DSWAP_COPY | D3DSWAP_BYPASSCOPY)) {
            swap_begin(device);
        }
        swap_by_filter_copy(device, flags);
        if (flags & D3DSWAP_FINISH) {
            swap_finish(device);
        }
    } else if (flags & D3DSWAP_FINISH) {
        swap_begin(device);
        swap_rotate_buffers(device);
        swap_finish(device);
    }
    if (flags & D3DSWAP_FINISH) {
        D3D__DirtyFlags |= DIRTY_LIGHTING | DIRTY_LIGHT_SLOTS;
        if (device->movie_command || device->movie_state) {
            movie_capture_service();
        }
    }
    return device->gpu.channel_memory.swap_count;
}

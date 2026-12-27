// push buffer space, fences and waits. kick-off tells the GPU how far the CPU
// has written

#include <d3d8.h>
#include <d3d8types.h>
#include <stddef.h>
#include <xboxkrnl.h>
#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

// a fence's first command gives the pattern object its colour 0, which the chip
// keeps in this register. nothing else sets that colour, so the register has
// the word of the last fence the chip read
#define FENCE_REGISTER 0x400b10
// a fence's word: the low bits of the device's wraps and of the time, and the
// fence's address from its bit 2
#define FENCE_WORD_WRAPS 0x3
#define FENCE_WORD_TIME_SHIFT 2
#define FENCE_WORD_TIME 0x7c
#define FENCE_WORD_ADDRESS_SHIFT 5
#define FENCE_WORD_ADDRESS 0x7fffffc // after the shift

#define RECENT_INDEX(time) ((time) / TIME_PER_FENCE % RECENT_FENCES)

// not 0 to have push_kick_off feed the chip just once more. nothing sets it
unsigned int stop_feeding;

// the put and get of the ChannelControl of a device that is no longer fed
unsigned int idle_put_get[2];

#define NV044_SET_MONOCHROME_COLOR0 0x310
#define NV097_BACK_END_WRITE_SEMAPHORE_RELEASE 0x1d70
#define NV097_SET_COLOR_CLEAR_VALUE 0x1d90

// a fence's place in the push buffer, for the chip and for the waits below. the
// arm64 build has neither. its own time_wait goes by the fence's time alone
#ifdef NGB_ARM64
#define FENCE_PLACE(put) 0U
#else
#define FENCE_PLACE(put) (unsigned int)put
#endif

unsigned int __stdcall fence_insert(unsigned int flags)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    unsigned int time = device->time;
    // the fence's word, the time for the chip to store at done, and two place
    // holders, which time_wait can write over
    put[0] = PUSH_COMMAND(PATTERN_SUBCHANNEL | NV044_SET_MONOCHROME_COLOR0, 1);
    put[1] = (FENCE_PLACE(put) << FENCE_WORD_ADDRESS_SHIFT) |
             ((time << FENCE_WORD_TIME_SHIFT) & FENCE_WORD_TIME) |
             (device->wraps & FENCE_WORD_WRAPS);
    put[2] = PUSH_COMMAND(NV097_BACK_END_WRITE_SEMAPHORE_RELEASE, 1);
    put[3] = time;
    put[4] = PUSH_COMMAND(NV097_SET_COLOR_CLEAR_VALUE, 1);
    put[5] = 0;
    put[6] = PUSH_COMMAND(NV097_SET_COLOR_CLEAR_VALUE, 1);
    put[7] = 0;
    device->put = put + 8;
    unsigned int index = RECENT_INDEX(time);
    device->recent[index].time = time;
    device->recent[index].at = FENCE_PLACE(put);
    if (flags & FENCE_RING) {
        unsigned int last = (device->fence_last + 1) & device->fence_mask;
        device->fence_last = last;
        device->fences[last].time = time;
        device->fences[last].at = FENCE_PLACE(put);
    }
    device->run_bytes_since_fence = 0;
    device->time += TIME_PER_FENCE;
    if (!(flags & FENCE_NO_KICK)) {
        push_kick_off(device);
    }
    return time;
}

#ifndef NGB_ARM64
// rank addresses in write order across a wrap. addresses above put come first,
// then addresses below put. put ranks last when the GPU catches up. a fence at
// put also ranks last even though it belongs to the previous lap
static inline unsigned int written_order(D3DDevice *device,
                                         unsigned int address)
{
    if (address <= (unsigned int)device->put) {
        address += device->bytes_before_wrap;
    }
    return address;
}

// return the bytes from get to fence, or 0 once the chip has passed it
// @hack link: inline lets time_wait expand the first use. without the keyword,
// that use becomes a call too
inline unsigned int __stdcall fence_distance(D3DDevice *device, Fence *fence,
                                             PushWord *get)
{
    unsigned int from = written_order(device, (unsigned int)get);
    unsigned int to = written_order(device, fence->at);
    int distance = to - from;
    if (distance < 0) {
        return 0;
    }
    return distance;
}

#define IN_RING 0xffffffff // sentinel for a fence in the ring

// find the fence for time or the next surviving fence. a newer fence at an
// earlier address means writes wrapped back to the candidate. the GPU has
// already passed it, so return null
Fence *fence_find(unsigned int time)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int now = device->time;
    unsigned int age = now - time;
    // @hack spelling: index keeps the fence's place for a test after the
    // search, instead of each path returning its own fence
    unsigned int index;
    unsigned int i;
    if (age <= RECENT_FENCES * TIME_PER_FENCE) {
        index = RECENT_INDEX(time);
    } else {
        i = device->fence_last;
        if (now - device->fences[i].time > age) {
            index = RECENT_INDEX(now);
        } else {
            index = IN_RING;
            unsigned int mask = device->fence_mask;
            do {
                i = (i + 1) & mask;
            } while (now - device->fences[i].time > age);
        }
    }
    if (index != IN_RING) {
        Fence *fence = &device->recent[index];
        unsigned int at = written_order(device, fence->at);
        unsigned int end = RECENT_INDEX(now);
        for (i = (index + 1) % RECENT_FENCES; i != end;
             i = (i + 1) % RECENT_FENCES) {
            unsigned int later = written_order(device, device->recent[i].at);
            if (later < at) {
                return 0;
            }
        }
        return fence;
    } else {
        Fence *fence = &device->fences[i];
        unsigned int at = written_order(device, fence->at);
        unsigned int mask = device->fence_mask;
        unsigned int end = (device->fence_last + 1) & mask;
        for (i = (i + 1) & mask; i != end; i = (i + 1) & mask) {
            unsigned int later = written_order(device, device->fences[i].at);
            if (later < at) {
                return 0;
            }
        }
        return fence;
    }
}

// update device->get and get_wraps with the GPU read address and the wrap count
// when that address was written. outside the push buffer use the last completed
// fence unless the saved position already passed it. return device->get
PushWord *push_get_update(D3DDevice *device)
{
    PushWord *get = (PushWord *)(device->channel->get | PHYSICAL_MAP);
    if (get >= device->base && get < device->end) {
        device->get_wraps = device->wraps - (device->put < get);
        device->get = get;
    } else {
        unsigned int wraps = device->wraps;
        unsigned int word = register_read(device->registers, FENCE_REGISTER);
        unsigned int behind = (wraps - word) & FENCE_WORD_WRAPS;
        unsigned int known = wraps - device->get_wraps;
        get = (PushWord *)(((word >> FENCE_WORD_ADDRESS_SHIFT) &
                            FENCE_WORD_ADDRESS) |
                           PHYSICAL_MAP);
        if (known < behind || (known == behind && device->get > get)) {
            return device->get;
        }
        device->get_wraps = wraps - behind;
        device->get = get;
    }
    return get;
}

// return where the chip reads. while it reads outside the push buffer, return
// the first fence it hasn't passed, or put if there is none. if writing has
// come round to that fence, return the word after put, the oldest there. with
// settle, push_get first waits until the chip has passed the last fence it read
// @hack type: settle is an int, instead of a bool
PushWord *push_get(D3DDevice *device, int settle)
{
    if (settle) {
        unsigned int word, done;
        do {
            word = register_read(device->registers, FENCE_REGISTER);
            done = *device->done;
        } while (((done << FENCE_WORD_TIME_SHIFT) ^ word) & FENCE_WORD_TIME);
    }
    PushWord *get = (PushWord *)(device->channel->get | PHYSICAL_MAP);
    if (get >= device->base && get < device->end) {
        return get;
    }
    unsigned int done = *device->done;
    if (done + TIME_PER_FENCE == device->time) {
        return device->put;
    }
    Fence *fence = fence_find(done + TIME_PER_FENCE);
    if (fence) {
        return (PushWord *)fence->at;
    }
    return device->put + 1;
}

static inline void wait_callback_call(D3DDevice *device, unsigned int time,
                                      unsigned int flags)
{
    // @asm opcode: emms, which frees the x87 registers for the callback
    // clang-format off
    __asm {
        emms
    }
    // clang-format on
    device->wait_callback_time = time;
    device->wait_callback(flags);
}

// sleep until the fence interrupt if at least SLEEP_DISTANCE bytes remain. spin
// on done if the GPU is closer or comes within SPIN_DISTANCE before the thread
// sleeps
#define SLEEP_DISTANCE 0x2400
#define SPIN_DISTANCE 0x2000

void __stdcall time_wait(unsigned int time, unsigned int flags)
{
    D3DDevice *device = D3D__pDevice;
    if (!time_is_pending(device, time)) {
        return;
    }
    if (time == device->time) {
        fence_insert(0);
    }
    Fence *fence = fence_find(time);
    if (!fence) {
        return;
    }
    bool spin = true;
    if (fence_distance(device, fence, push_get(device, 0)) >= SLEEP_DISTANCE) {
        spin = false;
        if (device->wait_callback) {
            wait_callback_call(device, time, flags);
            if (fence_distance(device, fence, push_get(device, 0)) <
                SPIN_DISTANCE) {
                spin = true;
            }
        }
        if (!spin) {
            // the fence's place holders have the chip interrupt. unless the
            // wait is for room, the chip waits until it is idle first
            PushWord *at = (PushWord *)fence->at;
            device->gpu.fence_event.Header.SignalState = 0;
            if (!(flags & TIME_WAIT_SPACE)) {
                command_write(at + 4, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
            }
            command_write(at + 6, PUSH_COMMAND(NV097_NO_OPERATION, 1),
                          SOFTWARE_METHOD_FENCE);
            write_combine_flush();
            if (fence_distance(device, fence, push_get(device, 1)) <
                SPIN_DISTANCE) {
                at[4] = PUSH_COMMAND(NV097_NO_OPERATION, 1);
                at[5] = 0;
                at[6] = PUSH_COMMAND(NV097_NO_OPERATION, 1);
                at[7] = 0;
                write_combine_flush();
                // the fence found can be newer than time's own
                time = fence->time;
                spin = true;
            } else {
                while (KeWaitForSingleObject(&device->gpu.fence_event,
                                             UserRequest, UserMode, FALSE, 0))
                    ;
            }
        }
    }
    if (spin) {
        if (device->wait_callback) {
            wait_callback_call(device, time, flags | TIME_WAIT_SPINS);
        }
        while (time_is_pending(device, time))
            ;
    }
}

// the room takes the rest of the buffer if this many bytes or less are left
#define PUSH_NEAR_END 0x4000

PushWord *__stdcall push_make_space(unsigned int needed, unsigned int wanted)
{
    D3DDevice *device = D3D__pDevice;
    if (device->flags & DEVICE_RECORDING) {
        PushBufferRecording *recording = device->recording;
        device->recorded_bytes +=
            (char *)device->put - (char *)recording->start;
        device->put = recording->start;
        return device->put;
    }
    PushWord *put = device->put;
    PushWord *end = (PushWord *)((char *)put + wanted);
    unsigned int done = *device->done;
    PushWord *get = push_get_update(device);
    if ((PushWord *)((char *)end + PUSH_NEAR_END) >= device->end) {
        if ((PushWord *)((char *)put + needed) > device->end) {
            device->wraps++;
            device->bytes_before_wrap =
                (char *)device->put - (char *)device->base;
            *device->put =
                ((unsigned int)device->base & PHYSICAL_MASK) + PUSH_JUMP;
            // a GPU read beyond put still has to wrap to the start. treat that
            // case and a read at the start as overlaps with the requested space
            if (get > device->put) {
                get = device->base + 1;
            }
            put = device->base;
            if (get == put) {
                get = put + 1;
            }
            end = (PushWord *)((char *)put + wanted);
            device->put = put;
        } else {
            end = device->end;
        }
    }
    if (put < get && get <= end) {
        PushWord *half_way = (PushWord *)((char *)put + push_buffer_size / 2);
        // the walk goes back from the newest fence of the ring. it stops at one
        // that the chip has passed, or that is within half the buffer of put.
        // the wait is for the fence after that one
        unsigned int i = device->fence_last;
        unsigned int time;
        PushWord *at;
        do {
            time = device->fences[i].time;
            i = (i - 1) & device->fence_mask;
            at = (PushWord *)device->fences[i].at;
            if (at < put) {
                at = (PushWord *)((char *)at + device->bytes_before_wrap);
            }
        } while (at > half_way && i != device->fence_last &&
                 device->fences[i].time > done);
        time_wait(time, TIME_WAIT_SPACE);
    }
    device->limit = (PushWord *)((char *)end - PUSH_MARGIN);
    if (device->flags & DEVICE_FENCE_HELD) {
        device->flags |= DEVICE_FENCE_OWED;
    } else {
        fence_insert(FENCE_RING | FENCE_NO_KICK);
    }
    push_kick_off(device);
    return device->put;
}

PushWord *push_make_usual_space()
{
    return push_make_usual_space_inline();
}

void push_kick_off(D3DDevice *device)
{
    PushWord *put = (device->flags & DEVICE_RECORDING) ? device->recording_put
                                                       : device->put;
    if (!(device->flags & DEVICE_NOT_FED)) {
        write_combine_flush();
        device->channel->put = (unsigned int)put & PHYSICAL_MASK;
        if (stop_feeding) {
            while (gpu_is_busy())
                ;
            device->flags |= DEVICE_NOT_FED;
        }
    } else {
        unsigned int physical = (unsigned int)device->put & PHYSICAL_MASK;
        device->channel = (ChannelControl *)((char *)idle_put_get -
                                             offsetof(ChannelControl, put));
        device->channel->put = physical;
        device->channel->get = physical;
        *device->done = device->time - TIME_PER_FENCE;
        device->gpu.flip_count = device->gpu.channel_memory.swap_count;
    }
}

void push_kick_off_until_idle(D3DDevice *device)
{
    PushWord *put = (device->flags & DEVICE_RECORDING) ? device->recording_put
                                                       : device->put;
    if (!(device->flags & DEVICE_NOT_FED)) {
        write_combine_flush();
        device->channel->put = (unsigned int)put & PHYSICAL_MASK;
        while (gpu_is_busy())
            ;
    }
}

void D3DResource_BlockUntilNotBusy(D3DResource *resource)
{
    D3DDevice *device = D3D__pDevice;
    if (!device) {
        return;
    }
    D3DResource *parent = resource_parent(resource);
    if (parent) {
        if (resource_is_held(resource)) {
            time_wait(device->time, TIME_WAIT_ALL);
            return;
        }
        resource = parent;
    }
    // @hack spelling: Lock is read before resource_is_held tests the
    // references, although the read can follow that test
    unsigned int lock = resource->Lock;
    if (resource_is_held(resource)) {
        time_wait(device->time, TIME_WAIT_ALL);
        return;
    }
    if (lock) {
        time_wait(lock, TIME_WAIT_RESOURCE);
    }
}
#endif

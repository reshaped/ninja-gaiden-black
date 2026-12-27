// playback of recorded push buffers and a table of GPU methods that take
// addresses

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/send.h"
#include "d3d8/push/run/text.inc"
#include "d3d8/push/run/values.inc"

struct AddressMethod {
    unsigned int method;
    const char *sender;
};

// @hack link: copy_begin is a helper private to this source. push_begin_words
// covers the same job
static inline PushWord *copy_begin(unsigned int count)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = device->put;
    if (put + count <
        device->limit + (PUSH_MARGIN - sizeof(PushWord)) / sizeof(PushWord)) {
        return put;
    }
    unsigned int wanted = push_buffer_kick_off_size;
    unsigned int needed = push_buffer_kick_off_size / 2;
    unsigned int bytes = count * sizeof(PushWord) + PUSH_MARGIN;
    if (bytes > needed) {
        needed = bytes;
    }
    if (bytes > wanted) {
        wanted = bytes;
    }
    return push_make_space(needed, wanted);
}

// pair address-taking methods with the calls that send them. the semaphore
// method has a null name. the table goes unused
AddressMethod address_methods[30] = {
    {ADDRESS_METHODS_0_METHOD, ADDRESS_METHODS_0_SENDER_TEXT},
    {ADDRESS_METHODS_1_METHOD, ADDRESS_METHODS_0_SENDER_TEXT},
    {ADDRESS_METHODS_2_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_3_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_4_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_5_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_6_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_7_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_8_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_9_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_10_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_11_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_12_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_13_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_14_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_15_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_16_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_17_METHOD, ADDRESS_METHODS_2_SENDER_TEXT},
    {ADDRESS_METHODS_18_METHOD, ADDRESS_METHODS_18_SENDER_TEXT},
    {ADDRESS_METHODS_19_METHOD, ADDRESS_METHODS_18_SENDER_TEXT},
    {ADDRESS_METHODS_20_METHOD, ADDRESS_METHODS_18_SENDER_TEXT},
    {ADDRESS_METHODS_21_METHOD, ADDRESS_METHODS_18_SENDER_TEXT},
    {ADDRESS_METHODS_22_METHOD, ADDRESS_METHODS_22_SENDER_TEXT},
    {ADDRESS_METHODS_23_METHOD, ADDRESS_METHODS_22_SENDER_TEXT},
    {ADDRESS_METHODS_24_METHOD, ADDRESS_METHODS_22_SENDER_TEXT},
    {ADDRESS_METHODS_25_METHOD, ADDRESS_METHODS_22_SENDER_TEXT},
    {ADDRESS_METHODS_26_METHOD, 0},
    {ADDRESS_METHODS_27_METHOD, ADDRESS_METHODS_27_SENDER_TEXT},
    {ADDRESS_METHODS_28_METHOD, ADDRESS_METHODS_28_SENDER_TEXT},
    {ADDRESS_METHODS_29_METHOD, ADDRESS_METHODS_28_SENDER_TEXT},
};

float unread_3d4ac8 = UNREAD_FLOAT_0_INITIAL;

float unread_3d4acc = UNREAD_FLOAT_1_INITIAL;

float unread_3d4ad4 = UNREAD_FLOAT_2_INITIAL;

#define FIXUP_END 0xffffffff // in place of a fixup's size

void push_buffer_runs_finish(PushBufferRun *run)
{
    PushBufferRun *next;
    do {
        unsigned int back = run->back;
        *run->end = (back & PHYSICAL_MASK) + PUSH_JUMP;
        if (back & RUN_FIXUPS) {
            unsigned int *fixup = run->fixups;
            char *base = run->base;
            while (fixup[0] != FIXUP_END) {
                unsigned int size = fixup[0];
                unsigned int offset = fixup[1];
                fixup += 2;
                memcpy(base + offset, fixup, size);
                fixup = (unsigned int *)((char *)fixup + size);
            }
        }
        next = run->next;
        run->next = RUN_FINISHED;
        if (back & RUN_OWN) {
            run->back = back & ~RUN_IN_USE;
        }
        run = next;
        // @hack spelling: one comparison of next + 1 combines the tests next &&
        // next != RUN_FINISHED
    } while ((unsigned int)next + 1 > 1);
}

void __stdcall D3DDevice_RunPushBuffer(D3DPushBuffer *buffer, D3DFixup *fixup)
{
    D3DDevice *device = D3D__pDevice;
    stream_draw_prepare(device, 0);
    if (!(buffer->Common & D3DPUSHBUFFER_RUN_USING_CPU_COPY)) {
        unsigned int flags = 0;
        // the last word takes the jump back
        unsigned int size = buffer->Size - sizeof(PushWord);
        unsigned int *fixups = 0;
        char *data = (char *)buffer->Data;
        PushWord *end = (PushWord *)(data + size);
        if (fixup) {
            fixups = (unsigned int *)(fixup->Data + fixup->Run);
            flags = RUN_FIXUPS;
        }
        // @hack spelling: each branch calls push_begin, instead of one call
        // before the branches
        if (!(device->flags & DEVICE_RECORDING)) {
            PushWord *put = push_begin(device);
            if (!time_is_pending(device, buffer->Lock)) {
                *put++ = ((unsigned int)data & PHYSICAL_MASK) + PUSH_JUMP;
                PushBufferRun run;
                run.back = ((unsigned int)put & PHYSICAL_MASK) | flags;
                run.next = 0;
                run.end = end;
                run.fixups = fixups;
                run.base = data;
                push_buffer_runs_finish(&run);
                buffer->serial = device->run_serial;
            } else {
                // the last word can still hold a return jump from a previous
                // run. join the pending chain only if this buffer has not run
                // since that chain began. otherwise start a new chain. the
                // command before the first jump tells the driver to finish the
                // chain
                PushWord *start = put;
                put[0] = PUSH_COMMAND(NV097_NO_OPERATION, 1);
                put[1] = 0;
                put[2] = ((unsigned int)data & PHYSICAL_MASK) + PUSH_JUMP;
                put += 3;
                unsigned int index = device->run_next % DEVICE_RUNS;
                PushBufferRun *own = &device->runs[index];
                volatile PushBufferRun *run; // it can lie in the push buffer
                unsigned int finish;
                if (!(own->back & RUN_IN_USE)) {
                    run = own;
                    flags |= ((unsigned int)put & PHYSICAL_MASK) | RUN_OWN |
                             RUN_IN_USE;
                    finish = (index << SOFTWARE_ARGUMENT_SHIFT) |
                             SOFTWARE_METHOD_OWN_RUN_CHAIN;
                    device->run_next = index + 1;
                } else {
                    run = (volatile PushBufferRun *)put;
                    put = (PushWord *)(run + 1);
                    flags |= (unsigned int)put & PHYSICAL_MASK;
                    finish = ((unsigned int)run << SOFTWARE_ARGUMENT_SHIFT) |
                             SOFTWARE_METHOD_RUN_CHAIN;
                }
                run->back = flags;
                run->next = 0;
                run->end = end;
                run->fixups = fixups;
                run->base = data;
                // @hack spelling: the unsigned test runs_waiting <= 0 means
                // runs_waiting == 0
                if ((unsigned long)device->runs_waiting <= 0 ||
                    buffer->serial == device->run_serial ||
                    InterlockedCompareExchange((long *)&device->run_last->next,
                                               (long)run, 0) != 0) {
                    InterlockedIncrement(&device->runs_waiting);
                    device->run_serial++;
                    start[1] = finish;
                }
                buffer->serial = device->run_serial;
                device->run_last = (PushBufferRun *)run;
            }
            device->put = put;
            device->run_bytes_since_fence += size;
            if (device->run_bytes_since_fence > push_buffer_kick_off_size) {
                fence_insert(0);
            }
        } else {
            PushWord *put = push_begin(device);
            volatile PushBufferRun *run = (volatile PushBufferRun *)(put + 3);
            put[0] = PUSH_COMMAND(NV097_NO_OPERATION, 1);
            put[1] = ((unsigned int)run << SOFTWARE_ARGUMENT_SHIFT) |
                     SOFTWARE_METHOD_RECORDED_RUN;
            put[2] = ((unsigned int)data & PHYSICAL_MASK) + PUSH_JUMP;
            PushWord *after = (PushWord *)(run + 1);
            run->back = ((unsigned int)after & PHYSICAL_MASK) | flags;
            run->next = 0;
            run->end = end;
            run->fixups = fixups;
            run->base = data;
            device->put = after;
        }
        buffer->Lock = device->time;
        if (fixup) {
            fixup->Lock = device->time;
        }
    } else {
        unsigned int count =
            (buffer->Size - sizeof(PushWord)) / sizeof(PushWord);
        PushWord *put = copy_begin(count);
        words_copy_streaming((void *)put, (const void *)buffer->Data, count);
        device->put = put + count;
    }
}

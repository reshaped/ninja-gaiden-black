// the CPU writes commands into a ring that the GPU consumes. when the GPU
// reaches a fence it stores the device time. device.h declares the writers that
// need a device
#ifndef D3D8_PUSH_BUFFER_H
#define D3D8_PUSH_BUFFER_H
#include <d3d8types.h>

struct D3DDevice;

// a word of the push buffer, volatile since the chip reads the buffer as the
// program writes it
typedef volatile unsigned int PushWord;

// the bytes kept free past the device's limit, for a command begun before it
#define PUSH_MARGIN 0x204

// a command word: count values follow for the chip's method
#define PUSH_COUNT_SHIFT 18
#define PUSH_COMMAND(method, count) ((count) << PUSH_COUNT_SHIFT | (method))
// extract the count and the method (including subchannel bits)
#define PUSH_COUNT(command) ((command) >> PUSH_COUNT_SHIFT)
#define PUSH_METHOD(command) ((command) & 0xffff)

// bits 13 to 15 select a 2D subchannel. subchannel 0 is for 3D
#define MEMORY_COPY_SUBCHANNEL (1 << 13)
#define BLIT_SUBCHANNEL (2 << 13)
#define SURFACES_SUBCHANNEL (3 << 13)
#define PATTERN_SUBCHANNEL (5 << 13)
// the method that gives a subchannel its object, by handle
#define SET_OBJECT 0

// add to a physical address to encode a GPU jump to that address
#define PUSH_JUMP 1

// the 3D object's methods
#define NV097_NO_OPERATION 0x100
#define NV097_WAIT_FOR_IDLE 0x110
#define NV097_FLIP_STALL 0x130
#define NV097_SET_SURFACE_FORMAT 0x208
#define NV097_SET_SURFACE_COLOR_OFFSET 0x210
#define NV097_SET_COMBINER_ALPHA_ICW 0x260
#define NV097_SET_COMBINER_SPECULAR_FOG_CW0 0x288
#define NV097_SET_CONTROL0 0x290
#define NV097_SET_DEPTH_TEST_ENABLE 0x30c
#define NV097_SET_STENCIL_TEST_ENABLE 0x32c
#define NV097_SET_LINE_WIDTH 0x380
#define NV097_SET_CLIP_MIN 0x394
#define NV097_SET_SPECULAR_ENABLE 0x3b8
#define NV097_SET_EYE_POSITION 0xa50
// two sets of eight combiner constant colours
#define NV097_SET_COMBINER_FACTOR0 0xa60
#define NV097_SET_COMBINER_FACTOR1 0xa80
#define NV097_SET_TRANSFORM_CONSTANT 0xb80
#define NV097_BREAK_VERTEX_BUFFER_CACHE 0x1710
#define NV097_CLEAR_REPORT_VALUE 0x17c8 // 1 zeroes the count of pixels
#define NV097_SET_ZPASS_PIXEL_COUNT_ENABLE 0x17cc
// begins a D3DPRIMITIVETYPE, or ends it with NV097_SET_BEGIN_END_OP_END
#define NV097_SET_BEGIN_END 0x17fc
#define NV097_SET_BEGIN_END_OP_END 0
// four bytes for input zero. consecutive input methods are four bytes apart
#define NV097_SET_VERTEX_DATA4UB 0x1940
#define NV097_SET_TEXTURE_SET_BUMP_ENV_MAT 0x1b28
#define NV097_SET_ANTI_ALIASING_CONTROL 0x1d7c
#define NV097_SET_OCCLUDE_ZSTENCIL_EN 0x1d84
#define NV097_SET_ZSTENCIL_CLEAR_VALUE 0x1d8c
#define NV097_SET_SPECULAR_FOG_FACTOR 0x1e20
#define NV097_SET_COMBINER_COLOR_OCW 0x1e40
#define NV097_SET_SHADER_OTHER_STAGE_INPUT 0x1e78
#define NV097_SET_TRANSFORM_EXECUTION_MODE 0x1e94
#define NV097_SET_TRANSFORM_PROGRAM_LOAD 0x1e9c
#define NV097_SET_TRANSFORM_PROGRAM_START 0x1ea0
#define NV097_SET_TRANSFORM_CONSTANT_LOAD 0x1ea4

// NV097_SET_SHADER_OTHER_STAGE_INPUT's value without a pixel shader
#define STAGE_INPUTS_DEFAULT 0x210000

// byte stride between texture methods on consecutive stages
#define TEXTURE_STAGE_STRIDE 0x40

// NV097_SET_LINE_WIDTH takes eighths of a pixel, LINE_WIDTH_MAX at most
#define LINE_WIDTH_SCALE 8.0F
#define LINE_WIDTH_MAX 0x1ff

// a value of NV097_NO_OPERATION other than 0 has the driver run a method as the
// chip reaches it. the method is in the low five bits, and its argument is from
// SOFTWARE_ARGUMENT_SHIFT up
#define SOFTWARE_ARGUMENT_SHIFT 5
// clear the low four bits to recover the picture address. FLIP_BLANKS counts
// vertical blanks since the previous flip. if the target blank has passed, flip
// at the next blank or immediately with FLIP_IMMEDIATE
#define SOFTWARE_METHOD_FLIP 1
#define FLIP_BLANKS 0x7
#define FLIP_IMMEDIATE 0x8
#define SOFTWARE_METHOD_FENCE 5 // set the gpu's fence_event
#define SOFTWARE_METHOD_DXT1_NOISE 8 // the argument turns the noise on
// these take two values, sent first with NV097_SET_ZSTENCIL_CLEAR_VALUE
#define SOFTWARE_METHOD_CALLBACK 7 // a function and its context
#define SOFTWARE_METHOD_REGISTER_WRITE 9 // a register's offset, its value
// finish one chain and decrement runs_waiting. SOFTWARE_METHOD_RUN_CHAIN takes
// the physical address of the first run. SOFTWARE_METHOD_OWN_RUN_CHAIN takes
// its index in device->runs
#define SOFTWARE_METHOD_RUN_CHAIN 12
#define SOFTWARE_METHOD_OWN_RUN_CHAIN 13
// finish a run that a recording holds, at the argument's physical address
#define SOFTWARE_METHOD_RECORDED_RUN 14
// neither method is sent here. the driver treats 6 as a callback and ignores 11
#define SOFTWARE_METHOD_6 6
#define SOFTWARE_METHOD_11 11

#define TIME_PER_FENCE 2 // what each fence adds to the device's time

typedef struct Fence {
    unsigned int time;
    unsigned int at; // the address of its first command
} Fence;

#define RECENT_FENCES 64 // how many of the last fences the device keeps

// the channel's control registers. put is how far the program has written, and
// get how far the chip has read, each a physical address
typedef struct ChannelControl {
    unsigned char unk_0[64];
    volatile unsigned int put;
    volatile unsigned int get;
} ChannelControl;

// the D3DPushBuffer recorded into while the device's DEVICE_RECORDING is set
typedef struct PushBufferRecording {
    unsigned int Common;
    PushWord *start; // where recording started
} PushBufferRecording;

// a run of a recorded push buffer. the chip jumps into the buffer, whose last
// word jumps back. finishing the run writes that jump, and copies the fixups
// into the buffer. while the chip may still be reading the buffer for an
// earlier run, the new run waits in a chain. the driver finishes the whole
// chain as the chip reaches the chain's first run
typedef struct PushBufferRun {
    // the chip's physical return address, with RUN_ flags in its top 4 bits
    unsigned int back;
    // next run in this chain, null at the pending tail or RUN_FINISHED after
    // completion
    struct PushBufferRun *next;
    PushWord *end; // the buffer's last word
    unsigned int *fixups; // D3DFixup's blocks, or null
    char *base; // the buffer's data, which the fixups' offsets count from
} PushBufferRun;

// if all device-owned runs are busy, allocate the run in the push buffer
#define DEVICE_RUNS 64

// a run's flags, in back
#define RUN_FIXUPS 0x20000000 // it has fixups
#define RUN_IN_USE 0x40000000 // one of the device's own, taken
#define RUN_OWN 0x80000000 // one of the device's own

#define RUN_FINISHED ((PushBufferRun *)-1)

// the push buffer's size, and the room asked for at a time, in bytes. the game
// sets both before it makes the device
extern unsigned int push_buffer_size;
extern unsigned int push_buffer_kick_off_size;

// set device->done before allocating the push buffer and fence ring. return
// zero on success. E_OUTOFMEMORY can leave the buffer allocated at device->base
long push_buffer_create(D3DDevice *device);

// fence_insert's flags
#define FENCE_RING 0x1 // push_make_space may wait for this fence
#define FENCE_NO_KICK 0x2 // the chip isn't told of it yet

// write a fence for the device's time and start the next time. it returns the
// fence's time, for time_wait
unsigned int __stdcall fence_insert(unsigned int flags);

// what a time_wait is for, which the device's wait_callback is given
#define TIME_WAIT_FLIP 0x1
#define TIME_WAIT_ALL 0x2 // all that is queued
#define TIME_WAIT_FENCE 0x4 // a fence of the game's
#define TIME_WAIT_SPACE 0x8 // room in the push buffer
#define TIME_WAIT_RESOURCE 0x10
// extra callback flag for a spin wait
#define TIME_WAIT_SPINS 0x80000000

#ifdef __cplusplus
extern "C" {
#endif
// wait until the chip has passed the fence for time. for the device's current
// time, that fence is written first
void __stdcall time_wait(unsigned int time, unsigned int flags);
#ifdef __cplusplus
}
#endif

// request wanted bytes and accept at least needed. both counts include
// PUSH_MARGIN beyond the command bytes for an initial fence. wait for the GPU
// to finish reading this region, submit pending commands and return the next
// write position. DEVICE_FENCE_HELD defers the fence until the end of the draw
//
// during recording, add the current length to recorded_bytes and start over.
// the previous contents are lost
PushWord *__stdcall push_make_space(unsigned int needed, unsigned int wanted);
// push_make_usual_space_inline, as a call
PushWord *push_make_usual_space();
// tell the chip how far device's buffer is written. while recording, that is up
// to recording_put
void push_kick_off(D3DDevice *device);
// as push_kick_off, and wait until the chip is idle. it does nothing while
// DEVICE_NOT_FED is set
void push_kick_off_until_idle(D3DDevice *device);

// send out the stores that the processor and the chip's memory interface hold
// back. the chip can then read what the program wrote
void write_combine_flush();

// copy count words past the processor's cache, except a few at either end
void __stdcall words_copy_streaming(void *to, const void *from, int count);

// end the primitive that a draw began, and write the fence that
// push_make_space held back during it
void primitive_end();

// write command and matrix at to, 17 words. the chip takes matrix by columns
void command_write_matrix(PushWord *to, unsigned int command,
                          const D3DMATRIX *matrix);

// finish this run and all later runs in the chain. release the device-owned
// runs
void push_buffer_runs_finish(PushBufferRun *run);

// write the command and its values starting at *at, then return the next free
// word
inline PushWord *command_write(PushWord *at, unsigned int command,
                               unsigned int value)
{
    at[0] = command;
    at[1] = value;
    return at + 2;
}

inline PushWord *command_write_two(PushWord *at, unsigned int command,
                                   unsigned int first, unsigned int second)
{
    at[0] = command;
    at[1] = first;
    at[2] = second;
    return at + 3;
}

inline PushWord *command_write_three(PushWord *at, unsigned int command,
                                     unsigned int first, unsigned int second,
                                     unsigned int third)
{
    at[0] = command;
    at[1] = first;
    at[2] = second;
    at[3] = third;
    return at + 4;
}

// @hack type: cast the push buffer pointer to float * for all four stores
inline PushWord *command_write_four_floats(PushWord *at, unsigned int command,
                                           float first, float second,
                                           float third, float fourth)
{
    at[0] = command;
    ((float *)at)[1] = first;
    ((float *)at)[2] = second;
    ((float *)at)[3] = third;
    ((float *)at)[4] = fourth;
    return at + 5;
}

#endif

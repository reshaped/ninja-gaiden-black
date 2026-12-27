#ifndef SYSTEM_MAIN_H
#define SYSTEM_MAIN_H

#include "system/task.h"

struct LaunchData;

// one block holds loaded files. game_systems_init divides up the other
#define PHYSICAL_BLOCKS 2
struct PhysicalBlock {
    void *address;
    unsigned int size; // bytes allocated, possibly less than requested
};

// times use CPU cycles. loads are percentages of the current frame budget
struct System {
    __int64 frame_start; // cycle counter at the start of the frame
    __int64 cpu_time; // cycles before frame_present
    // cycles until the GPU callback. a late callback can measure from the start
    // of the next frame
    __int64 gpu_time;
    float cpu_load;
    float gpu_load;
    // cycles per task in the last step of the frame
    __int64 task_times[TASKS];
    int present_wait; // always 0
    // scene_command_random_seed resets this counter to 0
    int frame_count;
    int vertical_blanks; // since startup
    // console settings at startup
    unsigned long language;
    unsigned long av_pack;
    unsigned long video_standard;
    unsigned long video_flags;
    unsigned long audio_channels; // low 16 bits of XGetAudioFlags
    // high 16 bits of XGetAudioFlags, unshifted
    unsigned long audio_encodings;
    struct PhysicalBlock blocks[PHYSICAL_BLOCKS];
    char pad_e4[8];
    int unk_ec; // unused, initialized to 1
    int unk_f0; // unused, initialized to 1
    // always 0. values >= 1 hide some effects and scene text. values >= 2 also
    // disable screen capture and enlarge point sprites
    int unk_f4;
};

// frame numbers start at 0. return 0 to stop without presenting this frame
typedef int (*FrameStep)(int frame);

#ifdef __cplusplus
extern "C" {
#endif
extern struct System system_state;
#ifdef __cplusplus
}
#endif
// LDT_ launch type, or LDT_FROM_DASHBOARD if no launch data was supplied
extern unsigned long launch_type;
// points to launch_data or null
extern struct LaunchData *launch_data_kept;

#ifdef __cplusplus
#ifdef NGB_ARM64
// cycles of the console's processor. the platform counts them
extern "C" __int64 ngb_game_cycles(void);
#endif

// @hack implicit: rdtsc leaves the counter in the return registers. no local or
// explicit return
// @asm opcode: rdtsc
inline __int64 cycles_now(void)
{
#ifdef NGB_ARM64
    return ngb_game_cycles();
#else
    // clang-format off
    __asm rdtsc
    // clang-format on
#endif
}
#endif

// suspend task scheduling until step returns 0. after each frame, clear depth
// and stencil, reset render states and the matrix pool, and poll the pads.
// clear the color buffer only if clear_target is set
void frames_run(FrameStep step, int clear_target);

#endif

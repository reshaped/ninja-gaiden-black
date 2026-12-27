#include <cri_adxt.h>
#include <d3d8.h>
#include <d3d8types.h>
#include <float.h>
#include <stdlib.h>
#include <string.h>
#include <xbox.h>
#include <xinput.h>
#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/push_buffer.h"
#include "file/partition.h"
#include "file/root.h"
#include "game/boot.h"
#include "game/frame.h"
#include "game/mode.h"
#include "input/gamepad.h"
#include "math/vector.h"
#include "menu/launch.h"
#include "model/alpha_fade.h"
#include "model/material_fade.h"
#include "movie/player.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/point_set.h"
#include "render/state_cache.h"
#include "render/vertex_buffer_pool.h"
#include "sound/channel.h"
#include "sound/stream.h"
#include "system/main.h"
#include "system/task.h"
#include "system/main/text.inc"
#include "system/main/values.inc"

struct FrameLoad {
    float cpu;
    float gpu;
};

#define FRAME_LOADS 30

#define CYCLES_PER_SECOND 733333333
#define LOAD_RATE 60
#define DISPLAY_RATE 59.94 // nominal refresh rate in Hz
// one CPU cycle as a percentage of the frame budget
#define LOAD_PER_CYCLE ((float)(100 * DISPLAY_RATE / CYCLES_PER_SECOND))

void game_start(void);
void frame_loop(void);
void system_init(void);
void game_task_start(void);
void physical_blocks_allocate(void);
void frame_load_update(void);
void task_times_update(void);

// frames per second
int mode_frame_rates[DISPLAY_MODES] = {
#include "system/main/mode_frame_rates.inc"
};

// initial allocation requests in bytes
unsigned int physical_block_sizes[PHYSICAL_BLOCKS] = {
#include "system/main/physical_block_sizes.inc"
};

XDEVICE_PREALLOC_TYPE device_preallocs[2] = {
#include "system/main/device_preallocs.inc"
};

unsigned long launch_type = LAUNCH_TYPE_INITIAL;

struct LaunchData *launch_data_kept = &launch_data;

// unused
char drive_root[512] = DRIVE_ROOT_TEXT;

// GPU samples lag behind CPU samples in the same slot
FrameLoad frame_loads[FRAME_LOADS];

// peak loads over FRAME_LOADS frames. unused
FrameLoad frame_loads_most;

// vertical blanks during the last frame. unused
int frame_vertical_blanks = 0;

// a fence per frame, cleared after the wait
unsigned int frame_fences[2] = {0};

int frame_fence_next = 0; // next slot to write

// vertical blank count at the end of the last frame
int frame_vertical_blank_count = 0;

void vblank_callback(D3DVBLANKDATA *data)
{
    system_state.vertical_blanks++;
}

void frame_gpu_time_keep(unsigned int frame)
{
    // @bug logic: a late callback measures from the next frame_start,
    // understating GPU time
    system_state.gpu_time = cycles_now() - system_state.frame_start;
}

#ifdef NGB_ARM64
void xbox_main(void)
#else
extern "C" void __cdecl main(void)
#endif
{
    game_start();
    frame_loop();
}

// @hack link: extracting this loop from game_start prevents the compiler from
// inlining game_task_start
static inline void frame_loads_clear(void)
{
    frame_loads_most.cpu = 0.0F;
    frame_loads_most.gpu = 0.0F;
    for (int i = 0; i < FRAME_LOADS; i++) {
        frame_loads[i].cpu = 0.0F;
        frame_loads[i].gpu = 0.0F;
    }
}

void game_start(void)
{
#ifndef NGB_ARM64
    _controlfp(_PC_24, _MCW_PC);
#endif
    if (XGetLaunchInfo(&launch_type, launch_data_kept) != ERROR_SUCCESS) {
        launch_data_kept = 0;
    }
    strcpy(game_root, GAME_ROOT_TEXT);
    system_init();
    physical_blocks_allocate();
    frame_loads_clear();
    XInitDevices(sizeof(device_preallocs) / sizeof(device_preallocs[0]),
                 device_preallocs);
    graphics_start();
    game_systems_init();
    tasks_init();
    game_task_start();
    D3DDevice_SetVerticalBlankCallback(vblank_callback);
}

#ifdef NGB_ARM64
void frame_game_begin(void)
#else
static __forceinline void frame_game_begin(void)
#endif
{
    point_values_used = 0;
    point_set_count = 0;
    D3DDevice_Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
                    clear_color, 1.0F, 0);
    state_cache_read(&state_cache);
    render_states_reset();
    matrix_pool_count = 0;
    // @hack type: use Vector in place of FloatColor
    Vector black = {0.0F, 0.0F, 0.0F, 255.0F};
    clear_color = color_pack(&black.x);
}

void frame_loop(void)
{
    for (;;) {
        frame_load_update();
        // movies wait for vertical blank, on the second field for interlaced
        // video
        if (movie_running) {
            D3DDevice_BlockUntilVerticalBlank();
            Gpu *gpu = &D3D__pDevice->gpu;
            if ((gpu->mode_flags & (AV_FLAGS_INTERLACED | AV_FLAGS_FIELD)) &&
                !gpu->field) {
                D3DDevice_BlockUntilVerticalBlank();
            }
        }
        frame_game_begin();
        gamepads_poll();
        pads_update();
        gamepads_send_rumble();
        rand(); // advance the random sequence every frame
        vertex_buffer_pool_release_idle(vertex_buffer_pool);
        material_fades_step();
        alpha_fades_step();
        tasks_run();
        track_fade_step();
        stream_sound_fade_step();
        streams_step();
        channels_update();
        task_times_update();
        D3DDevice_InsertCallback(frame_gpu_time_keep, system_state.frame_count);
        int rate = mode_frame_rates[display_mode];
        system_state.cpu_time = cycles_now() - system_state.frame_start;
        system_state.cpu_load = system_state.cpu_time * LOAD_PER_CYCLE;
        if (rate != LOAD_RATE) {
            system_state.cpu_load =
                rate * system_state.cpu_load * (1.0F / LOAD_RATE);
        }
        frame_loads[(unsigned int)system_state.frame_count % FRAME_LOADS].cpu =
            system_state.cpu_load;
        frame_present(system_state.present_wait);
        adxm_exec_main();
        if (movie_running) {
            movie_frame_take();
        }
        system_state.frame_count++;
        // keep the GPU at most one frame behind
        frame_fences[frame_fence_next] = fence_insert(0);
        frame_fence_next ^= 1;
        if (frame_fences[frame_fence_next]) {
            time_wait(frame_fences[frame_fence_next], TIME_WAIT_FENCE);
            frame_fences[frame_fence_next] = 0;
        }
        frame_vertical_blanks =
            system_state.vertical_blanks - frame_vertical_blank_count;
        frame_vertical_blank_count = system_state.vertical_blanks;
    }
}

void frames_run(FrameStep step, int clear_target)
{
    int frame = 0;
    while (step(frame)) {
        frame++;
        frame_present(system_state.present_wait);
        unsigned int flags = D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
        if (clear_target) {
            flags |= D3DCLEAR_TARGET;
        }
        D3DDevice_Clear(0, 0, flags, clear_color, 1.0F, 0);
        state_cache_read(&state_cache);
        render_states_reset();
        matrix_pool_count = 0;
        // @hack type: use Vector in place of FloatColor
        Vector black = {0.0F, 0.0F, 0.0F, 255.0F};
        clear_color = color_pack(&black.x);
        gamepads_poll();
        pads_update();
        gamepads_send_rumble();
    }
}

void system_init(void)
{
    system_state.unk_ec = 1;
    system_state.unk_f0 = 1;
    system_state.unk_f4 = 0;
    // @hack implicit: overlapping memcpy in place of memset. forward copying
    // propagates the first zero through the array
    system_state.task_times[0] = 0;
    memcpy(&system_state.task_times[1], &system_state.task_times[0],
           sizeof(system_state.task_times) -
               sizeof(system_state.task_times[0]));
    system_state.present_wait = 0;
    system_state.frame_count = 0;
    system_state.language = XGetLanguage();
    system_state.av_pack = XGetAVPack();
    system_state.video_standard = XGetVideoStandard();
    system_state.video_flags = XGetVideoFlags();
    unsigned long audio = XGetAudioFlags();
    system_state.audio_channels = XC_AUDIO_FLAGS_BASIC(audio);
    system_state.audio_encodings = XC_AUDIO_FLAGS_ENCODED(audio);
    system_state.blocks[0].address = 0;
    system_state.blocks[1].address = 0;
    system_state.blocks[0].size = physical_block_sizes[0];
    system_state.blocks[1].size = physical_block_sizes[1];
}

#define MAIN_LOOP_TASK 0

void game_task_start(void)
{
    archive_hooks_init();
    sound_device_start();
    task_start(MAIN_LOOP_TASK, game_main_loop);
}

void physical_blocks_allocate(void)
{
    // @hack spelling: advance block instead of taking &system_state.blocks[i]
    PhysicalBlock *block = system_state.blocks;
    for (int i = 0; i < PHYSICAL_BLOCKS; i++, block++) {
        unsigned int size = block->size;
        void *address;
        do {
            address = XPhysicalAlloc(size, MAXULONG_PTR, 0, PAGE_READWRITE);
            block->size = size;
            block->address = address;
            size -= PAGE_SIZE;
        } while (!address && size >= PAGE_SIZE);
        // hang if even a single page fails
        if (!address) {
            for (;;) {
            }
        }
    }
}

void frame_load_update(void)
{
    int rate = mode_frame_rates[display_mode];
    __int64 now = cycles_now();
    system_state.gpu_load = system_state.gpu_time * LOAD_PER_CYCLE;
    if (rate != LOAD_RATE) {
        system_state.gpu_load =
            rate * system_state.gpu_load * (1.0F / LOAD_RATE);
    }
    unsigned int at = (unsigned int)system_state.frame_count % FRAME_LOADS;
    frame_loads[at].gpu = system_state.gpu_load;
    if (at == 0) {
        frame_loads_most.cpu = frame_loads[0].cpu;
        frame_loads_most.gpu = frame_loads[0].gpu;
        // @hack spelling: advance load alongside i for frame_loads[i]
        FrameLoad *load = &frame_loads[1];
        for (int i = 1; i < FRAME_LOADS; i++, load++) {
            if (load->cpu > frame_loads_most.cpu) {
                frame_loads_most.cpu = load->cpu;
            }
            if (load->gpu > frame_loads_most.gpu) {
                frame_loads_most.gpu = load->gpu;
            }
        }
    }
    system_state.frame_start = now;
}

void task_times_update(void)
{
    System *system = &system_state;
    for (int i = 0; i < TASKS; i++) {
        int side = task_stamp_side ^ 1; // last completed step
        Task *task = &tasks[i];
        __int64 *start;
        __int64 *end;
        // @hack spelling: both branches set start. only end needs the test
        if (i == TASKS - 1) {
            start = &task->stamps[side];
            end = &task_stamps_end[side];
        } else {
            start = &task->stamps[side];
            end = &task[1].stamps[side];
        }
        system->task_times[i] = *end - *start;
    }
}

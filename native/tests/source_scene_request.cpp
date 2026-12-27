#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include "fiber.h"
#include "file/load.h"
#include "file/pack.h"
#include "game/frame.h"
#include "game/play.h"
#include "scene/list.h"
#include "scene/scene.h"

int frame_steps;
// No time passes for the processor here.
extern "C" __int64 ngb_game_cycles()
{
    return 0;
}
void gamepads_poll()
{
    std::abort();
}
void pads_update()
{
    std::abort();
}
void gamepads_send_rumble()
{
    std::abort();
}

static int starts;
static bool observed;
static Pack pack{};
static SceneListEntry files[] = {{SCENE_LOAD_SCRIPT, 7, 0, 0},
                                 {SCENE_LOAD_END, 0, 0, 0}};

static void keep_script()
{
    static_assert(sizeof(FileAddress) == sizeof(void *));
    static_assert(sizeof(pack.offsets) == 4);
    scene_lists[0] = files;
    Load load{};
    load.file = files[0].value;
    load.start = reinterpret_cast<FileAddress>(&pack);
    load.end = load.start + sizeof(pack);
    load.size = sizeof(pack);
    load.active = 1;
    assert((load.start >> 32) != 0);
    bool added = file_block_add(&load);
    assert(added);
    FileAddress start = 1;
    FileAddress end = 1;
    int size = file_range_kept(scene_script_file(0), &start, &end);
    assert(size == 0 && !start && !end);
    load.kept = 1;
    added = file_block_add(&load);
    assert(added);
    assert(file_block_find(load.start + 1, load.end, FILE_KEY_ANY, FILE_KEY_ANY,
                           load.file, 1) == FILE_BLOCK_NONE);
}

static void request()
{
    assert(task_current == MAP_TASK);
    scene_play(scene_count);
    assert(!scene_is_playing() && !task_state(SCENE_TASK));
    assert(scene_index == SCENE_NONE);
    scene_play(scene_count - 1);
    assert(scene_is_playing() && scene_current == SCENE_NONE);
    assert(scene_index == scene_count - 1 && scene_state == SCENE_STARTING);
    assert(task_state(SCENE_TASK) && starts == 0);
    void *queued = tasks[SCENE_TASK].fiber;
    scene_play(SCENE_NONE);
    assert(queued == tasks[SCENE_TASK].fiber && scene_index == scene_count - 1);
    observed = true;
}

// observe dispatch only. the playback fixture links the recovered scene_task
void scene_task()
{
    assert(task_current == SCENE_TASK && observed);
    assert(scene_is_playing() && scene_current == SCENE_NONE);
    FileAddress start = 0;
    FileAddress end = 0;
    int size = file_range_kept(scene_script_file(scene_index), &start, &end);
    assert(size == sizeof(pack) && end - start == sizeof(pack));
    assert(reinterpret_cast<Pack *>(start) == &pack);
    ++starts;
}

int main()
{
    std::thread simulation([] {
        tasks_init();
        scene_count = 1;
        scene_current = scene_index = SCENE_NONE;
        keep_script();
        task_start(MAP_TASK, request);
        tasks_run();
        assert(starts == 1 && ngb::live_stacks() == 0);
        tasks_run();
        assert(starts == 1);
        std::printf("invalid idle, slot %d queued while current=none, "
                    "slot %d starts=%d\n",
                    MAP_TASK, SCENE_TASK, starts);
    });
    simulation.join();
}

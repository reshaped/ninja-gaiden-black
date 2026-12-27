// Force one stop of each kind that needs no disc, in a process of its own.
// check_stops.py reads the report from outside. Everything here is synthetic.
#include "effect/effect.h"
#include "effect/kinds.h"
#include "fiber.h"
#include "file/block.h"
#include "file/loaded.h"
#include "game/mode.h"
#include "game/play.h"
#include "map/file.h"
#include "map/map.h"
#include "math/matrix_stack.h"
#include "model_bindings.h"
#include "motion_bindings.h"
#include "save/saved_game.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "stop.h"
#include "stage/stage.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include <d3d8.h>
#include <dispatch/dispatch.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unistd.h>

extern "C" volatile unsigned char unused_device_page[];
extern unsigned short *scene_command_at;
extern void scene_start(void);
void effect_deflect_s_aru_start(Effect *effect, Unit *unit, Unit *target);

extern CatalogEntry key_catalog[KEYS + 1];

namespace
{
constexpr int slot = 4;
std::string_view kind;

void place_game()
{
    static unsigned int space;
    static unsigned short script[8];
    static SceneListEntry loaded[] = {{SCENE_LOAD_SCRIPT, 916, 0, 0},
                                      {SCENE_LOAD_END, 0, 0, 0}};
    static SceneListEntry missing[] = {{SCENE_LOAD_SCRIPT, 917, 0, 0},
                                       {SCENE_LOAD_END, 0, 0, 0}};
    // The entries after the first end belong to another scene.
    static SceneListEntry silent[] = {{SCENE_LOAD_SCRIPT, 916, 0, 0},
                                      {SCENE_LOAD_END, 0, 0, 0},
                                      {SCENE_LOAD_SOUND_BANK, 916, 0, 0},
                                      {SCENE_LOAD_END, 0, 0, 0}};
    game_mode = game_mode_running = MODE_PLAY;
    map_current = 7;
    map_sections[MAP_SECTION_SPACE] = &space;
    player_stage_index = 2;
    stages[2].id = 28;
    stages[2].used = 1;
    file_blocks[1].used = 1;
    file_blocks[1].file = 916;
    file_blocks[1].start = FileAddress(script);
    file_blocks[1].end = FileAddress(script + 8);
    scene_count = 6;
    scene_lists[3] = loaded;
    scene_lists[4] = silent;
    scene_lists[5] = missing;
    scene_current = 3;
    scene_commands = script;
    scene_command_at = script + 2;
    system_state.frame_count = 41;
    ngb::note_operation("read of file 915");
}

// Keep each step on the stack in an optimized build.
#define STEP __attribute__((noinline, disable_tail_calls))

STEP void fail_check()
{
    assert(stages[2].id == 29);
}

// Leave 4 KB of the task's stack.
STEP void fail_deep()
{
    if (ngb::on_stack(tasks[slot].fiber,
                      static_cast<char *>(__builtin_frame_address(0)) - 4096)) {
        fail_deep();
    }
    fail_check();
}

// A device's registers, which nothing on a Mac answers for.
STEP void touch_device()
{
    unused_device_page[64] = 1;
}

STEP void run_trap()
{
    __builtin_trap();
}

STEP void throw_error()
{
    throw std::runtime_error("forced exception");
}

STEP void call_device()
{
    D3DDevice_SetFlickerFilter(0);
}

// A loaded file of zeros, which reads as motions without a command.
char *load_file()
{
    alignas(4) static char file[64];
    file_blocks[0].used = 1;
    file_blocks[0].file = 915;
    file_blocks[0].start = FileAddress(file);
    file_blocks[0].end = FileAddress(file + sizeof(file));
    return file;
}

STEP void miss_model()
{
    ngb::model_mesh(reinterpret_cast<ModelFile *>(load_file() + 16), 0);
}

STEP void miss_command()
{
    auto *file = load_file();
    ngb::bind_motion(file, 64, false);
    ngb::motion_command(file, 3);
}

STEP void ended_task()
{
    task_leave(100);
}

// The library throws this one, after an exception has ended another task.
STEP void parse_number()
{
    task_start(slot + 1, ended_task);
    task_leave(1);
    task_end(slot + 1);
    const auto number = std::stoi("no number");
    std::printf("%d\n", number);
}

// This scene's script is not loaded. The last one's still is.
STEP void start_scene()
{
    scene_index = 5;
    scene_start();
}

// A sound of a scene whose list names no sound bank.
STEP void find_scene_bank()
{
    scene_index = 4;
    scene_sound_bank_file = FILE_KEY_NONE;
    if (sound_bank_find(SOUND_BANK_SCENE, SOUND_NO_UNIT)) {
        std::puts("Another scene's bank was found");
    }
}

// Start a level that only the online menu can choose.
STEP void begin_online_level()
{
    // A data file of zeros stocks no shop.
    static int data[256];
    loaded_files[LOADED_DATA_FILE].data = data;
    // The placeholder catalog is all zeros and has no end.
    key_catalog[0].id = KEYS;
    matrix_stack_reset();
    for (auto &unit : units) {
        unit.family = UNIT_NO_FAMILY;
    }
    saved_game.player_kept = 0;
    saved_game.online_map = 9;
    play_begin();
}

// A head that nobody carries has no carrier whose model could draw the effect.
STEP void deflect_uncarried()
{
    matrix_stack_reset();
    static Effect effect;
    effect.kind = EFFECT_DEFLECT;
    effect.unit = &units[3];
    units[3].kind = CHAR_S_A_F;
    units[3].carrier = UNIT_NONE;
    effect_deflect_s_aru_start(&effect, &units[3], nullptr);
}

std::atomic<int> turns;

// The report asks for this text after it has held the game.
struct BesideGame : std::exception {
    const char *what() const noexcept override
    {
        const int before = turns;
        usleep(20000);
        return turns == before ? "the game was held" : "the game went on";
    }
};

// A window draws its pictures on a queue of its own while the game goes on.
STEP void fail_queue()
{
    auto *queue = dispatch_queue_create("ngb.test", DISPATCH_QUEUE_SERIAL);
    dispatch_async(queue, ^{
      while (turns < 3) {
      }
      throw BesideGame();
    });
    for (;;) {
        ++turns;
        task_leave(1);
    }
}

// Hides the exception if the stop unwinds the task.
struct Teardown {
    ~Teardown()
    {
        std::fputs("The task was unwound\n", stderr);
        std::abort();
    }
};

STEP void stopping_task()
{
    task_leave(1);
    if (kind == "exception") {
        Teardown local;
        throw_error();
    } else if (kind == "queue") {
        fail_queue();
    } else if (kind == "binding") {
        miss_model();
    } else if (kind == "entry") {
        miss_command();
    } else if (kind == "library") {
        parse_number();
    } else if (kind == "scene") {
        start_scene();
    } else if (kind == "bank") {
        find_scene_bank();
    } else if (kind == "online") {
        begin_online_level();
    } else if (kind == "carrier") {
        deflect_uncarried();
    } else if (kind == "deep") {
        fail_deep();
    } else if (kind == "device") {
        call_device();
    } else if (kind == "fault") {
        touch_device();
    } else if (kind == "trap") {
        run_trap();
    } else if (kind == "assertion") {
        fail_check();
    }
}
} // namespace

void force_stop(const char *name)
{
    kind = name;
    if (kind == "early") {
        close(STDERR_FILENO);
        touch_device();
    }
    tasks_init();
    place_game();
    if (kind == "locked") {
        // The reporter cannot acquire the game's stdio lock. The raw fault
        // record must still reach the pipe, and the process must end.
        flockfile(stderr);
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
          touch_device();
        });
        for (;;) {
            pause();
        }
    }
    task_start(slot, stopping_task);
    for (int i = 0; i < 3 || kind == "queue"; ++i) {
        tasks_run();
    }
    if (kind == "visit") {
        // The scheduler counts down a waiting task from outside it.
        task_start(slot, ended_task);
        tasks_run();
        task_current = slot;
        fail_check();
    }
    std::puts("The game ran on");
}

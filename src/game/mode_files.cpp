#include <d3d8types.h>
#include <stddef.h>
#include <xbox.h>
#ifdef NGB_ARM64
#include "skips.h"
#endif
#include "camera/mode.h"
#include "character/moving.h"
#include "contact/task.h"
#include "effect/run.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/read.h"
#include "game/boot.h"
#include "game/data_file.h"
#include "game/difficulty.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "item/unit.h"
#include "map/map.h"
#include "menu/boot_screens.h"
#include "menu/choice.h"
#include "menu/request.h"
#include "model/model.h"
#include "motion/motion.h"
#include "movie/movie.h"
#include "movie/player.h"
#include "render/graphics.h"
#include "render/xpr.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "screen/dissolve.h"
#include "sound/play.h"
#include "system/task.h"
#include "text/font.h"
#include "ui/bank_slots.h"
#include "ui/image_bank.h"
#include "ui/screen.h"
#include "game/mode_files/values.inc"

// buffer sizes in bytes. separate audio needs a larger buffer
#define MOVIE_BUFFER_SIZE 0x770000
#define MOVIE_BUFFER_SIZE_SOUND_APART 0xb91000
// two textures per movie, four bytes per texel
#define MOVIE_TEXTURE_SIZE (MOVIE_WIDTH * MOVIE_HEIGHT * 4)

// the first matching flag selects a loaded_files slot. skip files with no
// placement flags
#define MODE_FILE_AT_SHARED_FILES 0x1
#define MODE_FILE_AT_UPPER_1 0x2
#define MODE_FILE_AT_UPPER_2 0xc // either bit selects this slot

// this file also requires the map key in Japanese
#define MODE_FILE_ASKING_MAP_KEY 7

struct ModeFile {
    unsigned short id;
    unsigned short bank; // destination image bank
    unsigned int flags; // MODE_FILE_AT_ bits
};

// mode sets use 0 to undo the previous split. the heap API uses 0 for
// HEAP_SPLIT_KEEP
#define MODE_HEAP_WHOLE 0

struct ModeFileSet {
    unsigned short *files; // indices into mode_file_infos
    unsigned int count;
    // HEAP_SPLIT_LARGE, HEAP_SPLIT_SMALL or MODE_HEAP_WHOLE
    unsigned short heap_split;
    char pad_a[2];
};

static inline int image_bank_loaded(unsigned int index)
{
    int loaded = 0;
    ImageBank *bank = image_bank(index);
    if (bank) {
        loaded = bank->loaded != 0;
    }
    return loaded;
}

// suspended between movie_play_prepare and movie_play_finish
TaskListEntry movie_tasks[4] = {
    {MOVIE_TASKS_0_TASK, map_task},
    {MOVIE_TASKS_1_TASK, scene_task},
    {MOVIE_TASKS_2_TASK, stage_inventory_task},
    {MOVIE_TASKS_3_TASK, NULL},
};

// suspended by movie_play_pending
TaskListEntry scene_movie_tasks[3] = {
    {SCENE_MOVIE_TASKS_0_TASK, scene_task},
    {SCENE_MOVIE_TASKS_1_TASK, stage_inventory_task},
    {SCENE_MOVIE_TASKS_2_TASK, NULL},
};

TaskListEntry hold_tasks[7] = {
    {HOLD_TASKS_0_TASK, play_task},    {HOLD_TASKS_1_TASK, units_step_task},
    {HOLD_TASKS_2_TASK, motions_task}, {HOLD_TASKS_3_TASK, item_units_task},
    {HOLD_TASKS_4_TASK, contact_task}, {HOLD_TASKS_5_TASK, camera_system_task},
    {HOLD_TASKS_6_TASK, NULL},
};

ModeFile mode_file_infos[15] = {
#include "game/mode_files/mode_file_infos.inc"
};

unsigned short mode_attract_files[2] = {
#include "game/mode_files/mode_attract_files.inc"
};

unsigned short mode_main_menu_files[2] = {
#include "game/mode_files/mode_main_menu_files.inc"
};

unsigned short mode_new_game_files[1] = {0};

unsigned short mode_load_game_files[2] = {
#include "game/mode_files/mode_load_game_files.inc"
};

unsigned short mode_options_files[2] = {
#include "game/mode_files/mode_options_files.inc"
};

unsigned short mode_play_files[1] = {
#include "game/mode_files/mode_play_files.inc"
};

unsigned short mode_online_files[2] = {
#include "game/mode_files/mode_online_files.inc"
};

unsigned short mode_viewer_files[2] = {
#include "game/mode_files/mode_viewer_files.inc"
};

unsigned short mode_launch_menu_files[2] = {
#include "game/mode_files/mode_launch_menu_files.inc"
};

unsigned short unread_428558[1] = {
#include "game/mode_files/unread_428558.inc"
};

unsigned short mode_mission_play_files[2] = {
#include "game/mode_files/mode_mission_play_files.inc"
};

unsigned short mode_chapter_row_return_files[2] = {
#include "game/mode_files/mode_chapter_row_return_files.inc"
};

unsigned short mode_player_set_select_files[2] = {
#include "game/mode_files/mode_player_set_select_files.inc"
};

unsigned short mode_difficulty_select_files[2] = {
#include "game/mode_files/mode_difficulty_select_files.inc"
};

unsigned short mode_title_launch_files[2] = {
#include "game/mode_files/mode_title_launch_files.inc"
};

unsigned short mode_mission_select_files[2] = {
#include "game/mode_files/mode_mission_select_files.inc"
};

ModeFileSet mode_file_sets[21] = {
#include "game/mode_files/mode_file_sets.inc"
};

// track to resume after playback, or MUSIC_NONE
int music_before_movie = MUSIC_BEFORE_MOVIE_INITIAL;

int display_mode;

int frame_steps;

int mode_files_have(unsigned char mode, unsigned short file)
{
    ModeFileSet *set = &mode_file_sets[mode];
    for (unsigned int i = 0; i < set->count; i++) {
        if (set->files[i] == file) {
            return 1;
        }
    }
    return 0;
}

// file order does not matter
int mode_files_same(unsigned char first, unsigned char second)
{
    ModeFileSet *set = &mode_file_sets[first];
    unsigned int count = set->count;
    if (count != mode_file_sets[second].count) {
        return 0;
    }
    for (unsigned int i = 0; i < count; i++) {
        unsigned short file = set->files[i];
        if (!mode_files_have(second, file)) {
            return 0;
        }
    }
    return 1;
}

// release files and image banks unused by the next mode
void mode_files_release_dropped(unsigned char from, unsigned char to)
{
    // @hack spelling: kept is a local copy of the destination mode
    unsigned char kept = to;
    ModeFileSet *set = &mode_file_sets[from];
    for (unsigned int i = 0; i < set->count; i++) {
        unsigned short file = set->files[i];
        if (mode_files_have(kept, file)) {
            continue;
        }
        ImageBank *bank = image_bank(mode_file_infos[file].bank);
        if (bank) {
            image_bank_release(bank);
        }
        load_queue_unload_file(mode_file_infos[file].id);
    }
}

// move the upper buffers only when the split changes
void mode_files_split_heap(unsigned char mode, unsigned char previous)
{
    unsigned short heap_split = mode_file_sets[mode].heap_split;
    if (mode_file_sets[previous].heap_split == heap_split) {
        return;
    }
    switch (heap_split) {
    case MODE_HEAP_WHOLE: {
        char *top =
            (char *)loaded_files[LOADED_HEAP_LOW].data + LOADED_HEAP_SIZE;
        loaded_files[LOADED_HEAP_HIGH].data = top;
        loaded_files[LOADED_UPPER_BUFFERS].data = top;
        loaded_files[LOADED_UPPER_BUFFERS + 1].data = top;
        loaded_files[LOADED_UPPER_BUFFERS + 2].data = top;
        loaded_files[LOADED_UPPER_BUFFERS + 3].data = top;
        break;
    }
    // @hack spelling: both split cases could pass heap_split directly
    case HEAP_SPLIT_LARGE:
        loaded_files_split_heap(HEAP_SPLIT_LARGE);
        break;
    case HEAP_SPLIT_SMALL:
        loaded_files_split_heap(HEAP_SPLIT_SMALL);
        break;
    }
}

// queue files missing from their assigned ranges
// @hack spelling: look up the file ID again instead of reusing id
void mode_files_queue(unsigned char mode)
{
    ModeFileSet *set = &mode_file_sets[mode];
    for (unsigned int i = 0; i < set->count; i++) {
        unsigned short file = set->files[i];
        int place;
        if (mode_file_infos[file].flags & MODE_FILE_AT_SHARED_FILES) {
            place = LOADED_SHARED_FILES;
        } else if (mode_file_infos[file].flags & MODE_FILE_AT_UPPER_1) {
            place = LOADED_UPPER_BUFFERS + 1;
        } else if (mode_file_infos[file].flags & MODE_FILE_AT_UPPER_2) {
            place = LOADED_UPPER_BUFFERS + 2;
        } else {
            continue;
        }
        unsigned short id = mode_file_infos[file].id;
        if (!file_address(id, (FileAddress)loaded_files[place].data,
                          (FileAddress)loaded_files[place + 1].data)) {
            load_queue_file(mode_file_infos[set->files[i]].id,
                            (FileAddress)loaded_files[place].data,
                            (FileAddress)loaded_files[place + 1].data);
        }
    }
}

// record file locations and load image banks, skipping banks already loaded
// @hack spelling: use a pointer to the list entry instead of its value
// @hack spelling: write size before end, reversing their declaration order
void mode_files_load(unsigned char mode)
{
    ModeFileSet *set = &mode_file_sets[mode];
    for (unsigned int i = 0; i < set->count; i++) {
        unsigned short *file = &set->files[i];
        int place;
        if (mode_file_infos[*file].flags & MODE_FILE_AT_SHARED_FILES) {
            place = LOADED_SHARED_FILES;
        } else if (mode_file_infos[*file].flags & MODE_FILE_AT_UPPER_1) {
            place = LOADED_UPPER_BUFFERS + 1;
        } else if (mode_file_infos[*file].flags & MODE_FILE_AT_UPPER_2) {
            place = LOADED_UPPER_BUFFERS + 2;
        } else {
            continue;
        }
        if (image_bank_loaded(mode_file_infos[*file].bank)) {
            continue;
        }
        FileAddress start;
        FileAddress end;
        int size = file_range(mode_file_infos[*file].id, &start, &end);
        loaded_files[place].loaded = true;
        loaded_files[place].data = (void *)start;
        loaded_files[place].size = size;
        loaded_files[place].end = end;
        ImageBank *bank = image_bank(mode_file_infos[*file].bank);
        if (bank) {
            PalettedTexture *textures = paletted_texture(bank->first_texture);
            if (textures) {
                int count;
                image_bank_load(bank, (XPR_HEADER *)start, textures, &count,
                                bank->texture_count);
            }
        }
    }
}

unsigned char mode_files_step(void)
{
    unsigned char loaded = 0;
    switch (mode_files_state) {
    case MODE_FILES_RELEASE:
        if (game_mode_before != MODE_NONE &&
            mode_files_same(game_mode_before, game_mode)) {
            mode_files_state = MODE_FILES_LOADED;
            break;
        }
        if (load_queue_busy()) {
            return 0;
        }
        load_queue_abort();
        if (game_mode_before == MODE_NONE) {
            shared_files_release();
        } else {
            mode_files_release_dropped(game_mode_before, game_mode);
        }
        mode_files_state = MODE_FILES_QUEUE;
        break;
    case MODE_FILES_QUEUE:
        mode_files_split_heap(game_mode, game_mode_before);
        mode_files_queue(game_mode);
        if (mode_files_have(game_mode, MODE_FILE_ASKING_MAP_KEY) &&
            language == LANGUAGE_JAPANESE) {
            current_map_key_take();
        }
        mode_files_state = MODE_FILES_WAIT;
        break;
    case MODE_FILES_WAIT:
        if (!load_queue_busy()) {
            mode_files_state = MODE_FILES_LOAD;
        }
        break;
    case MODE_FILES_LOAD:
        mode_files_load(game_mode);
        mode_files_state = MODE_FILES_LOADED;
        break;
    case MODE_FILES_LOADED:
        loaded = 1;
        break;
    }
    return loaded;
}

void movie_play_pending(void)
{
    unsigned int steps_unskipped = 90;
    bool banks_released = false;
    if (movie_playing >= MOVIE_NONE) {
        return;
    }
    if (present_parameters.Flags & D3DPRESENTFLAG_PROGRESSIVE) {
        steps_unskipped = 180;
    }
    world_paused = 1;
    tasks_hold(scene_movie_tasks);
    if (game_mode == MODE_PLAY || game_mode == MODE_MISSION_PLAY) {
        tasks_hold(play_tasks);
        pad_notice_allowed_in_play = 0;
    }
    sound_stop_all();
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    int movie = movie_playing;
    unsigned int size = MOVIE_BUFFER_SIZE;
    if (movies[movie].sound_file < MOVIE_SOUND_FILES) {
        size = MOVIE_BUFFER_SIZE_SOUND_APART;
    }
    FileAddress buffer = file_heap_reserve(size, MAP_NONE, MOVIE_PLACES_OWNER);
    FileAddress first =
        file_heap_reserve(MOVIE_TEXTURE_SIZE, MAP_NONE, MOVIE_PLACES_OWNER);
    if (!first) {
        void *from = loaded_files[LOADED_MODEL_BUFFER].data;
        void *to = loaded_files[LOADED_IMAGE_BANK_FILES].data;
        effect_systems_end();
        // @bug memory: the movie texture overwrites LOADED_MODEL. until
        // load_steps_run reloads the model, new drops and effects read texture
        // data as meshes
        model_release((Model *)loaded_files[LOADED_MODEL].data);
        file_blocks_set_kept_in_range((FileAddress)from, (FileAddress)to, 0);
        load_queue_unload_range((FileAddress)from, (FileAddress)to);
        while (load_queue_busy_inline()) {
            task_leave(1);
        }
        first = (FileAddress)from;
    }
    FileAddress second =
        file_heap_reserve(MOVIE_TEXTURE_SIZE, MAP_NONE, MOVIE_PLACES_OWNER);
    if (!second) {
        void *from = loaded_files[LOADED_IMAGE_BANK_FILES].data;
        void *to = loaded_files[LOADED_COMMON_MOTIONS].data;
        banks_released = true;
        int i = 0;
        while (i < IMAGE_BANKS) {
            image_bank_release(&image_banks[i]);
            i++;
        }
        file_blocks_set_kept_in_range((FileAddress)from, (FileAddress)to, 0);
        load_queue_unload_range((FileAddress)from, (FileAddress)to);
        while (load_queue_busy_inline()) {
            task_leave(1);
        }
        second = (FileAddress)from;
    }
    if (language == LANGUAGE_JAPANESE) {
        subtitle_key_take();
        // @hack spelling: explicit comparison to true in place of !
        while (key_slot_is_loaded(SUBTITLE_KEY) != true) {
            task_leave(1);
        }
    }
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    if (tasks[LOAD_QUEUE_TASK].flags & TASK_ALIVE) {
        tasks[LOAD_QUEUE_TASK].flags |= TASK_HELD;
    }
    if (tasks[READ_TASK].flags & TASK_ALIVE) {
        tasks[READ_TASK].flags |= TASK_HELD;
    }
    movie_play(movie, buffer, first, second);
    unsigned int steps = 0;
    while (movie_step() == MOVIE_PLAYING) {
        task_leave(1);
#ifdef NGB_ARM64
        // the port's app skips a movie that nobody has seen
        if (ngb::skips_unseen && (pads[player_pads[0]].pressed & PAD_START)) {
            break;
        }
#endif
        if (steps_unskipped < steps++ &&
            system_save.movies_seen[movie_playing_index]) {
            if (game_mode == MODE_PLAY || game_mode == MODE_MISSION_PLAY) {
                pad_notice_allowed_in_play = 1;
            }
            if (pads[player_pads[0]].pressed & PAD_START) {
                break;
            }
        }
        if ((game_mode == MODE_PLAY || game_mode == MODE_MISSION_PLAY) &&
            (map_state == MAP_STATE_STARTED ||
             map_state == MAP_STATE_RUNNING)) {
            saved_game.play_time++;
        }
    }
    movie_stop();
    // @hack spelling: keep the constant duration in a local
    int dissolve_steps = 2;
    screen_dissolve_start(dissolve_steps, 0.0F);
    if (game_mode == MODE_PLAY || game_mode == MODE_MISSION_PLAY) {
        pad_notice_allowed_in_play = 0;
    }
    tasks[LOAD_QUEUE_TASK].flags &= ~TASK_HELD;
    tasks[READ_TASK].flags &= ~TASK_HELD;
    file_blocks_unkeep_owner(MOVIE_PLACES_OWNER);
    load_queue_unload_owner(MOVIE_PLACES_OWNER);
    if (banks_released) {
        image_bank_files_load();
        mode_files_queue(game_mode);
        while (load_queue_busy_inline()) {
            task_leave(1);
        }
        mode_files_load(game_mode);
    }
    movie_playing = MOVIE_NONE;
    world_paused = 0;
    tasks_release(scene_movie_tasks);
    if (game_mode == MODE_PLAY || game_mode == MODE_MISSION_PLAY) {
        tasks_release(play_tasks);
    }
}

void movie_play_prepare(FileAddress *buffer, FileAddress *first_texture,
                        FileAddress *second_texture, int movie)
{
    world_paused = 1;
    tasks_hold(movie_tasks);
    if (game_mode == MODE_PLAY || game_mode == MODE_MISSION_PLAY) {
        tasks_hold(play_tasks);
    }
    music_before_movie = music_playing;
    sound_stop_all();
    movie_places_reserve(movie, buffer, first_texture, second_texture);
    if (language == LANGUAGE_JAPANESE) {
        subtitle_key_take();
        // @hack spelling: explicit comparison to true in place of !
        while (key_slot_is_loaded(SUBTITLE_KEY) != true) {
            task_leave(1);
        }
    }
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    if (tasks[LOAD_QUEUE_TASK].flags & TASK_ALIVE) {
        tasks[LOAD_QUEUE_TASK].flags |= TASK_HELD;
    }
    if (tasks[READ_TASK].flags & TASK_ALIVE) {
        tasks[READ_TASK].flags |= TASK_HELD;
    }
}

void movie_play_finish(void)
{
    movie_stop();
    tasks[LOAD_QUEUE_TASK].flags &= ~TASK_HELD;
    tasks[READ_TASK].flags &= ~TASK_HELD;
    file_blocks_unkeep_owner(MOVIE_PLACES_OWNER);
    load_queue_unload_owner(MOVIE_PLACES_OWNER);
    if (music_before_movie != MUSIC_NONE) {
        music_play(music_before_movie);
    }
    world_paused = 0;
    tasks_release(movie_tasks);
    if (game_mode == MODE_PLAY || game_mode == MODE_MISSION_PLAY) {
        tasks_release(play_tasks);
    }
}

void play_hold_update(void)
{
    unsigned char before = play_hold_before;
    unsigned char now = menus_out;
    if (before == now) {
        return;
    }
    if (now == 0) {
        if (before == 1) {
            world_paused = 0;
            tasks_release(hold_tasks);
        }
    } else if (now == 1) {
        if (before == 0) {
            world_paused = 1;
            tasks_hold(hold_tasks);
        }
    }
    play_hold_before = now;
}

void frame_rate_request_30(void)
{
    if (display_mode != DISPLAY_MODE_30_OR_IMMEDIATE) {
        display_mode_next = DISPLAY_MODE_30_OR_IMMEDIATE;
    }
    frame_steps = 2;
}

void frame_rate_request_60(void)
{
    if (display_mode != DISPLAY_MODE_60_OR_IMMEDIATE) {
        display_mode_next = DISPLAY_MODE_60_OR_IMMEDIATE;
    }
    frame_steps = 1;
}

unsigned short online_level_map(unsigned int index)
{
    DataFile *data = DATA_FILE;
    OnlineLevels *levels = (OnlineLevels *)((char *)data + data->online_levels);
    unsigned short map = MAP_NONE;
    // @bug memory: both this lookup and online_level_difficulty accept index ==
    // count and read past the last level
    if (index > levels->count) {
        return map;
    }
    if (levels->entries) {
        map = ((OnlineLevel *)((char *)data + levels->entries))[index].map;
    }
    return map;
}

unsigned char online_level_difficulty(unsigned int index)
{
    DataFile *data = DATA_FILE;
    OnlineLevels *levels = (OnlineLevels *)((char *)data + data->online_levels);
    unsigned char difficulty = DIFFICULTIES;
    if (index > levels->count) {
        return difficulty;
    }
    if (levels->entries) {
        difficulty =
            ((OnlineLevel *)((char *)data + levels->entries))[index].difficulty;
    }
    return difficulty;
}

#define STARTUP_IMAGES_BANK 14
#define STARTUP_IMAGES_FILE 0x652

void startup_screen_load(void)
{
    if (launch_hand_over_apply() != LAUNCH_REQUEST_NONE) {
        return;
    }
#ifdef NGB_ARM64
    if (ngb::skip_startup_warning) {
        return;
    }
#endif
    shared_files_release();
    load_queue_file(STARTUP_IMAGES_FILE,
                    (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    image_bank_load_index(STARTUP_IMAGES_BANK,
                          (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
    screen_steps = 0;
    startup_screen_steps = 0;
    startup_text_scroll = 0;
    startup_fade_state = BOOT_FADE_IN;
    screen_level = 1.0F;
    screen_steps_left = STARTUP_FADE_IN_STEPS;
    screen_font = FONT_OTHER;
    if (XGetGameRegion() == XC_GAME_REGION_JAPAN) {
        unsigned short key = OPTIONS_KEY;
        key_slots_take(1, &key, KEY_SLOT_UNNAMED);
        screen_font = FONT_FULL_WIDTH;
    }
    startup_screen_loaded = 1;
}

void movie_places_reserve(int movie, FileAddress *buffer,
                          FileAddress *first_texture,
                          FileAddress *second_texture)
{
    unsigned int size = MOVIE_BUFFER_SIZE;
    if (movies[movie].sound_file < MOVIE_SOUND_FILES) {
        size = MOVIE_BUFFER_SIZE_SOUND_APART;
    }
    *buffer = file_heap_reserve(size, MAP_NONE, MOVIE_PLACES_OWNER);
    *first_texture =
        file_heap_reserve(MOVIE_TEXTURE_SIZE, MAP_NONE, MOVIE_PLACES_OWNER);
    *second_texture =
        file_heap_reserve(MOVIE_TEXTURE_SIZE, MAP_NONE, MOVIE_PLACES_OWNER);
}

void shared_files_release(void)
{
    image_banks_release_unused();
    file_blocks_set_kept_in_range(
        (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
        (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data, 0);
    load_queue_unload_range(
        (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
        (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    key_slots_init();
}

// the map task runs either a scene or normal play each step. crossing a map
// boundary can run a second step on the new map before the task yields

#include <stddef.h>
#include <string.h>
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#endif
#include "file/pointer_word.h"
#include "camera/mode.h"
#include "camera/rig.h"
#include "character/moving.h"
#include "character/player.h"
#include "character/vitals.h"
#include "contact/task.h"
#include "effect/wind.h"
#include "event/event.h"
#include "event/template.h"
#include "file/block.h"
#include "file/install.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/level.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/world.h"
#include "hud/hud.h"
#include "hud/life_meter.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/unit.h"
#include "map/data.h"
#include "map/end.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/load.h"
#include "map/load_list.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/music.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/request.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/volume.h"
#include "model/file.h"
#include "motion/motion.h"
#include "object/state.h"
#include "render/frame_task.h"
#include "render/xpr.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "screen/overlay.h"
#include "screen/tint.h"
#include "stage/collision.h"
#include "stage/dispatch.h"
#include "stage/stage.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/chapter_screen_start.h"
#include "ui/image_bank.h"
#include "ui/results.h"
#include "unit/remove.h"
#include "unit/unit.h"
#include "map/task/values.inc"

void map_scene_step(void);
bool map_play_step(void);
void map_change(void);
void map_stages_start(unsigned short map, unsigned short stage);
void stage_load_and_build(unsigned short map, unsigned short stage);
void stage_load_and_build_bound(unsigned short map, unsigned short stage);
void kept_files_load(unsigned short map);

static inline void load_list_append(short file)
{
    if (file != -1 && load_list.count < FILE_LIST_FILES) {
        load_list.files[load_list.count] = file;
        load_list.trails[load_list.count] = 0;
        load_list.count++;
    }
}

TaskListEntry play_tasks[PLAY_TASKS] = {
    {PLAY_TASK_0_TASK, play_task},
    {PLAY_TASK_1_TASK, objects_task},
    {PLAY_TASK_2_TASK, units_step_task},
    {PLAY_TASK_3_TASK, motions_task},
    {PLAY_TASK_4_TASK, item_units_task},
    {PLAY_TASK_5_TASK, contact_task},
    {PLAY_TASK_6_TASK, camera_system_task},
    {PLAY_TASK_7_TASK, stage_dispatch_task},
    {PLAY_TASK_8_TASK, frame_task},
    {PLAY_TASK_9_TASK, NULL},
};

TaskListEntry unread_tasks[6] = {
    {UNREAD_TASK_0_TASK, play_task},
    {UNREAD_TASK_1_TASK, motions_task},
    {UNREAD_TASK_2_TASK, item_units_task},
    {UNREAD_TASK_3_TASK, camera_system_task},
    {UNREAD_TASK_4_TASK, frame_task},
    {UNREAD_TASK_5_TASK, NULL},
};

unsigned char player_slots_check_due;

unsigned char install_waiting;

PendingSlots pending_slots;

unsigned short map_next_stage;

unsigned short map_next;

unsigned short map_entrance;

// skip story installation when chapter_current >= CHAPTERS_OF_PLAY
#define CHAPTERS_OF_PLAY 0x10

void map_task(void)
{
    play_begin();
#ifdef NGB_ARM64
    map_task_loop();
}

// enter here with a mounted map to exercise the same loop after startup
void map_task_loop(void)
{
#endif
    for (;;) {
        task_yield(1);
        map_updating = 0;
        if (scene_current == SCENE_NONE) {
            template_family_mask = 0;
        }
        play_step_ran = 0;
        pad_notice_allowed_in_play = 0;
        if (map_state == MAP_STATE_STARTED) {
            map_state = MAP_STATE_RUNNING;
        }
        Unit *unit = units;
        int count = UNITS;
        while (count--) {
            unit->fresh = 0;
            unit++;
        }
        if (player_revive_step()) {
            continue;
        }
        if (scene_current != SCENE_NONE) {
            map_scene_step();
        } else if (map_state < MAP_STATE_OVER) {
            if (map_play_step()) {
                map_play_step();
            }
            play_step_ran = 1;
            pad_notice_allowed_in_play = 1;
        } else if (map_state == MAP_STATE_OVER) {
            unsigned char answer = play_over_prompt();
            if (answer == PLAY_OVER_QUIT) {
                play_end = PLAY_END_QUIT;
            } else if (answer == PLAY_OVER_EASIER_PLAY) {
                play_end = PLAY_END_EASIER_PLAY;
            } else if (answer == PLAY_OVER_RETRY) {
                play_end = PLAY_END_RETRY;
            } else {
                play_end = PLAY_END_CONTINUE;
            }
        } else if (map_state == MAP_STATE_CLEARED) {
            map_clear_run();
        }
        map_step_end();
        if (map_state < MAP_STATE_OVER) {
            if (game_mode_running == MODE_MISSION_PLAY) {
                install_map_step(map_current);
            } else if (chapter_current < CHAPTERS_OF_PLAY) {
                unsigned char chapter_of_map = map_chapter(map_current);
                // @bug memory: chapter 16 passes this test but its entry in
                // install_chapter_orders is the null terminator. without a
                // loaded list file install_chapter_step dereferences it
                if (chapter_of_map < CHAPTERS) {
                    install_chapter_step(chapter_of_map);
                }
            }
        }
        map_updating = 0;
    }
}

// during a scene a level can end, but the game never starts or counts one
void map_scene_step(void)
{
    rooms_update(ROOMS_HOLD_CAMERA_AND_MUSIC);
    stream_step();
    player_stage_note();
    if (map_state == MAP_STATE_STARTED || map_state == MAP_STATE_RUNNING) {
        if (scene_current != SCENE_NONE) {
            switch (saved_game.level_state) {
            case LEVEL_STATE_STARTED:
                saved_game.level_state = LEVEL_STATE_RUNNING;
                watched_changed[WATCHED_LEVEL] = 1;
                break;
            case LEVEL_REQUEST_END:
                saved_game.level_state = LEVEL_STATE_NONE;
                watched_changed[WATCHED_LEVEL] = 1;
                break;
            case LEVEL_REQUEST_END_COUNTED:
                saved_game.level_state = LEVEL_STATE_NONE;
                watched_changed[WATCHED_LEVEL] = 1;
                break;
            }
        }
        wind_step();
    }
}

// starting a scene cancels the extra step after a map switch
bool map_play_step(void)
{
    if (map_current == map_next) {
        map_next = MAP_NONE;
        map_next_stage = STAGE_ID_NONE;
    } else if (map_next != MAP_NONE) {
        map_change();
    }
    events_run();
#ifdef NGB_ARM64
    // the port's flash step gives the player back before an event's request
    if (ngb::flash_step) {
        ngb::flash_step->guard();
    }
#endif
    bool changed = stream_step();
    rooms_update(ROOMS_UPDATE_CAMERA_AND_MUSIC);
    player_stage_note();
    if (scene_pending != SCENE_NONE) {
        music_up = 1;
        event_music_held = 0;
        music_overriding = 0;
        event_music = -1;
        music_override = -1;
        file_list_clear(&load_list);
        load_list_add_scene_files(scene_pending);
        if (!file_list_is_resident(0, 0, &load_list, FILE_KEY_NONE, 1)) {
            scene_files_load_blocking(scene_pending);
        }
        screen_overlay_reset();
        int current = camera_system.current;
        if (camera_rig_is_used(current)) {
            camera_system.rigs[current].shake_asked = CAMERA_SHAKE_STOP;
            camera_system.rigs[current].shake_origin[3] = 0.0F;
        }
        scene_play(scene_pending);
        scene_pending = SCENE_NONE;
        changed = false;
    }
    if (map_state == MAP_STATE_STARTED || map_state == MAP_STATE_RUNNING) {
        movie_play_pending();
        if (player_files_pending < PLAYER_SET_NONE) {
            player_files_change(player_files_pending);
            player_files_pending = PLAYER_SET_NONE;
        }
        puzzle_run();
        save_request_run();
        map_request_run();
        data_ids_sum();
        player_items_pending_give();
        load_cover_step();
        screen_spin_step();
        if (player_slots_check_due) {
            memset(pending_slots.slots, 0, sizeof(pending_slots.slots));
            while (player_slots_check()) {
                task_yield(1);
            }
            player_slots_check_due = 0;
        }
        level_step();
        player_pickups_award();
        mark_box_update((MapMarkBoxList *)map_sections[MAP_SECTION_MARK_BOXES],
                        mark_box_list);
        units_play_step();
        wind_step();
        play_request_apply();
    }
    if (item_hit_set && --item_hit_steps == 0) {
        item_hit_set = 0;
    }
    return changed;
}

#define MAP_CHANGE_MOVIE 0x17
#define MAP_CHANGE_FADE_STEPS 30

// hold play at the chapter screen until the player advances to map_next
void map_change(void)
{
    if (!chapter && !saved_game.player_kept &&
        saved_game.online_map >= MAP_NONE &&
        game_mode_running != MODE_MISSION_PLAY && saved_game.difficulty > 0 &&
        !play_retried) {
        movie_playing = MAP_CHANGE_MOVIE;
        movie_play_pending();
    }
    world_paused = 1;
    tasks_hold(play_tasks);
    if (game_mode_running != MODE_MISSION_PLAY &&
        (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
        tasks[RUMBLE_TASK].flags |= TASK_HELD;
    }
    play_hold = PLAY_TASKS_HELD;
    map_state = MAP_STATE_STARTING;
    map_current = map_next;
    watched_changed[WATCHED_MAP] = 1;
    play_reset();
    map_entrance = 0;
    XPR_HEADER *header = (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data;
    unsigned short chapter_image = chapter_current;
    if (saved_game.tournament > 2) {
        chapter_image = CHAPTER_SHOWN_TOURNAMENT;
    }
    if (game_mode_running == MODE_MISSION_PLAY) {
        chapter_image = CHAPTER_SHOWN_MISSION;
    }
    install_waiting = 1;
    shared_files_release();
    load_queue_file(game_mode_running_is_mission_play()
                        ? CHAPTER_SCREEN_FILE_MISSION
                        : CHAPTER_SCREEN_FILE,
                    (FileAddress)header,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    item_slots_take(&chapter_image, CATALOG_CHAPTER_IMAGE, 0, 1);
    if (language == LANGUAGE_JAPANESE) {
        unsigned short key = CHAPTER_SCREEN_KEY;
        if (!key_slot_is_loaded(key)) {
            key_slots_take(1, &key, 1);
        }
    }
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    // @hack redundant: &chapter_image is always non-null
    if (&chapter_image) {
        image_bank_load_index(game_mode_running_is_mission_play()
                                  ? CHAPTER_SCREEN_BANK_MISSION
                                  : CHAPTER_SCREEN_BANK,
                              header);
    }
    task_yield(1);
    install_sync();
    unsigned char shown = chapter_current;
    if (saved_game.tournament > 2) {
        shown = CHAPTER_SHOWN_TOURNAMENT;
    }
    if (game_mode_running == MODE_MISSION_PLAY) {
        shown = CHAPTER_SHOWN_MISSION;
    }
    chapter_shown = shown;
    chapter_screen_state_set_inline(CHAPTER_SCREEN_CHANGE_LOADING);
    map_stages_start(map_current, map_next_stage);
    play_looks_reset(true);
    pad_notice_allowed_in_play = 1;
    install_waiting = 0;
    while (!(pads[player_pads[0]].pressed & (PAD_A | PAD_X)) &&
           !(pads[player_pads[0]].pressed & PAD_START)) {
        task_yield(1);
    }
    chapter_screen_state_set_inline(CHAPTER_SCREEN_CHANGE_FADING);
    // @hack redundant: install_waiting is already clear
    install_waiting = 0;
    do {
        task_yield(1);
    } while (chapter_screen_state);
    task_yield(1);
    pad_notice_allowed_in_play = 0;
    play_pads_init();
    hud_shown = 1;
    life_meter_reset();
    map_next = MAP_NONE;
    map_next_stage = STAGE_ID_NONE;
    map_state = MAP_STATE_STARTED;
    play_steps = 0;
    tasks_release_after_load();
    screen_tint_start(0, SCREEN_TINT_BLACK, MAP_CHANGE_FADE_STEPS, 0xff, 0, 0);
    screen_tint_fade_to(0, MAP_CHANGE_FADE_STEPS, 0);
    screen_tints_blend_mode = BLEND_MODE_ALPHA;
}

// use the map's default stage for STAGE_ID_NONE. the starting stage, stages the
// map keeps and any saved with the player must all fit in STAGES
void map_stages_start(unsigned short map, unsigned short stage)
{
    row_choices_reset();
    map_file = map_frame_flip_load();
    map_file_sections_resolve(map_sections, map_file);
    inventory_start(map_sections[MAP_SECTION_START]);
    room_stage_ids_load(map_sections[MAP_SECTION_SPACE]);
    player_files_load((MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS],
                      map_sections[MAP_SECTION_START]);
    events_load(map_sections[MAP_SECTION_EVENTS]);
    volumes_load(map_sections[MAP_SECTION_VOLUMES]);
    stream_areas_load(map_sections[MAP_SECTION_SPACE]);
    placements_group_data_load();
    unsigned short bound[STAGES];
    unsigned char count = space_kept_stages_collect(
        map_sections[MAP_SECTION_SPACE], bound, STAGES);
    for (unsigned char i = 0; i < count; i++) {
        stage_load_and_build_bound(map, bound[i]);
    }
    unsigned short first =
        stage == STAGE_ID_NONE
            ? (unsigned short)POINTER_AS_WORD(unsigned int,
                                              map_sections[MAP_SECTION_STAGE])
            : stage;
    stage_load_and_build(map, first);
    if (saved_game.player_kept == 1) {
        for (int i = 0; i < AREA_STAGES; i++) {
            unsigned short kept = saved_game.kept_area_stages[i];
            if (kept != STAGE_ID_NONE && first != kept) {
                int j;
                for (j = 0; j < count; j++) {
                    if (bound[j] == kept) {
                        break;
                    }
                }
                if (j >= count) {
                    stage_load_and_build(map, kept);
                }
            }
        }
        kept_files_load(map);
    }
    map_memory_restore_events(map_current);
    map_memory_restore_placements(
        map_current, (MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS]);
    player_start_place(true,
                       (MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS],
                       map_sections[MAP_SECTION_START]);
    stage_pieces_hide(first);
    // with music_up clear, this rooms_update starts no music for a mission
    if (game_mode_running == MODE_MISSION_PLAY) {
        music_up = 0;
    }
    rooms_update(ROOMS_UPDATE_CAMERA_AND_MUSIC);
    music_up = 1;
}

void stage_load_and_build(unsigned short map, unsigned short stage)
{
    int reserve = stage_reserve(stage);
    stage_files_queue(map, stage, reserve, map_sections[MAP_SECTION_SPACE],
                      map_sections[MAP_SECTION_PLACEMENTS],
                      map_sections[MAP_SECTION_EVENTS],
                      map_sections[MAP_SECTION_FAMILIES]);
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    file_blocks_keep_owner(stage);
    // @hack redundant: the first wait drained the queue
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    stage_build(map, stage, map_sections[MAP_SECTION_SPACE]);
    stage_rooms_take(stage, map_sections[MAP_SECTION_ROOMS]);
    stage_collision_rebuild(stage);
}

// bind the stage files and the map's unit families to the map
void stage_load_and_build_bound(unsigned short map, unsigned short stage)
{
    int reserve = stage_reserve(stage);
    const unsigned int *families = map_sections[MAP_SECTION_FAMILIES];
    file_list_clear(&load_list);
    load_list_add_placements(map_sections[MAP_SECTION_SPACE], stage, reserve,
                             map_sections[MAP_SECTION_PLACEMENTS],
                             map_sections[MAP_SECTION_EVENTS]);
    load_list_add_kinds(families, stage);
    load_queue_bound_list(map, stage);
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    file_blocks_keep_owner(stage);
    // @hack redundant: the first wait drained the queue
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    stage_build(map, stage, map_sections[MAP_SECTION_SPACE]);
    stage_rooms_take(stage, map_sections[MAP_SECTION_ROOMS]);
    stage_collision_rebuild(stage);
}

#ifdef NGB_ARM64
#define KEPT_OWNERS KEPT_BLOCKS // every kept file can change the owner
#else
#define KEPT_OWNERS 10
#endif

// reload and retain the saved blocks. consecutive files with the same owner
// share a load list
void kept_files_load(unsigned short map)
{
    unsigned short run_owner = FILE_KEY_NONE;
    if (!saved_game.player_kept) {
        return;
    }
    file_list_clear(&load_list);
    unsigned char count = 0;
    unsigned short owners[KEPT_OWNERS];
    for (int i = 0; i < KEPT_OWNERS; i++) {
        owners[i] = FILE_KEY_NONE;
    }
    for (int i = 0; i < KEPT_BLOCKS; i++) {
        unsigned short owner = saved_game.kept_blocks[i].owner;
        unsigned short file = saved_game.kept_blocks[i].file;
        if (owner < FILE_KEY_NONE && file < FILE_KEY_NONE) {
            if (run_owner >= FILE_KEY_NONE) {
                owners[count] = owner;
                run_owner = owner;
                count++;
            } else if (run_owner != owner) {
                load_queue_list_near_owner(map, run_owner);
#ifdef NGB_ARM64
                // a save can have more runs than the queue has requests, so
                // wait until it has one for the next run. clear load_list
                // after that, since other tasks fill it too
                while (load_queue.requests[load_queue.tail].state !=
                       LOAD_FREE) {
                    task_yield(1);
                }
#endif
                file_list_clear(&load_list);
                // @bug memory: on the xbox the eleventh run of files overwrites
                // the stack cookie after owners. the game exits when this
                // function returns
                owners[count] = owner;
                run_owner = owner;
                count++;
            }
            load_list_append(file);
        }
    }
    if (run_owner < FILE_KEY_NONE) {
        load_queue_list_near_owner(map, run_owner);
    }
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    for (int i = 0; i < KEPT_OWNERS; i++) {
        if (owners[i] < FILE_KEY_NONE) {
            file_blocks_keep_owner(owners[i]);
        }
    }
}

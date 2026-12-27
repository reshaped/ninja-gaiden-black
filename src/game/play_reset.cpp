#include <stdlib.h>
#include <string.h>
#include "ai/group.h"
#include "camera/water.h"
#include "character/info.h"
#include "character/player.h"
#include "character/vitals.h"
#include "contact/settle.h"
#include "contact/task.h"
#include "effect/run.h"
#include "effect/unit.h"
#include "effect/wind.h"
#include "event/actions.h"
#include "event/event.h"
#include "event/template.h"
#include "file/load.h"
#include "game/data_file.h"
#include "game/level.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/world.h"
#include "item/info.h"
#include "item/inventory.h"
#include "item/left.h"
#include "item/table.h"
#include "item/unit.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/camera_area.h"
#include "map/data.h"
#include "map/end.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/link.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/music.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/request.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "model/cloth.h"
#include "object/info.h"
#include "object/state.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/remove.h"
#include "unit/unit.h"

static inline void unit_looks_reset(unsigned char index)
{
    mark_trail_clear(index);
    units_cloths_reset(index);
    unit_kind_effects_restart(index);
}

// on success, set *after to the first operand. leave it unchanged on failure
static inline bool kind_script_command_find(int *script, int command,
                                            int **after)
{
    while (*script != KIND_SCRIPT_END) {
        if (*script++ == command) {
            *after = script;
            return true;
        }
    }
    return false;
}

InventoryEntry inventory_first_amounts[4] = {
#include "game/play_reset/inventory_first_amounts.inc"
};

unsigned short unread_446cd8[100] = {
#include "game/play_reset/unread_446cd8.inc"
};

unsigned char map_starting;

unsigned char level_stats_shown;

int level_step_limit;

unsigned char screen_spin_state;

unsigned char unread_d52cec;

unsigned char unread_d52e01;

unsigned char world_paused_before;

int music_override;

unsigned char unread_d52f2c;

unsigned char level_request;

unsigned char music_overriding;

unsigned short player_script_points; // unused

int event_music;

LEVEL_START_DATA level_start_data;

unsigned short level_current;

unsigned short player_items_pending[CHARACTER_SLOTS];

int unread_d69f58;

unsigned char unread_d69f5c;

unsigned char player_items_pending_state;

unsigned char load_cover_state;

unsigned char load_cover_request;

unsigned char screen_spin_request;

unsigned char ryu_request_script_allowed;

int defeats_at_level_start;

unsigned char unread_d6a128;

unsigned char pickup_notice_shown;

void play_state_reset(void)
{
    map_suspended = 0;
    map_next = saved_game.online_map < MAP_NONE ? saved_game.online_map
                                                : MAP_YASIKI_00;
    event_music = MUSIC_NONE;
    music_override = MUSIC_NONE;
    map_next_stage = STAGE_ID_NONE;
    map_entrance = 0;
    map_frame_maps[0] = MAP_NONE;
    map_frame_maps[1] = MAP_NONE;
    unread_d52b38 = 0xffff;
    unread_d52b3a = 0xffff;
    template_family_mask = 0;
    defeat_count = 0;
    map_updating = 0;
    camera_area_request.step = CAMERA_AREA_STEP_NONE;
    camera_area_request.unk_75 = 0;
    camera_area_request.command = 0;
    camera_area_commands = 0;
    camera_area_command_taken = 0;
    camera_pad_allowed = 1;
    ryu_request_script_allowed = 1;
    camera_areas_paused = 0;
    camera_areas_paused_before = 0;
    music_held = 0;
    music_held_before = 0;
    music_up = 1;
    event_music_held = 0;
    music_overriding = 0;
    kept_player_pose.kept = 0;
    puzzle_request = PUZZLE_NONE;
    player_files_pending = PLAYER_SET_NONE;
    map_request = MAP_REQUEST_NONE;
    save_request.used = 0;
    data_ids_sum_on = 0;
    stream_tests_on = 1;
    memset(pending_slots.slots, 0, sizeof(pending_slots.slots));
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        player_items_pending[i] = ITEM_NONE;
    }
    for (int i = 0; i < MAP_SECTIONS; i++) {
        map_sections[i] = 0;
    }
    player_slots_check_due = 0;
    player_items_pending_state = PENDING_ITEMS_DONE;
    load_cover_active = 0;
    mark_box_list = 0;
    for (int i = 0; i < CHARACTERS; i++) {
        character_drops[i].points = 0;
        character_drops[i].points_scale = 0.0F;
        character_drops[i].health = 0;
        character_drops[i].health_scale = 0.0F;
        character_drops[i].health_chance = 0.0F;
        character_drops[i].points_chance = 0.0F;
        character_drops[i].money_chance = 0.0F;
        character_drops[i].removed_at_once = 0;
        character_drops[i].fade_mode = 0;
    }
    unread_d52cec = 0;
    unread_d69f5c = 0;
    unread_d52f2c = 0;
    unread_d52e01 = 0;
    unread_d6a128 = 0;
    player_script_total = 0;
    player_script_points = 0;
    play_steps = 0;
    pad_notice_allowed_in_play = 0;
    world_paused_before = 0;
    scene_skipped = 0;
    map_pending = MAP_NONE;
    map_starting = 0;
    level_current = LEVEL_NONE;
    level_index = LEVEL_NONE;
    if (saved_game.online_map < MAP_NONE) {
        level_stats_shown = LEVEL_STATS_ASKED;
    } else {
        level_stats_shown =
            game_mode_running == MODE_MISSION_PLAY ? LEVEL_STATS_ASKED : 0;
    }
    scene_pending = SCENE_NONE;
    map_seen = MAP_NONE;
    player_control = 1;
    level_request = LEVEL_REQUEST_NONE;
    level_step_limit = 0;
    unread_d69f58 = 0;
    defeats_at_level_start = 0;
    level_start_data = 0;
    level_operand = 0;
    player_revive_steps = 0;
    load_cover_state = LOAD_COVER_NONE;
    load_cover_request = LOAD_COVER_REQUEST_NONE;
    play_over_kind = PLAY_OVER_KIND_DEFAULT;
    screen_spin_state = SCREEN_SPIN_NONE;
    screen_spin_request = SCREEN_SPIN_REQUEST_NONE;
    event_pad_pressed = 0;
    play_request = PLAY_REQUEST_NONE;
    install_waiting = 0;
    play_step_ran = 0;
}

void inventory_start(const unsigned int *commands)
{
    unsigned char kept = 0;
    bool added = false;
    saved_game.air = AIR_FULL;
    if (saved_game.player_set_chosen < PLAYER_SET_NONE) {
        saved_game.player_set = saved_game.player_set_chosen;
    }
    if (saved_game.player_kept != 0) {
        return;
    }
    for (int i = 0; i < INVENTORY_ENTRIES; i++) {
        InventoryEntry *entry = &saved_game.inventory[i];
        if (entry->item == ITEM_CLLCT && entry->count > 0) {
            kept = entry->count;
        }
        entry->item = 0;
        entry->count = 0;
    }
    const unsigned int *command = commands;
    if (command) {
        while (*command != START_COMMAND_END) {
            switch (*command++) {
            case START_COMMAND_PLAYER_SET: {
                unsigned char set = (unsigned char)*command++;
                if (saved_game.player_set_chosen >= PLAYER_SET_NONE) {
                    saved_game.player_set = set;
                }
                break;
            }
            case START_COMMAND_ITEM: {
                unsigned short item = (unsigned short)*command++;
                int amount = (int)*command++;
                inventory_add(unit_kind_remap(UNIT_ITEM, item), amount);
                added = true;
                break;
            }
            }
        }
    }
    if (!added) {
        for (int i = 0; i < INVENTORY_ENTRIES; i++) {
            unsigned short item =
                unit_kind_remap(UNIT_ITEM, inventory_first_amounts[i].item);
            if (item >= ITEM_NONE) {
                break;
            }
            saved_game.inventory[i].item = item;
            saved_game.inventory[i].count = inventory_first_amounts[i].count;
        }
    }
    if (kept > 0) {
        inventory_add(ITEM_CLLCT, kept);
    }
    watched_changed[WATCHED_INVENTORY] = 1;
}

void play_reset(void)
{
    if (character_infos[0].in_use) {
        player_state_save_with_map_in_frame(
            INSTALL_LIST_NONE, units[0].position, &units[0].matrices[0]);
        map_memory_save(map_current);
    }
    units_and_stages_reset();
    left_items_clear();
    map_space_reset();
    stream_reset();
    item_units_reset();
    objects_reset();
    effect_systems_end();
    fog_set_defaults();
    damage_guard = 0;
    item_hit_set = 0;
    pickup_notice_shown = 0;
    contact_clear();
    play_systems_reset();
    piece_matrices_reset();
    stage_signals_clear_unloaded();
    wind_reset();
    event_entry_selected = EVENT_ENTRY_NONE;
    model_camera_settings_index = 0;
    unread_d52cec = 0;
    unread_d69f5c = 0;
    unread_d52f2c = 0;
    unread_d52e01 = 0;
    unread_d6a128 = 0;
    camera_areas_paused = 0;
    camera_areas_paused_before = 0;
    music_held = 0;
    music_held_before = 0;
    music_up = 1;
    event_music_held = 0;
    music_overriding = 0;
    event_music = MUSIC_NONE;
    music_override = MUSIC_NONE;
    mark_box_list = 0;
    // @hack redundant: play_systems_reset already freed every group
    for (int i = 0; i < GROUPS; i++) {
        Group *group = group_for_id(i);
        if (group && group->state != GROUP_FREE) {
            group_release(i);
        }
    }
    load_queue_abort();
}

void play_looks_reset(bool restore)
{
    lighting_reset();
    channels_filtered = 0;
    channels_filter_set(0);
    camera_water_state();
    water_lighting_above = WATER_NONE;
    water_lighting_under = WATER_NONE;
    if (map_sections[MAP_SECTION_FOG]) {
        // @hack spelling: all four cases test water_fogs_blending identically.
        // the switch could be omitted
        switch (camera_water_state()) {
        case CAMERA_WATER_STAYED_ABOVE:
        case CAMERA_WATER_LEFT:
            if (water_fogs_blending == 1) {
                water_fogs_from[WATER_FOG_ABOVE] =
                    water_fogs_blended[WATER_FOG_ABOVE];
                water_fogs_from[WATER_FOG_UNDER] =
                    water_fogs_blended[WATER_FOG_UNDER];
                water_fogs_from[WATER_FOG_SURFACE] =
                    water_fogs_blended[WATER_FOG_SURFACE];
            }
            break;
        case CAMERA_WATER_ENTERED:
        case CAMERA_WATER_STAYED_UNDER:
            if (water_fogs_blending == 1) {
                water_fogs_from[WATER_FOG_ABOVE] =
                    water_fogs_blended[WATER_FOG_ABOVE];
                water_fogs_from[WATER_FOG_UNDER] =
                    water_fogs_blended[WATER_FOG_UNDER];
                water_fogs_from[WATER_FOG_SURFACE] =
                    water_fogs_blended[WATER_FOG_SURFACE];
            }
            break;
        }
        water_fog_indices[WATER_ABOVE][WATER_FOG_ABOVE] = WATER_NONE;
        water_fog_indices[WATER_ABOVE][WATER_FOG_UNDER] = WATER_NONE;
        water_fog_indices[WATER_ABOVE][WATER_FOG_SURFACE] = WATER_NONE;
        water_fog_indices[WATER_UNDER][WATER_FOG_ABOVE] = WATER_NONE;
        water_fog_indices[WATER_UNDER][WATER_FOG_UNDER] = WATER_NONE;
        water_fog_indices[WATER_UNDER][WATER_FOG_SURFACE] = WATER_NONE;
        water_fogs_blending = 0;
        water_fogs_blend_frame = 0;
        water_fogs_blend_frames = 0;
    }
    for (int i = 0; i < UNITS; i++) {
        unit_looks_reset(i);
    }
    if (restore) {
        play_effects_restore();
    }
}

void events_reset(void)
{
    for (int i = 0; i < EVENTS; i++) {
        Event *event = &events[i];
        event->state = EVENT_IDLE;
        event->runs = EVENT_RUNS_ENDLESS;
        event->saved_testing = 0;
        event->runs_done = 0;
        for (int j = 0; j < EVENT_STAGES; j++) {
            event->stages[j] = EVENT_STAGE_NONE;
        }
        event->action_steps = EVENT_STEPS_NONE;
        event->spent_steps = EVENT_STEPS_NONE;
        event->held_steps = 0;
        memset(event->selected, 0, sizeof(event->selected));
        event->count_group = GROUP_NO_ID;
        event->offset = 0;
        event->conditions = 0;
        event->actions = 0;
    }
}

void units_and_stages_reset(void)
{
    units_remove_all();
    for (int i = 0; i < STAGES; i++) {
        if (stages[i].used) {
            Stage *stage = &stages[i];
            stage_dispatch_end(stage, stage->id);
        }
    }
    world_models_release();
    for (int i = 0; i < UNITS; i++) {
        unit_reset(&units[i]);
    }
    for (int i = 0; i < CHARACTERS; i++) {
        character_info_reset(&character_infos[i]);
    }
    for (int i = 0; i < OBJECTS; i++) {
        ObjectInfo *info = &object_infos[i];
        info->used = 0;
        info->info_byte = 0;
        info->part_count = 0;
    }
    for (int i = 0; i < ITEM_RECORDS; i++) {
        item_info_clear(&item_infos[i]);
    }
    for (int i = 0; i < STAGES; i++) {
        stage_clear(&stages[i]);
    }
}

// choices for KIND_SCRIPT_RANDOM_HEALTH
#define RANDOM_HEALTHS 16

void player_script_setup_read(void)
{
    unsigned short healths[HEALTH_WORDS];
    unsigned short choices[RANDOM_HEALTHS];
    unsigned short points = 0;
    unsigned short total = 0;
    for (int j = 0; j < HEALTH_WORDS; j++) {
        healths[j] = HEALTH_UNUSED;
    }
    int *script = data_kind_script(units[0].kind);
    if (kind_script_command_find(script, KIND_SCRIPT_SETUP, &script)) {
        int command;
        while ((command = *script) != KIND_SCRIPT_END) {
            if (command == KIND_SCRIPT_SETUP || command == KIND_SCRIPT_ITEM) {
                break;
            }
            script++;
            switch (command) {
            case KIND_SCRIPT_HEALTH: {
                unsigned char word = (unsigned char)*script++;
                healths[word] = (unsigned short)*script++;
                break;
            }
            case KIND_SCRIPT_RANDOM_HEALTH: {
                unsigned char word = (unsigned char)*script++;
                unsigned char script_chapter = (unsigned char)*script++;
                // @hack spelling: unroll all 16 reads
                choices[0] = (unsigned short)*script++;
                choices[1] = (unsigned short)*script++;
                choices[2] = (unsigned short)*script++;
                choices[3] = (unsigned short)*script++;
                choices[4] = (unsigned short)*script++;
                choices[5] = (unsigned short)*script++;
                choices[6] = (unsigned short)*script++;
                choices[7] = (unsigned short)*script++;
                choices[8] = (unsigned short)*script++;
                choices[9] = (unsigned short)*script++;
                choices[10] = (unsigned short)*script++;
                choices[11] = (unsigned short)*script++;
                choices[12] = (unsigned short)*script++;
                choices[13] = (unsigned short)*script++;
                choices[14] = (unsigned short)*script++;
                choices[15] = (unsigned short)*script++;
                if (chapter == script_chapter || script_chapter == CHAPTERS) {
                    healths[word] = choices[rand() & (RANDOM_HEALTHS - 1)];
                }
                break;
            }
            case KIND_SCRIPT_POINTS: {
                // @hack spelling: extra copy through value on the way to points
                unsigned short value = (unsigned short)*script++;
                points = value;
                break;
            }
            }
        }
    }
    int i = 0;
    do {
        if (healths[i] != HEALTH_UNUSED) {
            total += healths[i];
        }
        i++;
    } while (i < HEALTH_WORDS);
    player_script_points = points;
    player_script_total = total;
}

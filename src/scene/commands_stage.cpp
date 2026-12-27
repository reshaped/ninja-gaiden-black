// scene command handlers from SCENE_COMMAND_STAGE_SIGNAL to SCENE_COMMAND_FOG

#include <stdlib.h>
#include <time.h>
#include "camera/rig.h"
#include "character/move.h"
#include "effect/request.h"
#include "file/rows.h"
#include "item/hand.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/placement.h"
#include "model/cloth.h"
#include "save/watched_totals.h"
#include "scene/command_codes.h"
#include "scene/commands.h"
#include "scene/list.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "system/main.h"
#include "unit/lookup.h"

// two of rand's numbers, the first in the high half: 0 to 0x7fff7fff
static inline int random_halves(void)
{
    int high = rand();
    int low = rand();
    // @hack redundant: a mask that clears nothing of the sum
    return ((high << 16) + low) & 0x7fffffff;
}

// seed rand with seed, or with the time for one below 0
static inline void random_seed(int seed)
{
    if (seed < 0) {
        seed = (int)time(0);
    }
    srand(seed);
}

struct SceneMoveClearCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    unsigned short move_class; // a MOVE_CLASS_, or 0
};

struct SceneSoundSpaceCommand {
    unsigned short code;
    unsigned short setting; // a SceneSoundSpace
    unsigned short reverb; // a preset, for SCENE_SOUND_SPACE_REVERB
    char pad_6[2];
    float distance; // for the two distances
};

struct SceneHandBringCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    unsigned short place; // of the character's hand
    unsigned short key; // the key of a move (item/hand.h)
    char pad_a[2];
};

struct SceneRandomSeedCommand {
    unsigned short code;
    unsigned short from; // a SceneRandomSeed, or any other
    int seed; // for SCENE_SEED_GIVEN
};

struct SceneRowChoiceCommand {
    unsigned short code;
    unsigned short choice; // a SceneRowChoice
    unsigned short load_kind; // a SceneLoadKind, for SCENE_ROW_CHOICE_KIND
    unsigned short value; // the unit's kind, or the stage
    unsigned short row;
    char pad_a[2];
};

int ripple_flatten_frame;

struct LightingState lighting_saved;

int scene_random_seed; // what SCENE_SEED_KEPT seeds rand with

float sound_max_distance;

float sound_min_distance;

void scene_command_stage_signal(unsigned short **at)
{
    unsigned short *command = *at;
    if (command[1] != 0) {
        stage_signal_raise(command[2], command[3]);
    } else {
        stage_signal_clear(command[2], command[3]);
    }
    *at = command + 4;
}

void scene_command_move_clear(SceneMoveClearCommand **at)
{
    SceneMoveClearCommand *command = *at;
    unit_move_clear(
        scene_unit_find(UNIT_CHARACTER, command->kind, command->number),
        command->move_class);
    *at = command + 1;
}

// use the default reverb without clearing channel filters
#define REVERB_DEFAULT_FILTERS_KEPT (-1)

void scene_command_sound_space(SceneSoundSpaceCommand **at)
{
    SceneSoundSpaceCommand *command = *at;
    switch (command->setting) {
    case SCENE_SOUND_SPACE_RESET:
        sound_min_distance = SOUND_MIN_DISTANCE_DEFAULT;
        sound_max_distance = SOUND_MAX_DISTANCE_DEFAULT;
        sound_reverb_set(REVERB_DEFAULT_FILTERS_KEPT);
        break;
    case SCENE_SOUND_SPACE_MIN_DISTANCE: {
        float distance = command->distance;
        if (distance < 0.0F) {
            distance = SOUND_MIN_DISTANCE_DEFAULT;
        }
        sound_min_distance = distance;
        break;
    }
    case SCENE_SOUND_SPACE_MAX_DISTANCE: {
        float distance = command->distance;
        if (distance < 0.0F) {
            distance = SOUND_MAX_DISTANCE_DEFAULT;
        }
        sound_max_distance = distance;
        break;
    }
    case SCENE_SOUND_SPACE_REVERB:
        sound_reverb_set(command->reverb);
        break;
    }
    *at = command + 1;
}

void scene_command_camera_shake(unsigned short **at)
{
    unsigned short *command = *at;
    camera_rig_shake(camera_system.current, command[1]);
    *at = command + 10;
}

void scene_command_time_start(unsigned short **at)
{
    unsigned short *command = *at;
    scene_units_reset();
    scene_time_start = system_state.vertical_blanks;
    *at = command + 2;
}

void scene_command_ripple_flatten(unsigned short **at)
{
    unsigned short *command = *at;
    if (command[1] == 0) {
        ripple_flatten_frame = system_state.frame_count;
    }
    *at = command + 2;
}

void scene_command_hand_bring(SceneHandBringCommand **at)
{
    SceneHandBringCommand *command = *at;
    int index = scene_unit_find(UNIT_CHARACTER, command->kind, command->number);
    if (index < UNITS) {
        character_hand_bring(index, command->place, command->key);
    }
    *at = command + 1;
}

void scene_command_cloths_hold(SceneUnitValueCommand **at)
{
    SceneUnitValueCommand *command = *at;
    if (command->load_kind != SCENE_EVERY_KIND) {
        unsigned short family = scene_kind_family(command->load_kind);
        if (family == UNIT_NO_FAMILY) {
            *at = command + 1;
            return;
        }
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            units_cloths_hold_set(index, command->value);
        }
    } else {
        units_cloths_hold_set(UNITS, command->value);
    }
    *at = command + 1;
}

void scene_command_random_seed(SceneRandomSeedCommand **at)
{
    SceneRandomSeedCommand *command = *at;
    if (command->from == SCENE_SEED_GIVEN) {
        scene_random_seed = random_halves();
        random_seed(command->seed);
    } else if (command->from == SCENE_SEED_KEPT) {
        random_seed(scene_random_seed);
    } else {
        scene_random_seed = random_halves();
        random_seed(random_halves());
    }
    system_state.frame_count = 0;
    *at = command + 1;
}

void scene_command_sound_bank(unsigned short **at)
{
    unsigned short *command = *at;
    scene_sound_bank_file = scene_sound_bank_files[scene_index][command[1]];
    *at = command + 2;
}

void scene_command_effect_setting(unsigned short **at)
{
    unsigned short *command = *at;
    switch (command[1]) {
    case SCENE_EFFECT_SETTING_SOUND:
        effect_settings_set(command[2], EFFECT_SETTINGS_SOUND, command[3]);
        break;
    case SCENE_EFFECT_SETTING_DECALS_AGE:
        effect_settings_set(command[2], EFFECT_SETTINGS_DECALS_AGE, command[3]);
        break;
    case SCENE_EFFECT_SETTING_SYURI_COPIES_ON:
        effect_settings_set(command[2], EFFECT_SETTINGS_SYURI_COPIES_ON,
                            command[3]);
        break;
    }
    *at = command + 4;
}

void scene_command_piece_shown(unsigned short **at)
{
    unsigned short *command = *at;
    stage_piece_shown_set(command[1], command[2], command[3]);
    *at = command + 4;
}

void scene_command_row_choice(SceneRowChoiceCommand **at)
{
    SceneRowChoiceCommand *command = *at;
    switch (command->choice) {
    case SCENE_ROW_CHOICE_KIND: {
        unsigned short family = scene_kind_family(command->load_kind);
        if (family != UNIT_NO_FAMILY) {
            kind_row_choice_set(family, unit_kind_remap(family, command->value),
                                command->row, 1);
        }
        break;
    }
    case SCENE_ROW_CHOICE_STAGE:
        stage_row_choice_set(command->value, command->row, 1);
        break;
    case SCENE_ROW_CHOICES_CLEAR:
        row_choices_clear();
        break;
    }
    *at = command + 1;
}

void scene_command_map_frame_flip(unsigned short **at)
{
    unsigned short *command = *at;
    map_frame_current ^= 1;
    map_current = map_frame_maps[map_frame_current];
    watched_changed[WATCHED_MAP] = 1;
    *at = command + 2;
}

void scene_command_map_memory(unsigned short **at)
{
    unsigned short *command = *at;
    if (command[1] == 0) {
        map_memory_save(map_current);
    } else {
        map_memory_restore_events(map_current);
        map_memory_restore_placements(
            map_current, (MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS]);
    }
    *at = command + 4;
}

void scene_command_lighting(unsigned short **at)
{
    unsigned short *command = *at;
    if (command[1] == 0) {
        LightingFile *file = (LightingFile *)scene_block(SCENE_BLOCK_LIGHTING);
        if (file) {
            lighting_load(file);
        }
    } else {
        lighting = lighting_saved;
        scene_lighting_loaded = 0;
    }
    *at = command + 2;
}

void scene_command_fog(unsigned short **at)
{
    unsigned short *command = *at;
    if (command[1] == 0) {
        FogFile *file = (FogFile *)scene_block(SCENE_BLOCK_FOG);
        if (file) {
            fog_load(file);
        }
    } else {
        fog_state = fog_state_saved;
        scene_fog_loaded = 0;
    }
    *at = command + 2;
}

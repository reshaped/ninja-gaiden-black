// scene commands from SCENE_COMMAND_MORPH_SCRIPT onward, and the record of the
// units that scene commands make

#include "camera/rig.h"
#include "character/info.h"
#include "character/vitals.h"
#include "effect/wind.h"
#include "event/actions.h"
#include "game/requests.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/carried.h"
#include "item/hand.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/music.h"
#include "math/vector.h"
#include "model/cloth.h"
#include "model/material_fade.h"
#include "model/morph.h"
#include "model/node.h"
#include "model/node_command.h"
#include "save/watched_totals.h"
#include "scene/command_codes.h"
#include "scene/commands.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "unit/lookup.h"
#include "unit/routine.h"
#include "unit/unit.h"

// a SCENE_BLOCK_MORPH_SCRIPTS
struct SceneMorphScripts {
    char magic[4];
    char pad_4[8];
    unsigned int count;
    unsigned int offsets[1]; // count script offsets relative to the block
};

struct SceneMorphScriptCommand {
    unsigned short code;
    unsigned short script; // its index in the block, or SCRIPTS_REMOVE
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    char pad_a[2];
};

struct SceneCharacterRoutineCommand {
    unsigned short code;
    unsigned short skip; // not 0 to do nothing
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short routine;
    // the routine's arguments
    unsigned short a;
    unsigned short b;
    unsigned short c;
    char pad_12[2];
};

struct SceneMorphPulseCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short mesh;
    unsigned short key;
    unsigned short weight;
    unsigned short rise; // in steps, as fall
    unsigned short fall;
    char pad_12[2];
};

struct SceneMusicFadeCommand {
    unsigned short code;
    char pad_2[2];
    int percent;
    int from; // a volume in percent, or FADE_FROM_CURRENT
    int frames;
};

struct SceneCharacterItemsCommand {
    unsigned short code;
    unsigned short mode; // a SceneCharacterItemsMode
    unsigned char shown;
    char pad_5;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
};

struct SceneHungItemsShownCommand {
    unsigned short code;
    unsigned short skip; // not 0 to do nothing
    unsigned char shown;
    char pad_5;
    unsigned short carrier_load_kind; // a SceneLoadKind
    unsigned short carrier_kind;
    unsigned short carrier_number;
    unsigned short item; // or SCENE_EVERY_KIND
    short unk_e[3];
};

struct SceneMaterialFadeCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short set;
    unsigned short coloring;
    unsigned short curve;
    unsigned short frames;
};

struct ScenePlacementsQueueCommand {
    unsigned short code;
    unsigned short stage;
    // each 1, or 0 to leave the family's units out
    unsigned short with_characters;
    unsigned short with_objects;
    unsigned short with_items;
    char pad_a[2];
};

struct ScenePartUsedCommand {
    unsigned short code;
    // 0 for the unit of number, and any other for each unit of its family and
    // kind that hangs from the carrier
    unsigned short hung;
    unsigned short carrier_load_kind; // a SceneLoadKind
    unsigned short carrier_kind;
    unsigned short carrier_number;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short part;
    char used;
    char pad_13;
};

struct SceneCameraWavesCommand {
    unsigned short code;
    unsigned short start; // WAVES_START, or any other to stop them
    // the rest as in CameraWaveSettings (camera/rig.h)
    int mask;
    int period;
    int steps;
    float amplitude;
    float scale_from;
    float scale_to;
    float jitter;
};

// the fields are those of WindSettings (effect/wind.h)
struct SceneWindCommand {
    unsigned short code;
    char pad_2[2];
    float strength;
    unsigned char gust_shape;
    unsigned char wave_shape;
    short gust_period_least;
    short gust_period_spread;
    short wave_period;
    float gust_amount_least;
    float gust_amount_spread;
    float wave_amount;
    short tilt;
    short turn;
    short tilt_swing;
    short tilt_period;
    short turn_swing;
    unsigned short turn_period;
    unsigned short blow_steps_least;
    unsigned short blow_steps_spread;
    short calm_steps_least;
    short calm_steps_spread;
};

struct SceneUnitRoutineCommand {
    unsigned short code;
    // 0 for the unit of number, and any other for each unit of its family and
    // kind that hangs from the carrier
    unsigned short hung;
    unsigned short carrier_load_kind; // a SceneLoadKind
    unsigned short carrier_kind;
    unsigned short carrier_number;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short routine;
    // the routine's arguments
    unsigned short a;
    unsigned short b;
    unsigned short c;
};

struct SceneUnitScaleCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    float scale;
};

struct SceneUnitPointSoundCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short point; // or SOUND_AT_POSITION
    char pad_a[2];
    int sound;
};

// for SCENE_COMMAND_CLOTH_NORMALS and SCENE_COMMAND_CLOTH_KEEP_ABOVE
struct SceneClothCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    short mesh; // below 0 for every mesh
    char cloth; // below 0 for every cloth
    unsigned char value;
};

struct SceneClothStiffnessCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    short part;
    char cloth; // in the ClothSet of the part's node
    char pad_b;
    float stiffness;
};

struct SceneSwingsKickCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short mesh; // the first of count meshes
    unsigned short count;
};

struct SceneMusicCommand {
    unsigned short code;
    unsigned short mode; // a SceneMusicMode
    int music; // or MUSIC_NONE
};

struct SceneShadeFadeCommand {
    unsigned short code;
    unsigned short mode; // a SceneShadeFadeMode
    int preset;
    unsigned int steps;
};

struct SceneDropChanceCommand {
    unsigned short code;
    unsigned short drop; // a SceneDropChance
    unsigned short kind;
    unsigned short number;
    float percent;
};

static inline bool scene_morph_scripts_are_valid(SceneMorphScripts *block)
{
    return block->magic[0] == 'M' && block->magic[1] == 'S' &&
           block->magic[2] == 'S' && block->magic[3] == 0;
}

// return null for an invalid block signature or script index
static inline MorphScript *scene_morph_script(SceneMorphScripts *block,
                                              unsigned int index)
{
    if (!scene_morph_scripts_are_valid(block)) {
        return 0;
    } else if (block->count <= index) {
        return 0;
    } else {
        return (MorphScript *)((char *)block + block->offsets[index]);
    }
}

#define SCRIPTS_REMOVE 0xffff // remove every morph script from this unit

void scene_command_morph_script(SceneMorphScriptCommand **at)
{
    SceneMorphScriptCommand *command = *at;
    unsigned short family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        // @bug memory: a failed lookup passes a pointer past the end of units
        // to the morph helpers
        int index = scene_unit_find(family, command->kind, command->number);
        unsigned short script = command->script;
        if (script != SCRIPTS_REMOVE) {
            // @bug memory: without a morph script block, scene_morph_script
            // reads the magic at address 0
            SceneMorphScripts *block =
                (SceneMorphScripts *)scene_block(SCENE_BLOCK_MORPH_SCRIPTS);
            unit_morph_script_add(&units[index],
                                  scene_morph_script(block, script));
        } else {
            unit_morph_scripts_remove(&units[index]);
        }
    }
    *at = command + 1;
}

void scene_command_character_routine(SceneCharacterRoutineCommand **at)
{
    SceneCharacterRoutineCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        // @bug memory: on a failed lookup, the family test reads past units.
        // a stray UNIT_CHARACTER there starts a routine on an invalid unit
        if (command->skip == 0 && units[index].family == UNIT_CHARACTER) {
            unit_routine_start(index, command->routine, command->a, command->b,
                               command->c);
        }
    }
    *at = command + 1;
}

void scene_command_morph_pulse(SceneMorphPulseCommand **at)
{
    SceneMorphPulseCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            unit_morph_pulse(&units[index], command->mesh, command->key,
                             command->weight, command->rise, command->fall);
        }
    }
    *at = command + 1;
}

void scene_command_rumble(unsigned short **at)
{
    unsigned short *command = *at;
    rumble_request_set(player_pads[0], command[1], command[2], RUMBLE_NO_OWNER,
                       0);
    *at = command + 4;
}

void scene_command_music_fade(SceneMusicFadeCommand **at)
{
    SceneMusicFadeCommand *command = *at;
    int from = command->from;
    if (from == FADE_FROM_CURRENT) {
        // @hack redundant: nothing reads terms, so sound_volume can take a
        // null output
        int terms[SOUND_TERMS];
        from = sound_volume(SOUND_KIND_MUSIC, music_playing, terms);
    }
    music_fade(command->percent, from, command->frames);
    *at = command + 1;
}

void scene_command_character_items(SceneCharacterItemsCommand **at)
{
    SceneCharacterItemsCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    // only a character has slot items
    if (family == UNIT_CHARACTER) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            switch (command->mode) {
            case SCENE_CHARACTER_ITEMS_FINISH:
                item_units_finish_all(ITEM_FINISH_UNKEPT_AND_EQUIP);
                break;
            case SCENE_CHARACTER_ITEMS_SHOWN: {
                CharacterInfo *info = &character_infos[units[index].record];
                for (int i = 0; i < CHARACTER_SLOTS; i++) {
                    unsigned short item = info->slot_items[i];
                    unsigned char number = info->slot_numbers[i];
                    // @hack spelling: ITEM_NONE is the largest unsigned short,
                    // so >= ITEM_NONE is equivalent to == ITEM_NONE
                    if (item >= ITEM_NONE) {
                        continue;
                    }
                    // HAND_NUMBER_ANY takes every unit of the item that hangs
                    // from the character
                    if (number != HAND_NUMBER_ANY) {
                        for (int j = 0; j < UNITS; j++) {
                            Unit *unit = &units[j];
                            if (unit->family == UNIT_ITEM &&
                                item == unit->kind && number == unit->number) {
                                units[j].shown = command->shown;
                                break;
                            }
                        }
                    } else {
                        int j = 0;
                        do {
                            Unit *unit = &units[j];
                            if (unit->family == UNIT_ITEM &&
                                item == unit->kind && index == unit->carrier) {
                                unit->shown = command->shown;
                            }
                            j++;
                        } while (j < UNITS);
                    }
                }
                break;
            }
            case SCENE_CHARACTER_ITEMS_EQUIP:
                character_items_equip(index);
                break;
            }
        }
    }
    *at = command + 1;
}

void scene_command_hung_items_shown(SceneHungItemsShownCommand **at)
{
    SceneHungItemsShownCommand *command = *at;
    unsigned short item = unit_kind_remap(UNIT_ITEM, command->item);
    int carrier =
        scene_unit_find(scene_kind_family(command->carrier_load_kind),
                        command->carrier_kind, command->carrier_number);
    if (command->skip == 0 && carrier < UNITS) {
        int i = 0;
        do {
            Unit *unit = &units[i];
            if (unit->family == UNIT_ITEM && carrier == unit->carrier &&
                (item == unit->kind || item == SCENE_EVERY_KIND)) {
                unit->shown = command->shown;
            }
            i++;
        } while (i < UNITS);
    }
    *at = command + 1;
}

void scene_command_material_fade(SceneMaterialFadeCommand **at)
{
    SceneMaterialFadeCommand *command = *at;
    int index = scene_unit_find(scene_kind_family(command->load_kind),
                                command->kind, command->number);
    if (index < UNITS) {
        material_fade_start(units[index].model, command->set, command->coloring,
                            command->curve, command->frames);
    }
    *at = command + 1;
}

void scene_command_music_hold(unsigned short **at)
{
    unsigned short *command = *at;
    scene_restores_sound = 0;
    if (command[1] == SCENE_MUSIC_HOLD_OVERRIDING) {
        music_overriding = 1;
    } else if (command[1] == SCENE_MUSIC_HOLD_EVENT) {
        event_music_held = 1;
    }
    *at = command + 4;
}

void scene_command_placements_queue(ScenePlacementsQueueCommand **at)
{
    ScenePlacementsQueueCommand *command = *at;
    stage_placements_queue_masked(command->stage, command->with_characters,
                                  command->with_objects, command->with_items);
    *at = command + 1;
}

void scene_command_part_used(ScenePartUsedCommand **at)
{
    ScenePartUsedCommand *command = *at;
    if (command->hung == 0) {
        int index = scene_unit_find(scene_kind_family(command->load_kind),
                                    command->kind, command->number);
        if (index < UNITS) {
            units[index].part_used[command->part] = command->used;
        }
    } else {
        int carrier =
            scene_unit_find(scene_kind_family(command->carrier_load_kind),
                            command->carrier_kind, command->carrier_number);
        if (carrier < UNITS) {
            unsigned char family = scene_kind_family(command->load_kind);
            int i = 0;
            do {
                // @bug logic: comparing command->kind without unit_kind_remap
                // misses stand-ins and leaves their part_used flags unchanged
                if (family == units[i].family &&
                    command->kind == units[i].kind &&
                    carrier == units[i].carrier) {
                    units[i].part_used[command->part] = command->used;
                }
                i++;
            } while (i < UNITS);
        }
    }
    *at = command + 1;
}

#define WAVES_START 0xffff

void scene_command_camera_waves(SceneCameraWavesCommand **at)
{
    SceneCameraWavesCommand *command = *at;
    if (command->start == WAVES_START) {
        CameraWaveSettings settings;
        settings.origin.x = 0.0F;
        settings.origin.y = 0.0F;
        settings.origin.z = 0.0F;
        settings.origin.w = 0.0F; // no origin
        settings.mask = command->mask;
        settings.period = command->period;
        settings.steps = command->steps;
        settings.amplitude = command->amplitude;
        settings.scale_from = command->scale_from;
        settings.scale_to = command->scale_to;
        settings.jitter = command->jitter;
        camera_rig_waves_set(camera_system.current, &settings);
    } else {
        camera_rig_waves_set(camera_system.current, 0);
    }
    *at = command + 1;
}

void scene_command_wind(SceneWindCommand **at)
{
    SceneWindCommand *command = *at;
    WindSettings settings;
    settings.strength = command->strength;
    settings.gust_shape = command->gust_shape;
    settings.wave_shape = command->wave_shape;
    settings.gust_period_least = command->gust_period_least;
    settings.gust_period_spread = command->gust_period_spread;
    settings.wave_period = command->wave_period;
    settings.gust_amount_least = command->gust_amount_least;
    settings.gust_amount_spread = command->gust_amount_spread;
    settings.wave_amount = command->wave_amount;
    settings.tilt = command->tilt;
    settings.turn = command->turn;
    settings.tilt_swing = command->tilt_swing;
    settings.tilt_period = command->tilt_period;
    settings.turn_swing = command->turn_swing;
    settings.turn_period = command->turn_period;
    settings.blow_steps_least = command->blow_steps_least;
    settings.blow_steps_spread = command->blow_steps_spread;
    settings.calm_steps_least = command->calm_steps_least;
    settings.calm_steps_spread = command->calm_steps_spread;
    wind_start(&settings);
    *at = command + 1;
}

void scene_command_unit_routine(SceneUnitRoutineCommand **at)
{
    SceneUnitRoutineCommand *command = *at;
    // @hack redundant: carrier_kind is remapped before scene_unit_find, though
    // its search could use the command's kind. only the loop below needs kind
    // remapped
    unsigned short kind =
        unit_kind_remap(scene_kind_family(command->load_kind), command->kind);
    unsigned short carrier_kind = unit_kind_remap(
        scene_kind_family(command->carrier_load_kind), command->carrier_kind);
    if (command->hung == 0) {
        unsigned char family = scene_kind_family(command->load_kind);
        if (family != UNIT_NO_FAMILY) {
            int index = scene_unit_find(family, kind, command->number);
            if (index < UNITS) {
                unit_routine_start(index, command->routine, command->a,
                                   command->b, command->c);
            }
        }
    } else {
        int carrier =
            scene_unit_find(scene_kind_family(command->carrier_load_kind),
                            carrier_kind, command->carrier_number);
        if (carrier < UNITS) {
            unsigned char family = scene_kind_family(command->load_kind);
            for (int i = 0; i < UNITS; i++) {
                Unit *unit = &units[i];
                if (family == unit->family && kind == unit->kind &&
                    carrier == unit->carrier) {
                    unit_routine_start(i, command->routine, command->a,
                                       command->b, command->c);
                }
            }
        }
    }
    *at = command + 1;
}

void scene_command_unit_grounding(SceneUnitValueCommand **at)
{
    SceneUnitValueCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            scene_unit_grounding[index] = (unsigned char)command->value;
        }
    }
    *at = command + 1;
}

void scene_command_unit_scale(SceneUnitScaleCommand **at)
{
    SceneUnitScaleCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            units[index].scale = command->scale;
        }
    }
    *at = command + 1;
}

#define SOUND_AT_POSITION 0xffff

void scene_command_unit_point_sound(SceneUnitPointSoundCommand **at)
{
    SceneUnitPointSoundCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            if (command->point != SOUND_AT_POSITION) {
                sound_start(command->sound, index, 0,
                            &units[index].points[command->point]);
            } else {
                sound_start(command->sound, index, 0,
                            &units[index].positions[0]);
            }
        }
    }
    *at = command + 1;
}

void scene_command_cloth_normals(SceneClothCommand **at)
{
    SceneClothCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            unit_cloth_normals_rebuild_set(&units[index], command->mesh,
                                           command->cloth, command->value);
        }
    }
    *at = command + 1;
}

void scene_command_cloth_keep_above(SceneClothCommand **at)
{
    SceneClothCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            unit_cloth_keep_above_set(&units[index], command->mesh,
                                      command->cloth, command->value);
        }
    }
    *at = command + 1;
}

static inline void part_cloth_stiffness_set(Unit *unit, short part, char cloth,
                                            float stiffness)
{
    if (unit->part_used[part]) {
        ClothSet *set = unit->part_nodes[part]->cloths;
        // @bug memory: only the upper bound is checked. a negative cloth index
        // writes stiffness before the start of set->cloths
        if (set && cloth < set->count) {
            set->cloths[cloth].stiffness = stiffness;
        }
    }
}

void scene_command_cloth_stiffness(SceneClothStiffnessCommand **at)
{
    SceneClothStiffnessCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            part_cloth_stiffness_set(&units[index], command->part,
                                     command->cloth, command->stiffness);
        }
    }
    *at = command + 1;
}

void scene_command_swings_kick(SceneSwingsKickCommand **at)
{
    SceneSwingsKickCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            unit_node_swings_kick(index, command->mesh, command->count);
        }
    }
    *at = command + 1;
}

void scene_command_music(SceneMusicCommand **at)
{
    SceneMusicCommand *command = *at;
    switch (command->mode) {
    case SCENE_MUSIC_EVENT_RELEASE:
        event_music_release();
        break;
    case SCENE_MUSIC_EVENT: {
        int music = command->music;
        if (event_music_held && music == event_music) {
            break;
        }
        event_music_held = 1;
        event_music = music;
        if (music_overriding) {
            break;
        }
        if (music != MUSIC_NONE) {
            music_play(music);
        } else {
            music_fade(100, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
        }
        break;
    }
    case SCENE_MUSIC_OVERRIDE_END:
        music_override_end();
        break;
    case SCENE_MUSIC_OVERRIDE_START:
        music_override_start(command->music);
        break;
    }
    *at = command + 1;
}

void scene_command_slot_items(unsigned short **at)
{
    unsigned short *command = *at;
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        scene_slot_items[i] = command[1 + i];
    }
    *at = command + 10;
}

void scene_command_shade_fade(SceneShadeFadeCommand **at)
{
    SceneShadeFadeCommand *command = *at;
    switch (command->mode) {
    case SCENE_SHADE_FADE_START: {
        int preset = command->preset;
        unsigned int steps = command->steps;
        if (steps < 1) {
            steps = 1;
        }
        screen_shade.scene_fade.preset = preset;
        screen_shade.scene_fade.length = steps;
        screen_shade.scene_fade.left = steps;
        screen_shade.scene_fade.start = screen_shade.scene_fade.current;
        scene_shade_fades++;
        break;
    }
    case SCENE_SHADE_FADE_END:
        scene_shade_fades--;
        break;
    case SCENE_SHADE_FADE_START_UNCOUNTED: {
        int preset = command->preset;
        unsigned int steps = command->steps;
        if (steps < 1) {
            steps = 1;
        }
        screen_shade.scene_fade.preset = preset;
        screen_shade.scene_fade.length = steps;
        screen_shade.scene_fade.left = steps;
        screen_shade.scene_fade.start = screen_shade.scene_fade.current;
        break;
    }
    }
    *at = command + 1;
}

void scene_command_drop_chance(SceneDropChanceCommand **at)
{
    SceneDropChanceCommand *command = *at;
    unsigned char index =
        scene_unit_find(UNIT_CHARACTER, command->kind, command->number);
    if (index < UNITS) {
        switch (command->drop) {
        case SCENE_DROP_CHANCE_POINTS:
            unit_health_drop_chance_set(index, 0.0F);
            unit_points_drop_chance_set(index, command->percent * 0.01F);
            unit_money_drop_chance_set(index, 0.0F);
            break;
        case SCENE_DROP_CHANCE_HEALTH:
            unit_health_drop_chance_set(index, command->percent * 0.01F);
            unit_points_drop_chance_set(index, 0.0F);
            unit_money_drop_chance_set(index, 0.0F);
            break;
        case SCENE_DROP_CHANCE_MONEY:
            unit_health_drop_chance_set(index, 0.0F);
            unit_points_drop_chance_set(index, 0.0F);
            unit_money_drop_chance_set(index, command->percent * 0.01F);
            break;
        }
    }
    *at = command + 1;
}

void scene_command_damage_guard(unsigned short **at)
{
    unsigned short *command = *at;
    unsigned char guard = DAMAGE_GUARD_NONE;
    switch (command[1]) {
    // @hack redundant: a case that sets the guard it holds already
    case DAMAGE_GUARD_NONE:
        guard = DAMAGE_GUARD_NONE;
        break;
    case DAMAGE_GUARD_ALL:
        guard = DAMAGE_GUARD_ALL;
        break;
    case DAMAGE_GUARD_RYU:
        guard = DAMAGE_GUARD_RYU;
        break;
    }
    damage_guard = guard;
    *at = command + 2;
}

void scene_command_character_points(SceneUnitValueCommand **at)
{
    SceneUnitValueCommand *command = *at;
    // @hack spelling: UNIT_NO_FAMILY is tested before the search and
    // UNIT_CHARACTER after it, though one UNIT_CHARACTER test before the search
    // would cover both
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        unsigned char index =
            scene_unit_find(family, command->kind, command->number);
        if (index < UNITS && family == UNIT_CHARACTER) {
            character_infos[units[index].record].points = command->value;
        }
    }
    watched_changed[WATCHED_PLAYER_POINTS] = 1;
    *at = command + 1;
}

void scene_made_unit_add(unsigned short family, unsigned short kind,
                         unsigned short number)
{
    for (int i = 0; i < SCENE_MADE_UNITS; i++) {
        if (scene_made_units[i].family == UNIT_NO_FAMILY) {
            scene_made_units[i].family = family;
            scene_made_units[i].kind = kind;
            scene_made_units[i].number = number;
            return;
        }
    }
}

void scene_made_unit_remove(unsigned short family, unsigned short kind,
                            unsigned short number)
{
    for (int i = 0; i < SCENE_MADE_UNITS; i++) {
        if (family == scene_made_units[i].family &&
            kind == scene_made_units[i].kind &&
            number == scene_made_units[i].number) {
            scene_made_units[i].family = UNIT_NO_FAMILY;
            scene_made_units[i].kind = 0;
            scene_made_units[i].number = 0;
            return;
        }
    }
}

// the scene's commands from SCENE_COMMAND_SOUND to SCENE_COMMAND_UNIT_SOUND.
// most act on one unit, and the rest on the sound, the lights or the place

#include "ai/staged_program.h"
#include "character/info.h"
#include "character/look.h"
#include "contact/task.h"
#include "effect/request.h"
#include "effect/unit.h"
#include "item/hand.h"
#include "item/request.h"
#include "lighting/light_fade.h"
#include "lighting/lighting.h"
#include "map/switch.h"
#include "math/vector.h"
#include "model/cloth.h"
#include "model/morph.h"
#include "save/watched_totals.h"
#include "scene/command_codes.h"
#include "scene/commands.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "unit/lookup.h"
#include "unit/unit.h"

struct SceneSoundCommand {
    unsigned short code;
    unsigned short kind; // a SceneSoundKind
    // 0 to start sound, any other to stop. SCENE_SOUND_STOP_ALL takes only 1
    unsigned short stop;
    char pad_6[2];
    int sound;
};

struct SceneHandSetCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    unsigned short place; // of the character's hand
    unsigned short item;
    unsigned short item_number; // 0 for a unit the character carries
};

struct SceneEffectRequestCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short effect; // an EFFECT_ kind
    unsigned short on;
    union {
        // the second unit, for the effects that take one
        struct {
            unsigned short load_kind; // a SceneLoadKind
            unsigned short kind;
            unsigned short number;
        } other;
        unsigned short data[4]; // effect_request's data, for some others
    };
};

struct SceneItemBringCommand {
    unsigned short code;
    unsigned short item;
    unsigned char number;
    unsigned char key; // the key of a move (item/hand.h)
    unsigned char side;
    char pad_7;
};

struct SceneItemHangCommand {
    unsigned short code;
    unsigned short item;
    unsigned char number;
    unsigned char in_place;
    unsigned short carrier_kind;
    unsigned char carrier_load_kind; // a SceneLoadKind
    unsigned char carrier_number;
    // unk_a and unk_c go to the request, where nothing reads them
    unsigned char unk_a;
    char pad_b;
    unsigned short unk_c;
    char pad_e[2];
    float position[3];
    float degrees[3];
};

struct SceneItemPlaceCommand {
    unsigned short code;
    unsigned short item;
    unsigned char number;
    unsigned char mode; // an ItemPlaceMode
    // odd ItemPlaceMode values place the item relative to this unit's part
    unsigned short space_kind;
    unsigned char space_load_kind; // a SceneLoadKind
    unsigned char space_number;
    unsigned char space_part;
    char pad_b;
    float speed;
    float position[3];
    float degrees[3];
};

struct SceneStagedProgramCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    short unk_6;
    unsigned short program;
    unsigned short entry; // the label the program starts from
    int unk_c;
};

struct SceneCharacterHealthCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short health;
    unsigned short word; // which of the HEALTH_WORDS
};

struct SceneLightDirectionCommand {
    unsigned short code;
    char pad_2[2];
    int tilt;
    int turn;
};

struct SceneMorphsSelectCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short mesh;
    unsigned short key;
    unsigned short weight;
    unsigned short time;
    float value;
};

#define FADE_PATH_LIGHTS 12
#define FADE_PATH_END 0xff

struct SceneLightFadesCommand {
    unsigned short code;
    unsigned short unk_2; // tested, but every value does the same
    unsigned short group;
    unsigned short other; // the light to fade into, by its index in the list
    unsigned short steps;
    char pad_a[2];
    // the light's path (lighting/light_fade.h), ended by FADE_PATH_END
    unsigned char path[FADE_PATH_LIGHTS];
};

struct ScenePlaceCommand {
    unsigned short code;
    unsigned short mode; // a ScenePlaceMode
    unsigned short map;
    unsigned short stage;
    // each 1, or 0 to leave the family's units out
    unsigned char with_characters;
    unsigned char with_objects;
    unsigned char with_items;
    char pad_b;
    int reserve; // the stage's, in bytes, for the _RESERVE modes
};

struct SceneLookSlideCommand {
    unsigned short code;
    unsigned short kind;
    unsigned short number;
    unsigned char look; // which of the character's PART_LOOKS
    unsigned char on; // 0 to have the look follow again
    float from[3];
    float to[3];
    float time;
};

struct SceneItemTurnCommand {
    unsigned short code;
    unsigned short item;
    unsigned short number;
    char pad_6[2];
    float degrees[3];
};

struct SceneContactCommand {
    unsigned short code;
    unsigned short pass; // a SceneContactPass
    unsigned short load_kind; // a SceneLoadKind, or SCENE_EVERY_KIND
    unsigned short kind;
    unsigned short number;
    unsigned char on;
    char pad_b;
};

struct SceneUnitSoundCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    int sound;
};

void scene_command_sound(SceneSoundCommand **at)
{
    SceneSoundCommand *command = *at;
    switch (command->kind) {
    case SCENE_SOUND_CHANNEL:
        if (command->stop == 0) {
            sound_start_unplaced(command->sound);
        } else {
            channels_stop(CHANNELS_ALL);
        }
        break;
    case SCENE_SOUND_STREAM:
        if (command->stop == 0) {
            sound_start_unplaced(command->sound);
        } else {
            stream_sounds_end(0);
        }
        break;
    case SCENE_SOUND_MUSIC:
        if (command->stop == 0) {
            music_play(command->sound);
        } else {
            music_stop();
        }
        break;
    case SCENE_SOUND_STOP_ALL:
        if (command->stop == 1) {
            sound_stop_all();
        }
        break;
    }
    *at = command + 1;
}

void scene_command_hand_set(SceneHandSetCommand **at)
{
    SceneHandSetCommand *command = *at;
    unsigned short item = unit_kind_remap(UNIT_ITEM, command->item);
    int owner = scene_unit_find(UNIT_CHARACTER, command->kind, command->number);
    if (owner < UNITS) {
        if (command->item_number == 0) {
            character_hand_set(item, owner, command->place);
        } else {
            character_hand_set_numbered(item, command->item_number, owner,
                                        command->place);
        }
    }
    *at = command + 1;
}

void scene_command_effect_request(SceneEffectRequestCommand **at)
{
    SceneEffectRequestCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            switch (command->effect) {
            case 0x0:
            case 0x1:
            case EFFECT_HIT: {
                unsigned char other_family =
                    scene_kind_family(command->other.load_kind);
                if (other_family == UNIT_NO_FAMILY) {
                    break;
                }
                int other = scene_unit_find(other_family, command->other.kind,
                                            command->other.number);
                if (other >= UNITS) {
                    break;
                }
                effect_request(command->effect, &units[index], &units[other],
                               command->on);
                break;
            }
            case EFFECT_LIT_ARCS:
            case EFFECT_SKINNED_PASS:
            case EFFECT_TANK:
            case EFFECT_HELI:
                effect_request(command->effect, &units[index], command->data,
                               command->on);
                break;
            case EFFECT_KOKU: {
                int zero = 0;
                effect_request(command->effect, &units[index], &zero,
                               command->on);
                break;
            }
            default:
                effect_request(command->effect, &units[index], 0, command->on);
                break;
            }
        }
    }
    *at = command + 1;
}

void scene_command_item_bring(SceneItemBringCommand **at)
{
    SceneItemBringCommand *command = *at;
    // @bug logic: the item is passed without unit_kind_remap. for an item with
    // a stand-in, item_unit_bring_numbered finds no unit, and makes one of the
    // command's item
    item_unit_bring_numbered(command->key, command->number, command->side,
                             command->item);
    *at = command + 1;
}

void scene_command_item_hang(SceneItemHangCommand **at)
{
    SceneItemHangCommand *command = *at;
    ItemHangRequest request;
    unsigned short item = unit_kind_remap(UNIT_ITEM, command->item);
    // @hack spelling: the request is filled in no particular order, not in
    // ItemHangRequest field order
    request.carrier_family = scene_kind_family(command->carrier_load_kind);
    request.item = item;
    // @bug logic: the carrier's kind is stored without unit_kind_remap. for a
    // kind with a stand-in, item_request_hang finds no carrier, and hangs
    // nothing
    request.carrier_kind = command->carrier_kind;
    request.number = command->number;
    request.in_place = command->in_place;
    request.unk_a = command->unk_c;
    request.carrier_number = command->carrier_number;
    request.unk_8 = command->unk_a;
    point_set(&request.position, command->position[0], command->position[1],
              command->position[2]);
    request.degrees[0] = command->degrees[0];
    request.degrees[1] = command->degrees[1];
    request.degrees[2] = command->degrees[2];
    item_request_hang(&request);
    *at = command + 1;
}

void scene_command_item_place(SceneItemPlaceCommand **at)
{
    SceneItemPlaceCommand *command = *at;
    ItemPlaceRequest request;
    unsigned char space_family = scene_kind_family(command->space_load_kind);
    // @hack spelling: mode is stored first, not at its place in
    // ItemPlaceRequest field order
    request.mode = command->mode;
    // @bug logic: the item and the space unit's kind are stored without
    // unit_kind_remap. for either with a stand-in, item_request_place finds no
    // unit, and places nothing
    request.item = command->item;
    request.number = command->number;
    request.space_kind = command->space_kind;
    request.space_family = space_family;
    request.space_number = command->space_number;
    request.space_part = command->space_part;
    point_set(&request.position, command->position[0], command->position[1],
              command->position[2]);
    request.speed = command->speed;
    request.degrees[0] = command->degrees[0];
    request.degrees[1] = command->degrees[1];
    request.degrees[2] = command->degrees[2];
    item_request_place(&request);
    *at = command + 1;
}

void scene_command_staged_program(SceneStagedProgramCommand **at)
{
    SceneStagedProgramCommand *command = *at;
    SceneStagedPrograms *programs =
        (SceneStagedPrograms *)scene_block(SCENE_BLOCK_STAGED_PROGRAMS);
    if (programs) {
        int index =
            scene_unit_find(UNIT_CHARACTER, command->kind, command->number);
        if (index < UNITS) {
            // @hack spelling: programs->points is copied to a local before
            // staged_program_start, though staged_program_points_set can read
            // it after the start
            Vector *points = programs->points;
            staged_program_start(index, command->entry,
                                 programs->labels[command->program]);
            staged_program_points_set(index, points);
        }
    }
    *at = command + 1;
}

void scene_command_character_health(SceneCharacterHealthCommand **at)
{
    SceneCharacterHealthCommand *command = *at;
    // @hack spelling: UNIT_NO_FAMILY is tested before the search and
    // UNIT_CHARACTER after it, though one UNIT_CHARACTER test before the search
    // covers both
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS && family == UNIT_CHARACTER) {
            if (command->word == 0) {
                character_infos[units[index].record].health_total =
                    command->health;
                character_infos[units[index].record].health[0] =
                    command->health;
            } else if (command->word < HEALTH_WORDS) {
                character_infos[units[index].record].health[command->word] =
                    command->health;
            }
        }
    }
    // @bug logic: this marks WATCHED_PLAYER_HEALTH_TOTAL but misses
    // WATCHED_PLAYER_HEALTH. if the sum of the player's health words changes,
    // watched_totals_check detects a mismatch and mode_play_step requests
    // RESTART_FROM_NONE
    watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
    *at = command + 1;
}

void scene_command_light_direction(SceneLightDirectionCommand **at)
{
    SceneLightDirectionCommand *command = *at;
    light_view_direction_set(command->tilt, command->turn);
    *at = command + 1;
}

void scene_command_morphs_select(SceneMorphsSelectCommand **at)
{
    SceneMorphsSelectCommand *command = *at;
    unsigned char family = scene_kind_family(command->load_kind);
    if (family != UNIT_NO_FAMILY) {
        int index = scene_unit_find(family, command->kind, command->number);
        if (index < UNITS) {
            model_morphs_select(units[index].model, command->mesh, command->key,
                                command->weight, command->value, command->time);
        }
    }
    *at = command + 1;
}

void scene_command_light_fades(SceneLightFadesCommand **at)
{
    SceneLightFadesCommand *command = *at;
    int path[FADE_PATH_LIGHTS + 1];
    path[FADE_PATH_LIGHTS] = LIGHT_PATH_END;
    for (int i = 0; i < FADE_PATH_LIGHTS; i++) {
        unsigned char light = command->path[i];
        if (light != FADE_PATH_END) {
            path[i] = light;
        } else {
            path[i] = LIGHT_PATH_END;
        }
    }
    // @hack redundant: both branches make the same light_fades_start call
    if (command->unk_2 == 0) {
        light_fades_start(command->group, path, command->other, command->steps);
    } else {
        light_fades_start(command->group, path, command->other, command->steps);
    }
    *at = command + 1;
}

void scene_command_place(ScenePlaceCommand **at)
{
    ScenePlaceCommand *command = *at;
    switch (command->mode) {
    case SCENE_PLACE_PRELOAD:
        preload_request_set_file_reserve(
            scene_current, command->map, command->stage,
            command->with_characters, command->with_objects,
            command->with_items);
        break;
    case SCENE_PLACE_SWITCH:
        map_switch_for_scene(command->map, command->stage,
                             command->with_characters, command->with_objects,
                             command->with_items, STAGE_FILE_RESERVE);
        break;
    case SCENE_PLACE_PRELOAD_RESERVE:
        preload_request_set(scene_current, command->map, command->stage,
                            command->with_characters, command->with_objects,
                            command->with_items, command->reserve);
        break;
    case SCENE_PLACE_SWITCH_RESERVE:
        map_switch_for_scene(command->map, command->stage,
                             command->with_characters, command->with_objects,
                             command->with_items, command->reserve);
        break;
    }
    *at = command + 1;
}

void scene_command_look_slide(SceneLookSlideCommand **at)
{
    SceneLookSlideCommand *command = *at;
    int index = scene_unit_find(UNIT_CHARACTER, command->kind, command->number);
    if (index < UNITS) {
        if (!command->on) {
            part_looks[units[index].record][command->look].mode = LOOK_FOLLOW;
        } else {
            Vector from;
            Vector to;
            vector_set_xyz(&from, command->from[0], command->from[1],
                           command->from[2]);
            vector_set_xyz(&to, command->to[0], command->to[1], command->to[2]);
            float time = command->time;
            PartLook *look = &part_looks[units[index].record][command->look];
            vector_copy3((Vector *)look->slide_from, &from);
            vector_copy3((Vector *)look->slide_to, &to);
            look->slide_time = time;
            look->slide_left = time;
            look->mode = LOOK_SLIDE;
        }
    }
    *at = command + 1;
}

void scene_command_cloths_reset(SceneUnitCommand **at)
{
    SceneUnitCommand *command = *at;
    int index;
    if (command->load_kind != SCENE_EVERY_KIND) {
        unsigned short family = scene_kind_family(command->load_kind);
        if (family == UNIT_NO_FAMILY) {
            goto next;
        }
        index = scene_unit_find(family, command->kind, command->number);
        if (index >= UNITS) {
            goto next;
        }
    } else {
        index = UNITS;
    }
    units_cloths_reset(index);
    if (index == UNITS) {
        units_morph_springs_start();
    } else {
        unit_morph_springs_start(&units[index]);
    }
next:
    *at = command + 1;
}

void scene_command_kind_effects_restart(SceneUnitCommand **at)
{
    SceneUnitCommand *command = *at;
    int index;
    if (command->load_kind != SCENE_EVERY_KIND) {
        unsigned short family = scene_kind_family(command->load_kind);
        if (family == UNIT_NO_FAMILY) {
            goto next;
        }
        index = scene_unit_find(family, command->kind, command->number);
        if (index >= UNITS) {
            goto next;
        }
    } else {
        index = UNITS;
    }
    unit_kind_effects_restart(index);
next:
    *at = command + 1;
}

void scene_command_item_turn(SceneItemTurnCommand **at)
{
    SceneItemTurnCommand *command = *at;
    float degrees[3];
    degrees[0] = command->degrees[0];
    degrees[1] = command->degrees[1];
    degrees[2] = command->degrees[2];
    // @bug logic: the item is passed without unit_kind_remap. for an item with
    // a stand-in, item_request_turn finds no unit, and turns nothing
    item_request_turn(command->item, command->number, degrees);
    *at = command + 1;
}

void scene_command_unit_casts_shadow(SceneUnitValueCommand **at)
{
    SceneUnitValueCommand *command = *at;
    unsigned short index = scene_unit_find(
        scene_kind_family(command->load_kind), command->kind, command->number);
    if (index < UNITS) {
        units[index].casts_shadow = command->value;
    }
    *at = command + 1;
}

void scene_command_contact(SceneContactCommand **at)
{
    SceneContactCommand *command = *at;
    if (command->load_kind == SCENE_EVERY_KIND) {
        if (command->pass == SCENE_CONTACT_STRIKE ||
            command->pass == SCENE_CONTACT_ALL) {
            if (command->on) {
                unit_contact_off &= ~CONTACT_OFF_STRIKE;
            } else {
                unit_contact_off |= CONTACT_OFF_STRIKE;
            }
        }
        if (command->pass == SCENE_CONTACT_PUSH ||
            command->pass == SCENE_CONTACT_ALL) {
            if (command->on) {
                unit_contact_off &= ~CONTACT_OFF_PUSH;
            } else {
                unit_contact_off |= CONTACT_OFF_PUSH;
            }
        }
        if (command->pass == SCENE_CONTACT_SETTLE ||
            command->pass == SCENE_CONTACT_ALL) {
            if (command->on) {
                unit_contact_off &= ~CONTACT_OFF_SETTLE;
            } else {
                unit_contact_off |= CONTACT_OFF_SETTLE;
            }
        }
    } else {
        int family = scene_kind_family(command->load_kind);
        // @hack redundant: the index cast to unsigned short
        if ((unsigned short)scene_unit_find(family, command->kind,
                                            command->number) < UNITS) {
            // @bug logic: these switches use the original kind.
            // contact_switches_apply cannot match them to a replacement unit
            if (command->pass == SCENE_CONTACT_STRIKE ||
                command->pass == SCENE_CONTACT_ALL) {
                contact_switch_set_strike(family, command->kind,
                                          command->number, command->on);
            }
            if (command->pass == SCENE_CONTACT_PUSH ||
                command->pass == SCENE_CONTACT_ALL) {
                contact_switch_set_push(family, command->kind, command->number,
                                        command->on);
            }
            if (command->pass == SCENE_CONTACT_SETTLE ||
                command->pass == SCENE_CONTACT_ALL) {
                contact_switch_set_settle(family, command->kind,
                                          command->number, command->on);
            }
        }
    }
    *at = command + 1;
}

void scene_command_unit_sound(SceneUnitSoundCommand **at)
{
    SceneUnitSoundCommand *command = *at;
    int index = scene_unit_find(scene_kind_family(command->load_kind),
                                command->kind, command->number);
    if (index < UNITS) {
        sound_start(command->sound, index, 0, &units[index].positions[0]);
    }
    *at = command + 1;
}

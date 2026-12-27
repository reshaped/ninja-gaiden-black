#ifdef NGB_ARM64
#include "motion_bindings.h"
#endif
#include "camera/rig.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "collision/mesh.h"
#include "effect/afterimage.h"
#include "game/boot.h"
#include "game/frame.h"
#include "game/world.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/carried.h"
#include "item/drop.h"
#include "item/file.h"
#include "item/hand.h"
#include "item/unit.h"
#include "map/volume.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material_fade.h"
#include "model/morph.h"
#include "motion/motion.h"
#include "motion/turn.h"
#include "object/object.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "sound/play.h"
#include "sound/table.h"
#include "system/compiler.h"
#include "unit/routine.h"
#include "unit/unit.h"

// why motion_commands_run stopped
#define COMMANDS_GO_ON 0 // for a MOTION_COMMAND_WAIT, or at the end
#define COMMANDS_LOOPED 1 // at MOTION_COMMAND_LOOP_END's jump back
#define COMMANDS_AWAIT_BLEND 2 // for the blend the motion started with

#define COMMAND_LIST_END (-1)
#define MOVE_DUE_UNREAD 0x4 // a bit of Unit.move_due that nothing reads

// the units that run a command. others pass over it
#define COMMAND_FOR_ALL 0
#define COMMAND_FOR_CHARACTERS 1
#define COMMAND_FOR_ITEMS 2
#define COMMAND_FOR_OBJECTS 3

struct MotionCommandInfo {
    unsigned short code;
    unsigned char length; // the words after the code
    unsigned char runs_for; // a COMMAND_FOR_ value
};

struct WordAndCursor {
    short *word;
    short **cursor;
};

void motion_start(void);
short *motion_commands_find(unsigned short number, unsigned char unit);
unsigned char motion_commands_run(void);
void motion_sound_play(int part, int sound);
void motion_commands_skip_others(short **cursor);

MotionCommandInfo motion_command_infos[MOTION_COMMANDS] = {
#include "motion/commands/motion_command_infos.inc"
};

unsigned char motion_current_index;

Unit *motion_current_unit;

unsigned char motion_mark;

CharacterInfo *motion_current_info;

Motion *motion_current;

void motion_advance(void)
{
    if (!motion_current_unit->motion_request && !motion_current->restart) {
        if (motion_current_unit->motion_state != UNIT_MOTION_ENDED) {
            motion_current->steps++;
            motion_current->step = motion_current_unit->motion_rate *
                                   motion_current->rate * frame_step;
            if (motion_current->blend_left == 0) {
                motion_current->clock += motion_current->step;
            }
        }
        return;
    }
    motion_current->request = motion_current_unit->motion_request;
    motion_current_unit->motion_request = 0;
    motion_current->restart = 0;
    motion_start();
}

// default limit for turn 0 at motion start
#define TURN_LIMIT_DEFAULT 0
#define TURN_LIMIT_OBJECT_OR_ITEM 1 // for a look at one

// assign turn 0 to the first TurnLimit part, preserving any active angles.
// clear all other assignments
void motion_turns_reset(void)
{
    Unit *unit = motion_current_unit;
    char part = MOTION_PART_NONE;
    if (unit->family == UNIT_CHARACTER) {
        ModelFile *file = unit->file;
        if (file) {
            TurnLimit *limits =
                (TurnLimit *)pack_entry(&file->pack, UNIT_OWN_FILE_TURN_LIMITS);
            if (limits) {
                part = limits->part;
            }
        }
    }
    if (part < 0) {
        for (int i = 0; i < MOTION_TURNS; i++) {
            motion_current->turns[i].part = MOTION_PART_NONE;
            motion_current->turns[i].state = MOTION_TURN_START;
        }
        return;
    }
    CharacterInfo *info = motion_current_info;
    if (info->look.kind == LOOK_NOTHING) {
        motion_current->turns[0].state = MOTION_TURN_AHEAD;
        if (motion_current->turns[0].part == MOTION_PART_NONE) {
            motion_current->turns[0].tilt = 0;
            motion_current->turns[0].turn = 0;
            motion_current->turns[0].swing = 0;
            motion_current->turns[0].rate = 0;
        }
        motion_current->turns[0].limit = TURN_LIMIT_DEFAULT;
    } else {
        motion_current->turns[0].state =
            motion_current->turns[0].part == MOTION_PART_NONE
                ? MOTION_TURN_START
                : MOTION_TURN_TOWARD;
        if (info->look.kind == LOOK_UNIT &&
            (units[info->look.unit].family == UNIT_OBJECT ||
             units[info->look.unit].family == UNIT_ITEM)) {
            motion_current->turns[0].limit = TURN_LIMIT_OBJECT_OR_ITEM;
        } else {
            motion_current->turns[0].limit = TURN_LIMIT_DEFAULT;
        }
    }
    motion_current->turns[0].part = part;
    for (int i = 1; i < MOTION_TURNS; i++) {
        motion_current->turns[i].part = MOTION_PART_NONE;
        motion_current->turns[i].state = MOTION_TURN_START;
        motion_current->turns[i].tilt = 0;
        motion_current->turns[i].turn = 0;
        motion_current->turns[i].swing = 0;
        motion_current->turns[i].rate = 0;
    }
}

#define START_FADE_STEPS 10 // fade the previous motion's after-images

void motion_start(void)
{
    Motion *motion = motion_current;
    Unit *unit = motion_current_unit;
    motion->steps = 1;
    motion->clock = 1.0F;
    motion->step = frame_step;
    motion->partner = UNITS;
    motion->commands = motion_commands_find(unit->motion, motion_current_index);
    motion->command_frame = 1;
    motion->key_set_start = 1;
    motion->unk_22a6 = 1;
    motion->commands_ended = 0;
    motion->rate = 1.0F;
    motion->restart_at_end = 0;
    motion->restart = 0;
    motion->loop_count = 0;
    motion->loop_frame = 1;
    motion->loop_commands = motion->commands;
    motion_turns_reset();
    motion->rise = 0.0F;
    motion->started = 1;
    motion->blend_left = 0;
    motion->blend_state = MOTION_BLEND_NONE;
    if (motion->request == MOTION_REQUEST_BLEND) {
        if (unit->motion_state == UNIT_MOTION_ENDED &&
            motion->blend_next != 0) {
            motion->blend_left = motion->blend_next;
            motion->blend_pending = 1;
            motion->blend_state = MOTION_BLEND_RUNNING;
        } else {
            motion->held_end = 0;
        }
    } else {
        unit_morphs_fade(unit);
        motion->hold_lasts = 0;
        motion->held_end = 0;
    }
    motion->blend_next = 0;
    motion_mark = MOTION_MARK_STARTED;
    unit->held_end_state = MOTION_HELD_END_FREE;
    unit->motion_state = UNIT_MOTION_PLAYING;
    afterimage_command(motion_current_index, AFTERIMAGE_PART_FADE,
                       AFTERIMAGE_EVERY_PART, START_FADE_STEPS, 0);
    afterimage_command(motion_current_index, AFTERIMAGE_FROZEN_FADE,
                       START_FADE_STEPS, 0, 0);
    afterimage_command(motion_current_index, AFTERIMAGE_POSED_FADE,
                       START_FADE_STEPS, 0, 0);
    unit_routines_stop(unit);
    motion_current->scale = 1.0F;
    Unit *current = &units[motion_current_index];
    // @hack redundant: the character check already excludes UNIT_NO_FAMILY
    if (current->family != UNIT_NO_FAMILY &&
        current->family == UNIT_CHARACTER) {
        CharacterInfo *info = &character_infos[current->record];
        if (info->in_use) {
            info->invulnerable = 0;
        }
    }
}

// one command list per motion
#define MOTION_COMMANDS_SECTION 1

// first command for this unit and motion. a missing partner gives null for
// partner motions
short *motion_commands_find(unsigned short number, unsigned char unit)
{
    int from;
    if (number >= MOTION_PARTNER_FIRST && number < MOTION_SLOT_FIRST) {
        number -= MOTION_PARTNER_FIRST;
        unsigned short partner = unit_partner_index(unit);
        motion_current->partner = (unsigned char)partner;
        if (partner != UNITS) {
            from = partner;
        } else {
            return 0;
        }
    } else {
        from = unit;
    }
    ModelFile *file = units[from].motion_file;
#ifdef NGB_ARM64
    return ngb::motion_command(file, number);
#else
    return ((short **)pack_entry(&file->pack, MOTION_COMMANDS_SECTION))[number];
#endif
}

void motion_commands_step(void)
{
    if (!motion_current->started &&
        motion_current_unit->motion_state == UNIT_MOTION_ENDED) {
        return;
    }
    if (!motion_current->hold_lasts &&
        motion_current_unit->motion_state != UNIT_MOTION_PLAYING) {
        motion_current_unit->motion_state = UNIT_MOTION_PLAYING;
    }
    if (motion_current->blend_left <= 1 && motion_current->blend_state) {
        motion_current->blend_state = MOTION_BLEND_NONE;
    }
    while (!motion_current->commands_ended) {
        if (motion_current->command_frame >
            (short)(motion_current->clock + 0.5F)) {
            return;
        }
        if (motion_current->blend_state == MOTION_BLEND_AWAITED) {
            return;
        }
        unsigned char stop = motion_commands_run();
        if (stop != COMMANDS_GO_ON) {
            if (stop == COMMANDS_LOOPED) {
                motion_current->command_frame = 1;
            }
            return;
        }
    }
}

#define WORD_TENTH 0.1F
#define WORD_HUNDREDTH 0.01F
#define WEIGHT_NONE (-1) // skip MOTION_COMMAND_MORPH_BY_ITEM

// resume at the command cursor. return COMMANDS_AWAIT_BLEND for the initial
// blend, COMMANDS_LOOPED on a loop jump or COMMANDS_GO_ON otherwise
unsigned char motion_commands_run(void)
{
    for (;;) {
        Motion *motion = motion_current;
        short **cursor = &motion->commands;
        if (*motion->commands != COMMAND_LIST_END) {
            motion_commands_skip_others(cursor);
        }
        short code = *motion->commands++;
        if (code == COMMAND_LIST_END) {
            break;
        }
        switch (code) {
        case MOTION_COMMAND_RATE:
            motion->rate = (float)*motion->commands++ * WORD_TENTH;
            break;
        case MOTION_COMMAND_6:
            motion->commands++;
            break;
        case MOTION_COMMAND_KEY_SET: {
            motion->key_set_pending = 1;
            short key_set = *motion->commands++;
            motion->key_set = key_set;
            motion->key_set_start = *motion->commands++;
            motion->clock = (float)motion->key_set_start;
            if (motion->blend_state == MOTION_BLEND_RUNNING) {
                motion->blend_state = MOTION_BLEND_AWAITED;
                return COMMANDS_AWAIT_BLEND;
            }
            break;
        }
        case MOTION_COMMAND_LOOP:
            motion->loop_frame = (short)(motion->clock + 0.5F);
            motion->loop_commands = motion->commands;
            break;
        case MOTION_COMMAND_LOOP_END: {
            short count = *motion->commands++;
            if (count > 0) {
                if (motion->loop_count > 0) {
                    if (--motion->loop_count == 0) {
                        break;
                    }
                    goto rewind;
                } else {
                    motion->loop_count = count - 1;
                    if (count) {
                        goto rewind;
                    }
                }
            }
            if (count >= 0) {
                break;
            }
        rewind:
            motion->clock = (float)motion->loop_frame;
            motion->commands = motion->loop_commands;
            return COMMANDS_LOOPED;
        }
        case MOTION_COMMAND_WAIT: {
            short frame = *motion->commands++;
            motion->command_frame = frame;
            return COMMANDS_GO_ON;
        }
        case MOTION_COMMAND_END:
            motion->key_set_ended = 1;
            motion->commands_ended = 1;
            return COMMANDS_GO_ON;
        case MOTION_COMMAND_RESTART_AT_END:
            motion->restart_at_end = 1;
            break;
        case MOTION_COMMAND_HOLD:
            motion_current_unit->motion_state = UNIT_MOTION_HELD;
            motion->hold_lasts = 0;
            motion->held_end = 0;
            break;
        case MOTION_COMMAND_HOLD_LASTING:
            if (*motion->commands++) {
                motion_current_unit->motion_state = UNIT_MOTION_HELD;
                motion->hold_lasts = 1;
            } else {
                motion_current_unit->motion_state = UNIT_MOTION_PLAYING;
                motion->hold_lasts = 0;
            }
            break;
        case MOTION_COMMAND_BLEND:
            motion->blend_left = *motion->commands++ - 1;
            motion->blend_pending = 1;
            break;
        case MOTION_COMMAND_BLEND_NEXT:
            motion->blend_next = *motion->commands++ - 1;
            break;
        case MOTION_COMMAND_KEY_SET_BLENDED: {
            short frame = *motion->commands++;
            if (motion->request == MOTION_REQUEST_BLEND && motion->hold_lasts) {
                motion->key_set_start = frame;
                motion->blend_left = frame - 1;
                motion->blend_pending = 1;
                motion->hold_lasts = 0;
                motion->key_set_pending = 1;
                motion->clock = (float)frame;
            }
            break;
        }
        case MOTION_COMMAND_HAND_BRING: {
            unsigned short place = *motion->commands++;
            unsigned short key = *motion->commands++;
            character_hand_bring(motion_current_index, place, key);
            break;
        }
        case MOTION_COMMAND_SOUND: {
            short *first = motion->commands;
            unsigned short high = *first;
            WordAndCursor start = {first, cursor};
            WordAndCursor copy = start;
            short *second = copy.word + 1;
            *copy.cursor = second;
            unsigned short low = *second;
            *cursor = second + 1;
            motion_sound_play(MOTION_PART_NONE, (high << 16) + low);
            break;
        }
        case MOTION_COMMAND_HOLD_END:
            motion->held_end = (unsigned char)*motion->commands++;
            break;
        case MOTION_COMMAND_TURN_SET: {
            short index = *motion->commands++;
            motion->turns[index].part = (char)*motion->commands++;
            motion->turns[index].state = (unsigned char)*motion->commands++;
            motion->turns[index].limit = (unsigned char)*motion->commands++;
            break;
        }
        case MOTION_COMMAND_MARK:
            motion_mark = MOTION_MARK_REACHED;
            break;
        case MOTION_COMMAND_INVULNERABLE:
            if (motion_current_unit->family == UNIT_CHARACTER) {
                motion_current_info->invulnerable =
                    (unsigned char)*motion->commands++;
            }
            break;
        case MOTION_COMMAND_CALL:
            switch (*motion->commands++) {
            case MOTION_CALL_HAND_EFFECT: {
                unsigned short place = *motion->commands++;
                short effect = *motion->commands++;
                unsigned short word = *motion->commands++;
                int value = *motion->commands++;
                character_hand_start_effect(motion_current_index, place, effect,
                                            value, word);
                break;
            }
            case MOTION_CALL_AFTERIMAGE: {
                unsigned short command = *motion->commands++;
                unsigned short value = *motion->commands++;
                unsigned short a = *motion->commands++;
                int b = *motion->commands++;
                afterimage_command(motion_current_index, command, value, a, b);
                break;
            }
            case MOTION_CALL_ROUTINE: {
                short kind = *motion->commands++;
                short a = *motion->commands++;
                unsigned short b = *motion->commands++;
                int c = *motion->commands++;
                unit_routine_start(motion_current_index, kind, a, b, c);
                break;
            }
            case MOTION_CALL_MATERIAL_FADE: {
                unsigned short set = *motion->commands++;
                unsigned short coloring = *motion->commands++;
                unsigned short curve = *motion->commands++;
                int frames = *motion->commands++;
                material_fade_start(units[motion_current_index].model, set,
                                    coloring, curve, frames);
                break;
            }
            default:
                motion->commands_ended = 1;
                return COMMANDS_GO_ON;
            }
            break;
        case MOTION_COMMAND_SOUND_BY_MODE:
        case MOTION_COMMAND_SOUND_BY_MODE_AT_PART: {
            short mode = *motion->commands++;
            int part;
            int picked;
            if (code == MOTION_COMMAND_SOUND_BY_MODE_AT_PART) {
                part = *motion->commands++;
            } else {
                part = MOTION_PART_NONE;
            }
            switch (mode) {
            case MOTION_SOUND_SURFACE: {
                unsigned char record = units[motion_current_index].record;
                unsigned short high = *motion->commands++;
                unsigned short low = *motion->commands++;
                int sound = (high << 16) + low;
                if (volume_kind(&units[motion_current_index].positions[0].x) !=
                    VOLUME_WATER) {
                    if (character_infos[record].stage_met) {
                        motion_sound_play(
                            part, sound_on_surface(
                                      sound,
                                      SURFACE_MESH_KIND_OF(
                                          character_infos[record].stage_face)));
                    } else if (character_infos[record].unit_met) {
                        motion_sound_play(
                            part,
                            sound_on_surface(
                                sound, SURFACE_MESH_KIND_OF(
                                           character_infos[record].unit_face)));
                    }
                }
                break;
            }
            case MOTION_SOUND_GRID:
            case MOTION_SOUND_GRID_WEAPON: {
                unsigned short high = *motion->commands++;
                unsigned short low = *motion->commands++;
                int sound = sound_pick_from_grid((high << 16) + low,
                                                 motion_current_index);
                if (mode != MOTION_SOUND_GRID_WEAPON) {
                    picked = sound;
                    goto play_picked;
                }
                if (unit_weapon_sound_play(motion_current_index, sound)) {
                    break;
                }
                motion_sound_play(part, sound);
                break;
            }
            case MOTION_SOUND_VARIANT:
            case MOTION_SOUND_VARIANT_WEAPON: {
                unsigned short high = *motion->commands++;
                unsigned short low = *motion->commands++;
                picked = sound_pick_variant((high << 16) + low);
                if (mode == MOTION_SOUND_VARIANT_WEAPON &&
                    unit_weapon_sound_play(motion_current_index, picked)) {
                    break;
                }
            }
            play_picked:
                motion_sound_play(part, picked);
                break;
            case MOTION_SOUND_VARIANT_SURFACE: {
                unsigned short high = *motion->commands++;
                unsigned short low = *motion->commands++;
                int sound = sound_pick_variant((high << 16) + low);
                if (volume_kind(&units[motion_current_index].positions[0].x) !=
                        VOLUME_WATER &&
                    volume_kind(&units[motion_current_index].positions[0].x) !=
                        VOLUME_SPLASH &&
                    sound >= 0) {
                    unsigned char record = units[motion_current_index].record;
                    if (character_infos[record].stage_met) {
                        motion_sound_play(
                            part, sound_on_surface(
                                      sound,
                                      SURFACE_MESH_KIND_OF(
                                          character_infos[record].stage_face)));
                    } else if (character_infos[record].unit_met) {
                        motion_sound_play(
                            part,
                            sound_on_surface(
                                sound, SURFACE_MESH_KIND_OF(
                                           character_infos[record].unit_face)));
                    }
                }
                break;
            }
            case MOTION_SOUND_ONCE: {
                unsigned short high = *motion->commands++;
                unsigned short low = *motion->commands++;
                int sound = (high << 16) + low;
                // @bug logic: the reversed part test treats points[-1] as a
                // world position for MOTION_PART_NONE, reading the local
                // root_offset. MOTION_COMMAND_SOUND_BY_MODE always takes this
                // path. valid parts play at the unit origin
                if (part != MOTION_PART_NONE) {
                    sound_start_once(sound, 0, motion_current_index,
                                     &units[motion_current_index].positions[0]);
                } else {
                    sound_start_once(sound, 0, motion_current_index,
                                     &units[motion_current_index].points[part]);
                }
                break;
            }
            case MOTION_SOUND_WEAPON: {
                unsigned short high = *motion->commands++;
                unsigned short low = *motion->commands++;
                int sound = (high << 16) + low;
                if (!unit_weapon_sound_play(motion_current_index, sound)) {
                    motion_sound_play(part, sound);
                }
                break;
            }
            case MOTION_SOUND_HIT_REPLAY:
                motion->commands += 2;
                unit_hit_sound_replay(motion_current_index);
                break;
            default:
                motion->commands_ended = 1;
                return COMMANDS_GO_ON;
            }
            break;
        }
        case MOTION_COMMAND_MORPH: {
            short mesh = *motion->commands++;
            short key = *motion->commands++;
            short weight = *motion->commands++;
            short *word = motion->commands;
            float hundredths = (float)*word;
            float value = hundredths * WORD_HUNDREDTH;
            motion->commands = word + 1;
            int time = *motion->commands++;
            unit_morph_select(&units[motion_current_index], mesh, key, weight,
                              value, time);
            break;
        }
        case MOTION_COMMAND_SHAKE_AT_UNIT: {
            short shake = *motion->commands++;
            camera_rig_shake_at(camera_system.current, shake,
                                &units[motion_current_index].positions[0].x);
            break;
        }
        case MOTION_COMMAND_MORPH_BY_ITEM: {
            short mesh = *motion->commands++;
            short key = *motion->commands++;
            short weight = *motion->commands++;
            float value = (float)*motion->commands++ * WORD_HUNDREDTH;
            int time = *motion->commands++;
            unsigned short item = unit_item_held_at(motion_current_index, mesh);
            if (item != ITEM_NONE) {
                unsigned short word =
                    item_word_for_unit(motion_current_index, item);
                if (word != ITEM_WORD_NONE) {
                    weight = word;
                    // @bug logic: the item override skips WORD_HUNDREDTH. a
                    // command value of 100 normally gives 1.0 here. morphs_step
                    // caps the result at 1.5
                    value = 100.0F;
                }
            }
            if (weight != WEIGHT_NONE) {
                model_morphs_select(units[motion_current_index].model, mesh,
                                    key, weight, value, time);
            }
            break;
        }
        case MOTION_COMMAND_ITEM_BRING: {
            unsigned short item = *motion->commands++;
            unsigned short key = *motion->commands++;
            character_item_bring(motion_current_index, item, key);
            break;
        }
        case MOTION_COMMAND_25: {
            unsigned short part = *motion->commands;
            motion->commands += 3;
            unit_item_held_at(motion_current_index, part);
            break;
        }
        case MOTION_COMMAND_MOVE_DUE: {
            short bit = *motion->commands++;
            if (motion_current_unit->family == UNIT_CHARACTER) {
                if (bit == 0) {
                    motion_current_unit->move_due |= UNIT_MOVE_DUE_ACTION;
                } else if (bit == 1) {
                    motion_current_unit->move_due |= UNIT_MOVE_DUE_CLASS;
                } else if (bit == 2) {
                    motion_current_unit->move_due |= MOVE_DUE_UNREAD;
                }
            }
            break;
        }
        case MOTION_COMMAND_STRUCK_BY_SELF:
            if (motion_current_unit->family == UNIT_CHARACTER) {
                motion_current_info->struck_by[0].unit = motion_current_index;
            }
            break;
        case MOTION_COMMAND_HAND_PLACE: {
            unsigned short place = *motion->commands++;
            short key = *motion->commands++;
            unsigned short placed_motion = *motion->commands++;
            character_hand_place(motion_current_index, key, place,
                                 placed_motion, 0);
            break;
        }
        case MOTION_COMMAND_ITEM_PLACE: {
            unsigned short item = *motion->commands++;
            short key = *motion->commands++;
            unsigned short placed_motion = *motion->commands++;
            character_item_place(motion_current_index, key, item, placed_motion,
                                 0);
            break;
        }
        case MOTION_COMMAND_HANG_ON_NEW_ITEM: {
            short how = *motion->commands++;
            object_hang_on_new_item((unsigned char)how, motion_current_index);
            break;
        }
        case MOTION_COMMAND_SOUNDS_STOP: {
            short word = *motion->commands++;
            if (word == 0) {
                channels_stop_unit(motion_current_index);
            }
            break;
        }
        case MOTION_COMMAND_RUMBLE: {
            short *first = motion->commands;
            unsigned short kind = *first;
            WordAndCursor start = {first, cursor};
            WordAndCursor copy = start;
            short *second = copy.word + 1;
            *copy.cursor = second;
            unsigned short priority = *second;
            *cursor = second + 1;
            rumble_request_set(player_pads[0], kind, priority, RUMBLE_NO_OWNER,
                               0);
            break;
        }
        case MOTION_COMMAND_SCALE: {
            short scale = *motion->commands++;
            motion->scale = (float)scale * WORD_HUNDREDTH;
            break;
        }
        case MOTION_COMMAND_SOUND_AT_PART: {
            short part = *motion->commands++;
            unsigned short high = *motion->commands++;
            unsigned short low = *motion->commands++;
            motion_sound_play(part, (high << 16) + low);
            break;
        }
        case MOTION_COMMAND_SHAKE: {
            int shake = *motion->commands++;
            camera_rig_shake(camera_system.current, shake);
            break;
        }
        case MOTION_COMMAND_IF: {
            short test = *motion->commands++;
            short a = *motion->commands++;
            short b = *motion->commands;
            motion->commands += 3;
            switch (test) {
            case MOTION_TEST_ALWAYS:
                continue;
            case MOTION_TEST_CARRIES:
                // @hack type: narrow the int to short
                if ((short)character_carries(motion_current_index, a)) {
                    continue;
                }
            default:
            test_failed:
                // @hack redundant: a barrier ahead of the skip
                _ReadWriteBarrier();
            skip_to_always:
                while (*motion->commands != COMMAND_LIST_END) {
                    short *at = *cursor;
                    struct CodeAndCursor {
                        unsigned short code;
                        short **cursor;
                    };
                    CodeAndCursor start = {(unsigned short)*at, cursor};
                    CodeAndCursor read = {start.code, start.cursor};
                    if (read.code == MOTION_COMMAND_IF &&
                        at[1] == MOTION_TEST_ALWAYS) {
                        goto found_always;
                    }
                    *read.cursor = at + 1;
                    *cursor =
                        *read.cursor + motion_command_infos[read.code].length;
                }
                continue;
            case MOTION_TEST_CARRIES_NOT:
                if (!character_carries(motion_current_index, a)) {
                    continue;
                }
                goto test_failed;
            case MOTION_TEST_FAMILY_KIND:
                if (a == motion_current_unit->family &&
                    b == motion_current_unit->kind) {
                    continue;
                }
                goto test_failed;
            case MOTION_TEST_FAMILY_NOT_KIND:
                if (a == motion_current_unit->family &&
                    b != motion_current_unit->kind) {
                    continue;
                }
                goto test_failed;
            case MOTION_TEST_CARRIES_COMPONENT:
                // @hack type: narrow the int to short
                if ((short)character_carries_component(motion_current_index,
                                                       a)) {
                    continue;
                }
                goto test_failed;
            case MOTION_TEST_CARRIES_NOT_COMPONENT:
                if (!character_carries_component(motion_current_index, a)) {
                    continue;
                }
                goto test_failed;
            case MOTION_TEST_PART_USED:
                if (motion_current_unit->part_used[a]) {
                    continue;
                }
                goto test_failed;
            case MOTION_TEST_DIFFICULTY:
                if (a == 0) {
                    if (saved_game.difficulty == 0) {
                        continue;
                    }
                } else if (a == 1) {
                    if (saved_game.difficulty == 1) {
                        continue;
                    }
                } else if (a == 2) {
                    if (saved_game.difficulty == 2) {
                        continue;
                    }
                } else if (a == 3) {
                    if (saved_game.difficulty == 3) {
                        continue;
                    }
                } else if (a == 4) {
                    if (saved_game.difficulty == 4) {
                        continue;
                    }
                }
                goto test_failed;
            case MOTION_TEST_VOICE_LANGUAGE:
                if (a == LANGUAGE_ENGLISH) {
                    if (system_save.voice_language == LANGUAGE_ENGLISH) {
                        continue;
                    }
                    goto test_failed;
                }
                if (a != LANGUAGE_JAPANESE) {
                    goto test_failed;
                }
                if (system_save.voice_language == LANGUAGE_JAPANESE) {
                    continue;
                }
                goto skip_to_always;
            }
        found_always:
            unsigned short if_code = *motion->commands++;
            motion->commands += motion_command_infos[if_code].length;
            break;
        }
        case MOTION_COMMAND_DROP:
            motion->commands++;
            unit_drop(&units[motion_current_index]);
            break;
        case MOTION_COMMAND_RUMBLE_AT_PART: {
            unsigned short kind = *motion->commands++;
            short priority = *motion->commands++;
            short part = *motion->commands++;
            const float *position;
            // @bug logic: after motion ends an object's points can revert to
            // local space while a rumble still uses them as world positions
            if (part >= UNIT_WHOLE) {
                position = &units[motion_current_index].positions[0].x;
            } else {
                position = &units[motion_current_index].points[part].x;
            }
            rumble_request_set(player_pads[0], kind, priority,
                               motion_current_index, position);
            break;
        }
        default:
            motion->commands_ended = 1;
            return COMMANDS_GO_ON;
        }
    }
    motion_current->commands_ended = 1;
    return COMMANDS_GO_ON;
}

// MOTION_PART_NONE plays at the unit position
//
// @bug logic: after motion ends an object's points can revert to local space
// while playback still uses them as world positions
void motion_sound_play(int part, int sound)
{
    const Vector *position;
    if (part == MOTION_PART_NONE) {
        position = &units[motion_current_index].positions[0];
    } else {
        position = &units[motion_current_index].points[part];
    }
    if (sound != SOUND_NONE) {
        sound_start(sound, motion_current_index, 0, position);
    }
}

// skip commands for other families. the cursor must start before
// COMMAND_LIST_END
void motion_commands_skip_others(short **cursor)
{
    Unit *unit = motion_current_unit;
    do {
        short code = **cursor;
        unsigned char family = unit->family;
        // @bug memory: unknown codes index past the table. the cursor stops
        // unless the stray row happens to contain the same code
        if (code != motion_command_infos[code].code) {
            return;
        }
        switch (motion_command_infos[code].runs_for) {
        case COMMAND_FOR_CHARACTERS:
            if (family == UNIT_CHARACTER) {
                return;
            }
            break;
        case COMMAND_FOR_ITEMS:
            if (family == UNIT_ITEM) {
                return;
            }
            break;
        case COMMAND_FOR_OBJECTS:
            if (family == UNIT_OBJECT) {
                return;
            }
            break;
        case COMMAND_FOR_ALL:
        default:
            return;
        }
        *cursor += motion_command_infos[**cursor].length + 1;
    } while (**cursor != COMMAND_LIST_END);
}

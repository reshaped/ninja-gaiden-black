#include "character/info.h"
#include "character/move.h"
#include "file/pack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "motion/motion.h"
#include "motion/pose.h"
#include "motion/turn.h"
#include "system/task.h"
#include "unit/kinds.h"
#include "unit/place.h"
#include "unit/unit.h"

void motions_reset(void);
void motions_step(void);
void motion_select(void);
int motion_unit_changed(void);
void motion_step_end(void);

Vector unread_42ab30[5] = {
#include "motion/motion/unread_42ab30.inc"
};

void motion_poses_reset(int index)
{
    // @bug logic: this ignores index and resets every pose. motions_reset calls
    // it once per motion, so each pose resets MOTIONS times
    for (int i = 0; i < MOTIONS; i++) {
        Motion *motion = &motions[i];
        motion->current = &motion->poses[0];
        for (int j = 0; j < MOTION_POSES; j++) {
            motion->by_age[j] = &motion->poses[j];
            motion->poses[j].key = MOTION_POSE_EMPTY;
            motion->poses[j].empty = 1;
        }
    }
}

void motions_task(void)
{
    motions_reset();
    for (;;) {
        motions_step();
        units_place_held(UNIT_PLACE_MOTIONS);
        task_leave(1);
    }
}

// force characters to read their layout on the first step
void motions_reset(void)
{
    for (int i = 0; i < MOTIONS; i++) {
        Motion *motion = &motions[i];
        motion->family = UNIT_NO_FAMILY;
        motion->kind = MOTION_KIND_NONE;
        motion->blend_left = 0;
        motion->blend_next = 0;
        motion->blend_length = 0.0F;
        motion->blend_pending = 0;
        motion->request = 0;
        motion->started = 0;
        motion->partner = UNITS;
        motion->blend_state = MOTION_BLEND_NONE;
        for (int j = 0; j < MOTION_TURNS; j++) {
            motion->turns[j].part = MOTION_PART_NONE;
            motion->turns[j].state = MOTION_TURN_START;
            motion->turns[j].limit = 0;
            motion->turns[j].tilt = 0;
            motion->turns[j].turn = 0;
            motion->turns[j].unk_18 = 0;
            motion->turns[j].swing = 0;
            motion->turns[j].rate = 0;
            vector_set(&motion->turns[j].held, 0.0F, 0.0F, 0.0F, 1.0F);
        }
        motion->commands_ended = 1;
        motion->restart_at_end = 0;
        motion->restart = 0;
        motion->hold_lasts = 0;
        motion->held_end = 0;
        motion->key_set_ended = 1;
        motion->layout = MOTION_LAYOUT_LIMBS;
        motion->scaled = 0;
        motion_poses_reset(i);
    }
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER) {
            units[i].held_end_state = MOTION_HELD_END_FREE;
        }
    }
}

// update characters first so attached units inherit this step's root height
void motions_step(void)
{
    for (motion_current_index = 0; motion_current_index < UNITS;
         motion_current_index++) {
        if (units[motion_current_index].family != UNIT_CHARACTER ||
            !units[motion_current_index].motion_file) {
            continue;
        }
        motion_select();
        if (!motion_current_unit->model) {
            continue;
        }
        motion_advance();
        if (motion_current->commands) {
            motion_commands_step();
        } else {
            motion_current_unit->motion_state = UNIT_MOTION_ENDED;
        }
        motion_key_set_step();
        if (motion_current_unit->motion_state != UNIT_MOTION_ENDED) {
            if (motion_current->blend_left > 0) {
                if (motion_current->blend_pending == 1) {
                    motion_current->blend_pending = 0;
                    motion_blend_start();
                }
                motion_blend_step();
            } else {
                motion_pose_update();
            }
        }
        if (motion_current_unit->model) {
            if (motion_current->layout == MOTION_LAYOUT_LIMBS) {
                motion_place_limbs();
            } else if (motion_current->layout == MOTION_LAYOUT_ANGLES) {
                motion_place_angles();
            } else {
                motion_place_marked();
            }
        }
        motion_part_points_set();
        motion_step_end();
    }
    for (motion_current_index = 0; motion_current_index < UNITS;
         motion_current_index++) {
        bool has_motion = units[motion_current_index].family == UNIT_OBJECT &&
                          units[motion_current_index].motion_file;
        if (!has_motion) {
            continue;
        }
        if (units[motion_current_index].motion_request !=
                MOTION_REQUEST_START &&
            units[motion_current_index].motion_state != UNIT_MOTION_PLAYING) {
            continue;
        }
        motion_select();
        if (!motion_current_unit->model) {
            continue;
        }
        motion_advance();
        if (motion_current->commands) {
            motion_commands_step();
        } else {
            motion_current_unit->motion_state = UNIT_MOTION_ENDED;
        }
        motion_key_set_step();
        if (motion_current_unit->motion_state != UNIT_MOTION_ENDED) {
            if (motion_current->blend_left > 0) {
                if (motion_current->blend_pending == 1) {
                    motion_current->blend_pending = 0;
                    motion_blend_start();
                }
                motion_blend_step();
            } else {
                motion_pose_update();
            }
        }
        if (motion_current_unit->model) {
            if (motion_current->layout == MOTION_LAYOUT_LIMBS) {
                motion_place_limbs();
            } else if (motion_current->layout == MOTION_LAYOUT_ANGLES) {
                motion_place_angles();
            } else {
                motion_place_marked();
            }
        }
        motion_part_points_set();
        motion_step_end();
    }
    for (motion_current_index = 0; motion_current_index < UNITS;
         motion_current_index++) {
        if (units[motion_current_index].family != UNIT_ITEM ||
            !units[motion_current_index].motion_file) {
            continue;
        }
        if (units[motion_current_index].motion_request !=
                MOTION_REQUEST_START &&
            units[motion_current_index].motion_state != UNIT_MOTION_PLAYING) {
            continue;
        }
        motion_select();
        if (!motion_current_unit->model) {
            continue;
        }
        motion_advance();
        if (motion_current->commands) {
            motion_commands_step();
        } else {
            motion_current_unit->motion_state = UNIT_MOTION_ENDED;
        }
        motion_key_set_step();
        if (motion_current_unit->motion_state != UNIT_MOTION_ENDED) {
            if (motion_current->blend_left > 0) {
                if (motion_current->blend_pending == 1) {
                    motion_current->blend_pending = 0;
                    motion_blend_start();
                }
                motion_blend_step();
            } else {
                motion_pose_update();
            }
        }
        if (motion_current_unit->model) {
            if (motion_current->layout == MOTION_LAYOUT_LIMBS) {
                motion_place_limbs();
            } else if (motion_current->layout == MOTION_LAYOUT_ANGLES) {
                motion_place_angles();
            } else {
                motion_place_marked();
            }
        }
        motion_part_points_set();
        motion_step_end();
    }
}

#define MOTION_LAYOUT_SECTION 2

// offsets from the start of the layout section
struct LayoutSection {
    int layout_offset; // to the layout's byte and its ground_limbs or marks
    int scales_offset; // 0 for none
};

#define LIMBS_SCALES 5 // unused scales in the limbs layout

void motion_layout_read(void)
{
    Motion *motion = motion_current;
    Unit *unit = motion_current_unit;
    motion->family = unit->family;
    motion->kind = unit->kind;
    LayoutSection *section = (LayoutSection *)pack_entry(
        &unit->motion_file->pack, MOTION_LAYOUT_SECTION);
    char *bytes = (char *)section + section->layout_offset;
    float *scales = (float *)((char *)section + section->scales_offset);
    motion->layout = bytes[0];
    motion->ground_limbs = 0;
    if (motion->layout == MOTION_LAYOUT_LIMBS) {
        motion->ground_limbs = *++bytes;
    }
    if (motion->layout == MOTION_LAYOUT_MARKED) {
        motion->part_marks = ++bytes;
    }
    motion->scaled = 0;
    if (section->scales_offset) {
        motion->scaled = 1;
        if (motion->layout == MOTION_LAYOUT_LIMBS) {
            for (int i = 0; i != LIMBS_SCALES; i++) {
                motion->scales[i] = *scales++;
            }
        } else if (motion->layout == MOTION_LAYOUT_ANGLES) {
            motion->scales[0] = scales[0];
        } else if (motion->layout == MOTION_LAYOUT_MARKED) {
            int count = model_file_info(unit->model->file)->part_count;
            if (count > 0) {
                for (int i = 0; i != count; i++) {
                    motion->scales[i] = *scales++;
                }
            }
        }
    }
    motion_limbs_measure();
}

// items attached to a character inherit its root_offset, position and turn
void motion_select(void)
{
    Unit *unit = &units[motion_current_index];
    motion_current = &motions[motion_current_index];
    motion_current_unit = unit;
    unsigned char family = unit->family;
    motion_current_info = &character_infos[unit->record];
    if (family == UNIT_ITEM) {
        motion_layout_read();
        unsigned char carrier = unit->carrier;
        if (carrier < UNITS && units[carrier].family == UNIT_CHARACTER) {
            unit->vectors[0] = units[carrier].vectors[0];
            unit->positions[0] = units[carrier].positions[0];
            unit->matrices[0] = units[carrier].matrices[0];
        }
    } else if (family == UNIT_OBJECT || motion_unit_changed()) {
        motion_layout_read();
    }
    unit->move_due = 0;
    motion_mark = 0;
}

// detect a change of kind or family since the last step. for characters, also
// check against the cached layout
int motion_unit_changed(void)
{
    Unit *unit = motion_current_unit;
    int changed = 0;
    if (unit->kind != unit->kind_before ||
        unit->family != unit->family_before) {
        changed = 1;
    } else if (unit->family == UNIT_CHARACTER &&
               unit->kind < MOTION_KIND_NONE &&
               (motion_current->family != UNIT_CHARACTER ||
                motion_current->kind != unit->kind)) {
        changed = 1;
    }
    return changed;
}

void motion_step_end(void)
{
    Motion *motion = motion_current;
    if (motion->key_set_ended && motion->commands_ended) {
        if (motion->restart_at_end) {
            motion->restart = 1;
        } else {
            motion_current_unit->motion_state = UNIT_MOTION_ENDED;
        }
    }
    if (motion->held_end) {
        if (motion->blend_left == 0) {
            motion_current_unit->held_end_state = MOTION_HELD_END_FREE;
        } else if (motion->blend_left == 1) {
            motion_current_unit->held_end_state = MOTION_HELD_END_LAST;
        }
    }
    motion_current_unit->motion_mark = motion_mark;
    motion->started = 0;
}

int motion_key_set_source(unsigned char index)
{
    int source = MOTION_SOURCE_OWN;
    // @bug logic: indexing motions by record instead of unit can select another
    // unit's key set. the only caller passes unit 0
    short key_set = motions[units[index].record].key_set;
    if (key_set < MOTION_COMMON_FIRST) {
        // @hack redundant: source already holds MOTION_SOURCE_OWN
        source = MOTION_SOURCE_OWN;
    } else if (key_set < MOTION_PARTNER_FIRST) {
        source = MOTION_SOURCE_COMMON;
    } else if (units[index].family == UNIT_CHARACTER &&
               units[index].kind == CHAR_RYU) {
        if (key_set < MOTION_SLOT_FIRST) {
            source = MOTION_SOURCE_PARTNER;
        } else if (key_set < MOTION_SLOT_FIRST + MOTION_SLOT_SPAN) {
            source = MOTION_SOURCE_SLOT_0;
        } else if (key_set < MOTION_SLOT_FIRST + MOTION_SLOT_SPAN * 2) {
            source = MOTION_SOURCE_SLOT_1;
        } else {
            source = MOTION_SOURCE_SLOT_2;
        }
    }
    return source;
}

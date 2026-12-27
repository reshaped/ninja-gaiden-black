// debris sets, feature handlers and dispatch tables

#include "file/pointer_word.h"
#include "debris/debris.h"
#include "debris/kinds.h"
#include "lighting/node_light.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "object/feature.h"
#include "object/state.h"
#include "unit/unit.h"
#include "debris/set/values.inc"

DebrisSet *debris_set_take(ObjectState *state);
DebrisSet *debris_set_find(ObjectState *state);
void debris_set_release(ObjectState *state);

// offset is an absolute address in files without section 1
static inline DebrisParameters *debris_parameters_at(ModelFile *file,
                                                     int offset)
{
    char *section = model_file_section_1(file);
    if (section) {
        return (DebrisParameters *)(section + offset);
    }
    return WORD_AS_POINTER(DebrisParameters *, offset);
}

DebrisPuff debris_puff = {
#include "debris/set/debris_puff.inc"
};

float debris_cone_speed_gain = DEBRIS_CONE_SPEED_GAIN_INITIAL;
float debris_cone_lean = DEBRIS_CONE_LEAN_INITIAL;
float debris_cone_falloff = DEBRIS_CONE_FALLOFF_INITIAL;

float debris_fan_spread = DEBRIS_FAN_SPREAD_INITIAL;
float debris_fan_scale_y = DEBRIS_FAN_SCALE_Y_INITIAL;
float debris_fan_scale_x = DEBRIS_FAN_SCALE_X_INITIAL;
float debris_fan_falloff = DEBRIS_FAN_FALLOFF_INITIAL;
float debris_fan_speed = DEBRIS_FAN_SPEED_INITIAL;

int debris_drift_count = DEBRIS_DRIFT_COUNT_INITIAL;

DebrisHandler *debris_starts[] = {
    debris_start_spread,
    debris_start_toward_camera,
    debris_start_outward_relay,
    debris_start_outward_drifting,
    debris_start_outward,
    debris_start_turned,
    debris_start_cone,
    debris_start_ring,
    debris_start_spray,
    debris_start_float,
    debris_start_topple,
    debris_start_topple_relay,
    debris_start_tilted,
    debris_start_fan,
    debris_start_spread_by_unit_number,
    debris_start_rising,
    debris_start_scatter,
    debris_start_thrown,
    debris_start_aimed_up,
    debris_start_outward_per_axis,
    debris_start_scatter_emitting,
    debris_start_tumbling,
    debris_start_aimed,
};
DebrisHandler *debris_steps[] = {
    debris_step_fall,
    debris_step_settle_side,
    debris_step_bounce_drifting,
    debris_step_settle_side_drifting,
    debris_step_bounce_puffing,
    debris_step_stage_puffing,
    debris_step_bounce_clear_of_objects,
    debris_step_stage_puffing_quarter,
    debris_step_stage_dragged,
    debris_step_stage_tilted,
    debris_step_topple,
    debris_step_topple_bounce,
    debris_step_stage_puffing_half,
    debris_step_stage_carrying_part,
    debris_step_bounce_trailing,
    debris_step_flat,
    debris_step_bounce,
    debris_step_bounce_puffing_early,
    debris_step_dragged,
    debris_step_settle,
    debris_step_stage_puffing_side,
    debris_step_fall_weighted,
};
DebrisHandler *debris_draws[] = {
    debris_draw_on_current,
    debris_draw_on_base,
    debris_draw_as_stepped,
};

int unread_445e64 = DEBRIS_UNREAD_INITIAL;

float debris_topple_fall = DEBRIS_TOPPLE_FALL_INITIAL;
float debris_topple_pivot_height = DEBRIS_TOPPLE_PIVOT_HEIGHT_INITIAL;
float debris_topple_sway_pull = DEBRIS_TOPPLE_SWAY_PULL_INITIAL;
float debris_topple_sway_keep = DEBRIS_TOPPLE_SWAY_KEEP_INITIAL;
float debris_topple_tip_spin_keep = DEBRIS_TOPPLE_TIP_SPIN_KEEP_INITIAL;
unsigned int debris_topple_tip_age = DEBRIS_TOPPLE_TIP_AGE_INITIAL;

float debris_flat_tilt_limit = DEBRIS_FLAT_TILT_LIMIT_INITIAL;
float debris_flat_half_size = DEBRIS_FLAT_HALF_SIZE_INITIAL;

unsigned int debris_early_puff_chance = DEBRIS_EARLY_PUFF_CHANCE_INITIAL;

float debris_drag_fall = DEBRIS_DRAG_FALL_INITIAL;
unsigned int debris_drag_delay = DEBRIS_DRAG_DELAY_INITIAL;

DebrisAim debris_aim_up = {
#include "debris/set/debris_aim_up.inc"
};

float debris_settle_margin = DEBRIS_SETTLE_MARGIN_INITIAL;

DebrisSet debris_sets[DEBRIS_SETS] = {0};

void debris_sets_reset(void)
{
    DebrisSet *set = debris_sets;
    for (int i = 0; i < DEBRIS_SETS; i++, set++) {
        set->used = 0;
        set->owner = 0;
        DebrisPiece *piece = set->pieces;
        for (int j = 0; j < DEBRIS_PIECES; j++, piece++) {
            matrix_base_get(&piece->matrix);
            // @hack spelling: position and velocity copy x, y and z from
            // axis_w, which are 0. stores of 0.0F give the same values
            vector_copy3(&piece->position, &axis_w);
            vector_copy3(&piece->velocity, &axis_w);
            piece->angles[0] = 0.0F;
            piece->angles[1] = 0.0F;
            piece->angles[2] = 0.0F;
            piece->spins[0] = 0.0F;
            piece->spins[1] = 0.0F;
            piece->spins[2] = 0.0F;
            piece->used = 0;
            piece->node = 0;
            piece->age = 0;
            piece->life = 0;
            piece->moving = 0;
        }
    }
}

int *debris_feature_clear(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int count = feature[1];
    if (state->move_steps) {
        return feature + FEATURE_WORDS;
    }
    DebrisSet *set = debris_set_find(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    // @bug memory: count can exceed DEBRIS_PIECES. each excess piece overlaps a
    // piece of the next set by a 16-byte offset. clearing used zeroes angles[2]
    // in the next set
    for (unsigned int i = 0; i < count; i++) {
        set->pieces[i].used = 0;
    }
    return feature + FEATURE_WORDS;
}

int *debris_feature_start(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int count = feature[1];
    DebrisParameters *parameters =
        debris_parameters_at(units[index].file, feature[2]);
    if (state->move_steps) {
        return feature + FEATURE_WORDS;
    }
    DebrisSet *set = debris_set_find(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    DebrisPass pass;
    pass.way_kept = DEBRIS_WAY_NOT_KEPT;
    DebrisPiece *piece = set->pieces;
    // @bug memory: an unchecked count above DEBRIS_PIECES starts pieces in
    // memory belonging to the next set
    for (unsigned int i = 0; i < count; i++, piece++, parameters++) {
        piece->used = 1;
        debris_starts[parameters->start](index, i, parameters, set, piece,
                                         &pass);
    }
    return feature + FEATURE_WORDS;
}

int *debris_feature_step(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int count = feature[1];
    DebrisParameters *parameters =
        debris_parameters_at(units[index].file, feature[2]);
    DebrisSet *set = debris_set_find(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    DebrisPass pass;
    pass.way_kept = DEBRIS_WAY_NOT_KEPT;
    int lit = 0;
    NodeLighting lighting;
    DebrisPiece *piece = set->pieces;
    DebrisParameters *piece_parameters = parameters;
    // @bug memory: excess pieces overwrite the next set and use spins[0] from
    // that set as a node pointer
    for (unsigned int i = 0; i < count; i++, piece++, piece_parameters++) {
        if (piece->used) {
            debris_steps[piece_parameters->step](index, i, piece_parameters,
                                                 set, piece, &pass);
            if (!lit) {
                model_node_light_at_mesh(units[index].model, piece->node);
                lighting = piece->node->lighting;
                lit = 1;
            } else {
                piece->node->lighting = lighting;
            }
        }
    }
    return feature + FEATURE_WORDS;
}

int *debris_feature_queue(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int count = feature[1];
    DebrisParameters *parameters =
        debris_parameters_at(units[index].file, feature[2]);
    DebrisSet *set = debris_set_find(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    DebrisPass pass;
    pass.way_kept = DEBRIS_WAY_NOT_KEPT;
    DebrisPiece *piece = set->pieces;
    DebrisParameters *piece_parameters = parameters;
    // @bug memory: drawing an excess piece writes through a node pointer read
    // from spins[0] in the next set
    for (unsigned int i = 0; i < count; i++, piece++, piece_parameters++) {
        if (piece->used) {
            debris_draws[piece_parameters->draw](index, i, piece_parameters,
                                                 set, piece, &pass);
        }
    }
    return feature + FEATURE_WORDS;
}

int *debris_feature_take(int index, int *feature)
{
    unsigned int count = feature[1];
    ObjectState *state = &object_states[units[index].record];
    Model *model = units[index].model;
    ModelFile *file = units[index].file;
    DebrisParameters *parameters;
    if (file->pack.count >= 2) {
        char *section = (char *)pack_entry(&file->pack, 1);
        if (section) {
            parameters = (DebrisParameters *)(section + feature[2]);
        } else {
            parameters = WORD_AS_POINTER(DebrisParameters *, feature[2]);
        }
    } else {
        parameters = WORD_AS_POINTER(DebrisParameters *, feature[2]);
    }
    DebrisSet *set = debris_set_take(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    DebrisPiece *piece = set->pieces;
    unsigned int i;
    // @bug memory: each excess piece stores its node pointer over spins[0] in
    // the next set
    for (i = 0; i < count; i++, piece++, parameters++) {
        // @bug memory: node_add returns null for a mesh the file lacks or with
        // no node free, and the stores to node then write through null
        ModelNode *node =
            node_add(model->file, &model->nodes, parameters->mesh);
        piece->node = node;
        node->matrix = &piece->matrix;
        node->states = 0;
        node->alpha = 1.0F;
        piece->used = 0;
    }
    for (; i < DEBRIS_PIECES; i++, piece++) {
        piece->used = 0;
    }
    return feature + FEATURE_WORDS;
}

int *debris_feature_release(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    Model *model = units[index].model;
    DebrisSet *set = debris_set_find(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    DebrisPiece *piece = set->pieces;
    for (unsigned int i = 0; i < DEBRIS_PIECES; i++, piece++) {
        if (piece->node) {
            model_node_remove(model, piece->node);
            piece->node = 0;
        }
        piece->used = 0;
    }
    debris_set_release(state);
    return feature + FEATURE_WORDS;
}

// take the first free set for state. it returns null when none is free
DebrisSet *debris_set_take(ObjectState *state)
{
    DebrisSet *set = debris_sets;
    for (unsigned int i = 0; i < DEBRIS_SETS; i++, set++) {
        if (!set->used) {
            set->used = 1;
            set->owner = state;
            return set;
        }
    }
    return 0;
}

// return the first set that state holds, or null
DebrisSet *debris_set_find(ObjectState *state)
{
    DebrisSet *set = debris_sets;
    for (unsigned int i = 0; i < DEBRIS_SETS; i++, set++) {
        if (set->used && set->owner == state) {
            return set;
        }
    }
    return 0;
}

// free the first set that state holds, if any
void debris_set_release(ObjectState *state)
{
    DebrisSet *set = debris_sets;
    for (unsigned int i = 0; i < DEBRIS_SETS; i++, set++) {
        if (set->used && set->owner == state) {
            set->used = 0;
            return;
        }
    }
}

#include <stddef.h>
#include "file/pointer_word.h"
#include "debris/debris.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "model/file.h"
#include "object/command.h"
#include "object/drift.h"
#include "object/echo.h"
#include "object/feature.h"
#include "object/state.h"
#include "unit/unit.h"

void features_take(int index, int *feature);
void features_release(int index, int *feature);
void features_begin(int index, int *feature);
void features_enter(int index, int *feature);
void features_step(int index, int *feature);
void features_queue(int index, int *feature);
void features_stop(int index, int *feature);

// feature kind indexes this table. feature_handlers_fill replaces nulls with
// feature_skip
PhaseHandlers feature_handlers[FEATURE_KINDS] = {
    {NULL, NULL, NULL, NULL, debris_feature_clear, NULL, NULL},
    {NULL, NULL, NULL, NULL, debris_feature_start, NULL, NULL},
    {debris_feature_take, debris_feature_release, NULL, NULL,
     debris_feature_step, debris_feature_queue, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, drifts_feature_start_one, NULL, NULL},
    {drifts_feature_take, feature_skip, NULL, NULL, drifts_feature_step,
     drifts_feature_queue, NULL},
    {NULL, NULL, NULL, NULL, lease_fade_feature_step, NULL, NULL},
    {light_flicker_feature_take, light_flicker_feature_release, NULL, NULL,
     light_flicker_feature_step, NULL, NULL},
    {NULL, NULL, NULL, NULL, light_flicker_feature_release, NULL, NULL},
    {echo_feature_take, echo_feature_release, NULL, NULL, echo_feature_step,
     echo_feature_queue, NULL},
    {NULL, NULL, NULL, NULL, echo_feature_start_on_touch, NULL, NULL},
    {spread_feature_take, spread_feature_release, NULL, NULL,
     spread_feature_step, spread_feature_queue, NULL},
    {elevator_gate_feature_take, elevator_gate_feature_release, NULL, NULL,
     elevator_gate_feature_step, elevator_gate_feature_queue, NULL},
    {mesh_set_feature_take, mesh_set_feature_release, NULL, NULL,
     mesh_set_feature_step, mesh_set_feature_queue, NULL},
    {NULL, NULL, NULL, NULL, NULL, mesh_slot_feature_place, NULL},
    {NULL, NULL, NULL, NULL, NULL, mesh_slot_feature_place_on_base, NULL},
    {NULL, NULL, NULL, NULL, NULL, mesh_slot_feature_alpha, NULL},
    {NULL, NULL, NULL, NULL, NULL, mesh_slot_feature_fade_in, NULL},
    {NULL, NULL, NULL, NULL, NULL, mesh_slot_feature_fade_out, NULL},
    {NULL, NULL, NULL, NULL, mesh_slot_feature_morph_aim, NULL, NULL},
    {NULL, NULL, NULL, NULL, mesh_slot_feature_morphs_fade, NULL, NULL},
    {NULL, NULL, NULL, NULL, mesh_slot_feature_alpha_envelope, NULL, NULL},
    {debris_trails_feature_take, debris_trails_feature_release, NULL, NULL,
     NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, bursts_feature_reset, NULL, NULL},
    {NULL, NULL, NULL, NULL, bursts_feature_step, bursts_feature_queue, NULL},
    {NULL, NULL, NULL, NULL, bursts_feature_start_at_strike, NULL, NULL},
    {NULL, NULL, NULL, NULL, bursts_feature_start_all, NULL, NULL},
    {dial_wheel_feature_take, dial_wheel_feature_release, NULL, NULL,
     dial_wheel_feature_step, dial_wheel_feature_queue, NULL},
    {NULL, NULL, NULL, NULL, mesh_slot_feature_alpha_rise, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, mesh_slot_feature_stretch, NULL},
    {timeline_feature_take, timeline_feature_release, NULL, NULL, NULL,
     timeline_feature_queue, NULL},
    {attachments_feature_take, attachments_feature_release, NULL, NULL,
     attachments_feature_step, attachments_feature_queue, NULL},
    {debris_scatter_feature_take, debris_scatter_feature_release, NULL, NULL,
     NULL, NULL, NULL},
    {feature_33_take, feature_skip, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, feature_skip, NULL, NULL},
    {NULL, NULL, NULL, NULL, feature_skip, NULL, NULL},
    {NULL, NULL, NULL, NULL, feature_skip, NULL, NULL},
    {NULL, NULL, NULL, NULL, feature_skip, feature_skip, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    {NULL, NULL, NULL, NULL, mesh_slot_feature_face_camera, NULL, NULL},
    {NULL, NULL, NULL, NULL, mesh_slot_feature_pulse, NULL, NULL},
    {NULL, NULL, NULL, NULL, channel_fade_feature_step, NULL, NULL},
    {NULL, NULL, NULL, NULL, mesh_slot_feature_alpha_fall, NULL, NULL},
    {NULL, NULL, NULL, NULL, swarm_feature_reset, NULL, NULL},
    {swarm_feature_take, NULL, NULL, NULL, swarm_feature_step,
     swarm_feature_queue, NULL},
    {NULL, NULL, NULL, NULL, swarm_feature_emit, NULL, NULL},
    {NULL, NULL, NULL, NULL, mesh_slot_feature_alpha_decay, NULL, NULL},
    {NULL, NULL, NULL, NULL, mesh_growth_feature_step,
     mesh_growth_feature_queue, NULL},
    {NULL, NULL, NULL, NULL, flipbooks_feature_step, flipbooks_feature_queue,
     NULL},
    {NULL, NULL, NULL, NULL, echo_feature_start_at_strike, NULL, NULL},
};

void object_features_take(int index)
{
    __declspec(align(16)) Matrix saved;
    Unit *unit = &units[index];
    int *features = object_states[units[index].record].features;
    int kind = features[0];
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    feature_handlers_fill();
    if (kind == FEATURES_LIST) {
        char *section = model_file_section_1(unit->file);
        if (section) {
            features_take(index, (int *)(section + features[1]));
        } else {
            features_take(index, WORD_AS_POINTER(int *, features[1]));
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void features_take(int index, int *feature)
{
    while (*feature != COMMANDS_END) {
        feature = feature_handlers[*feature].take(index, feature);
    }
}

void object_features_release(int index)
{
    __declspec(align(16)) Matrix saved;
    Unit *unit = &units[index];
    int *features = object_states[units[index].record].features;
    int kind = features[0];
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    feature_handlers_fill();
    if (kind == FEATURES_LIST) {
        char *section = model_file_section_1(unit->file);
        if (section) {
            features_release(index, (int *)(section + features[1]));
        } else {
            features_release(index, WORD_AS_POINTER(int *, features[1]));
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void features_release(int index, int *feature)
{
    while (*feature != COMMANDS_END) {
        feature = feature_handlers[*feature].release(index, feature);
    }
}

void object_features_begin(int index)
{
    __declspec(align(16)) Matrix saved;
    Unit *unit = &units[index];
    int *features = object_states[units[index].record].features;
    int kind = features[0];
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    feature_handlers_fill();
    if (kind == FEATURES_LIST) {
        char *section = model_file_section_1(unit->file);
        if (section) {
            features_begin(index, (int *)(section + features[1]));
        } else {
            features_begin(index, WORD_AS_POINTER(int *, features[1]));
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void features_begin(int index, int *feature)
{
    while (*feature != COMMANDS_END) {
        feature = feature_handlers[*feature].begin(index, feature);
    }
}

void object_features_enter(int index)
{
    __declspec(align(16)) Matrix saved;
    Unit *unit = &units[index];
    int *features = object_states[units[index].record].features;
    int kind = features[0];
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    feature_handlers_fill();
    if (kind == FEATURES_LIST) {
        char *section = model_file_section_1(unit->file);
        if (section) {
            features_enter(index, (int *)(section + features[1]));
        } else {
            features_enter(index, WORD_AS_POINTER(int *, features[1]));
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void features_enter(int index, int *feature)
{
    while (*feature != COMMANDS_END) {
        feature = feature_handlers[*feature].enter(index, feature);
    }
}

void object_features_step(int index)
{
    __declspec(align(16)) Matrix saved;
    Unit *unit = &units[index];
    int *features = object_states[units[index].record].features;
    int kind = features[0];
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    if (kind == FEATURES_LIST) {
        char *section = model_file_section_1(unit->file);
        if (section) {
            features_step(index, (int *)(section + features[1]));
        } else {
            features_step(index, WORD_AS_POINTER(int *, features[1]));
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void features_step(int index, int *feature)
{
    while (*feature != COMMANDS_END) {
        feature = feature_handlers[*feature].step(index, feature);
    }
}

void object_features_queue(int index)
{
    __declspec(align(16)) Matrix saved;
    Unit *unit = &units[index];
    int *features = object_states[units[index].record].features;
    int kind = features[0];
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    if (kind == FEATURES_LIST) {
        char *section = model_file_section_1(unit->file);
        if (section) {
            features_queue(index, (int *)(section + features[1]));
        } else {
            features_queue(index, WORD_AS_POINTER(int *, features[1]));
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void features_queue(int index, int *feature)
{
    while (*feature != COMMANDS_END) {
        feature = feature_handlers[*feature].queue(index, feature);
    }
}

void object_features_stop(int index)
{
    __declspec(align(16)) Matrix saved;
    Unit *unit = &units[index];
    int *features = object_states[units[index].record].features;
    int kind = features[0];
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(unit->matrices, unit->position);
    if (kind == FEATURES_LIST) {
        char *section = model_file_section_1(unit->file);
        if (section) {
            features_stop(index, (int *)(section + features[1]));
        } else {
            features_stop(index, WORD_AS_POINTER(int *, features[1]));
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void features_stop(int index, int *feature)
{
    while (*feature != COMMANDS_END) {
        feature = feature_handlers[*feature].stop(index, feature);
    }
}

void feature_handlers_fill(void)
{
    for (PhaseHandlers *handlers = feature_handlers;
         handlers < feature_handlers + FEATURE_KINDS; handlers++) {
        if (!handlers->take) {
            handlers->take = feature_skip;
        }
        if (!handlers->release) {
            handlers->release = feature_skip;
        }
        if (!handlers->begin) {
            handlers->begin = feature_skip;
        }
        if (!handlers->enter) {
            handlers->enter = feature_skip;
        }
        if (!handlers->step) {
            handlers->step = feature_skip;
        }
        if (!handlers->queue) {
            handlers->queue = feature_skip;
        }
        if (!handlers->stop) {
            handlers->stop = feature_skip;
        }
    }
}

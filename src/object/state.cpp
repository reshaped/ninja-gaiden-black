#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "debris/debris.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/command.h"
#include "object/drive.h"
#include "object/echo.h"
#include "object/feature.h"
#include "object/object.h"
#include "object/part.h"
#include "object/state.h"
#include "shadow/receiver.h"
#include "unit/unit.h"

void object_move_enter(int index)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    if (unit->move == unit->move_before) {
        return;
    }
    object_state_bind_move(unit);
    state->move_steps = 0;
    unit_shadow_receivers_release(index, 1);
    object_parts_keep(index);
    object_parts_setup(index);
    object_parts_load(unit);
    object_parts_restore(unit);
    unit_shadow_receivers_take(index, 0);
    object_features_enter(index);
}

void object_state_bind_move(Unit *unit)
{
    ObjectState *state = &object_states[unit->record];
    // section 1 starts with one offset per move
#ifdef NGB_ARM64
    char *entry = ngb::object_move(&unit->file->pack, unit->move);
#else
    char *section = model_file_section_1(unit->file);
    // @bug memory: if section 1 is missing, the offset lookup reads through
    // null
    char *entry = section + ((int *)section)[unit->move];
#endif
    if (*(int *)entry & OBJECT_MOVE_RULES) {
#ifdef NGB_ARM64
        state->rules = ngb::object_rules(&unit->file->pack, entry);
#else
        state->rules = (ObjectRulesHead *)entry;
        entry += sizeof(ObjectRulesHead);
#endif
    }
    state->drive = (DriveBlock *)entry;
    entry += sizeof(DriveBlock);
    state->setup = (int *)entry;
    entry += sizeof(ObjectCommand);
    state->features = (int *)entry;
    entry += sizeof(ObjectCommand);
    state->transitions = (ObjectCommand *)entry;
}

void object_place_on_carrier(int index)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    unsigned char carrier = unit->carrier;
    unsigned char part = unit->carrier_part;
    if (carrier == UNIT_NONE) {
        return;
    }
    matrix_push(0);
    matrix_load_at(units[carrier].matrices, units[carrier].position);
    if (part < UNIT_PARTS) {
        matrix_product(&matrix_current,
                       &units[carrier].matrices[UNIT_OWN_MATRICES + part],
                       &matrix_current);
    }
    matrix_current_get(&state->carrier_matrix);
    matrix_product(&matrix_current, &state->on_carrier, &matrix_current);
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    unit->position[0] = matrix_current._41;
    unit->position[1] = matrix_current._42;
    unit->position[2] = matrix_current._43;
    matrix_pop(1);
}

void object_state_step(int index)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    if (state->points) {
        ObjectPoint *point = state->points;
        matrix_stack_push();
        do {
            matrix_load_at(&unit->matrices[0], unit->position);
            if (state->part_count > point->part && point->part >= 0) {
                matrix_product(&matrix_current,
                               &unit->matrices[UNIT_OWN_MATRICES + point->part],
                               &matrix_current);
            }
            matrix_current_transform_point(point->point, point->offset);
            point = point->next;
        } while (point);
        matrix_pop(1);
    }
    object_parts_load(unit);
    if (unit->carrier != UNIT_NONE) {
        matrix_push(&state->carrier_matrix);
        matrix_invert_rigid();
        float z = unit->position[2];
        float y = unit->position[1];
        float x = unit->position[0];
        float sum = matrix_current._31 * z;
        sum += matrix_current._21 * y;
        sum += matrix_current._11 * x;
        matrix_current._41 = sum + matrix_current._41;
        sum = matrix_current._32 * z;
        sum += matrix_current._22 * y;
        sum += matrix_current._12 * x;
        matrix_current._42 = sum + matrix_current._42;
        sum = matrix_current._33 * z;
        sum += matrix_current._23 * y;
        sum += matrix_current._13 * x;
        matrix_current._43 = sum + matrix_current._43;
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 unit->matrices[0].m);
        matrix_current_get(&state->on_carrier);
        matrix_pop(1);
    }
    matrix_orthonormalize(&state->on_carrier);
    state->age++;
    state->move_steps++;
    state->shown_before = state->shown;
}

void objects_reset(void)
{
    // there are as many part drives as states
    for (int i = 0; i < OBJECTS; i++) {
        object_state_reset(&object_states[i]);
        part_drive_clear(&part_drives[i]);
    }
    feature_handlers_fill();
    debris_sets_reset();
    object_lights_reset();
    Echo *echo = echoes;
    // @bug logic: echo never advances, so only echoes[0] is freed
    for (int i = 0; i < ECHOES; i++) {
        echo->used = 0;
        echo->state = 0;
    }
    mesh_sets_reset();
    for (int i = 0; i < UNITS; i++) {
        carrier_keys[i].family = UNIT_NO_FAMILY;
        carrier_keys[i].kind = CARRIER_KEY_NO_KIND;
        carrier_keys[i].number = CARRIER_KEY_NO_NUMBER;
    }
}

void object_state_reset(ObjectState *state)
{
    matrix_base_get(&state->carrier_matrix);
    matrix_base_get(&state->on_carrier);
    vector_set(&state->home, 0.0F, 0.0F, 0.0F, 1.0F);
    state->made = 0;
    state->shown = 1;
    state->shown_before = 1;
    state->next_move = 0;
    state->move_requested = 0;
    state->age = 0;
    state->move_steps = 0;
    state->clock = 0.0F;
    state->clock_rate = 1.0F;
    state->rules = 0;
    state->drive = 0;
    state->transitions = 0;
    state->setup = 0;
    state->part_count = 0;
    state->trigger = UNIT_NONE;
    // @bug logic: part drives keep their owner across resets. the next object
    // in this slot can run its predecessor's drive because part_drive_step uses
    // the first match. if all slots leak, part_drive_start loops forever
    if (state->taken[0].release) {
        state->taken[0].release(state->taken[0].taken);
        state->taken[0].release = 0;
    }
    state->taken[0].taken = 0;
    if (state->taken[1].release) {
        state->taken[1].release(state->taken[1].taken);
        state->taken[1].release = 0;
    }
    state->taken[1].taken = 0;
    vector_set(&state->shift, 0.0F, 0.0F, 0.0F, 0.0F);
    state->shift_steps = 0;
    // @hack redundant: the loop tests the head again
    if (state->points) {
        ObjectPoint *point = state->points;
        while (point) {
            ObjectPoint *next = point->next;
            point->used = 0;
            point->next = 0;
            point = next;
        }
        state->points = 0;
    }
    object_parts_reset(state, 1);
}

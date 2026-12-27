// when a move changes an object's parts, keep the nodes for meshes that the
// next move still uses

#include "file/pointer_word.h"
#include "game/data_file.h"
#include "game/world.h"
#include "map/frame.h"
#include "map/room.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "object/command.h"
#include "object/feature.h"
#include "object/info.h"
#include "object/object.h"
#include "object/state.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "unit/create.h"
#include "unit/remove.h"
#ifdef NGB_ARM64
#include "unit/none.h"
#endif
#include "unit/unit.h"

int kept_part_entries[UNIT_PARTS];
int kept_part_count;
ModelNode *kept_part_nodes[UNIT_PARTS];

ObjectInfo object_infos[OBJECTS];

void object_release(Unit *unit)
{
    int index = SHORT_VALUE(int, unit - units);
    object_state_reset(&object_states[unit->record]);
    ObjectInfo *info = &object_infos[unit->record];
    info->used = 0;
    info->info_byte = 0;
    info->part_count = 0;
    unit_ties_release(unit);
    if (unit->model) {
        object_features_stop(index);
        object_features_release(index);
        unit_shadow_receivers_release(index, 1);
        model_release(unit->model);
        unit->model = 0;
    }
    if (unit->second_model) {
        model_release(unit->second_model);
        unit->second_model = 0;
    }
    unit_reset(unit);
}

void object_parts_make(Unit *unit)
{
    unsigned char record = unit->record;
    for (int i = 0; i < object_states[record].part_count; i++) {
        ModelNode *node = node_add(unit->model->file, &unit->model->nodes,
                                   unit->part_entries[i]);
        unit->part_nodes[i] = node;
        // @bug memory: node_add returns null for a missing mesh or a full pool
        node->states = 0;
        node->matrix = unit->matrices;
        node->alpha = unit->alpha;
    }
}

void object_parts_restore(Unit *unit)
{
    unsigned char record = unit->record;
    ModelNodeList *list = &unit->model->nodes;
    int i;
    for (i = 0; i < object_states[record].part_count; i++) {
        unit->part_nodes[i] = 0;
    }
    for (int j = 0; j < kept_part_count; j++) {
        for (i = 0; i < object_states[record].part_count; i++) {
            if (kept_part_entries[j] == unit->part_entries[i] &&
                !unit->part_nodes[i]) {
                unit->part_nodes[i] = kept_part_nodes[j];
                break;
            }
        }
        if (i == object_states[record].part_count) {
            node_remove(list, kept_part_nodes[j]);
            kept_part_nodes[j] = 0;
        }
    }
    for (i = 0; i < object_states[record].part_count; i++) {
        if (!unit->part_nodes[i]) {
            ModelNode *node = node_add(unit->model->file, &unit->model->nodes,
                                       unit->part_entries[i]);
            unit->part_nodes[i] = node;
            // @bug memory: node can be null, as in object_parts_make
            node->states = 0;
            node->matrix = unit->matrices;
            node->alpha = unit->alpha;
        }
    }
}

void object_parts_keep(int index)
{
    ObjectState *state = &object_states[units[index].record];
    for (unsigned int i = 0; i < state->part_count; i++) {
        kept_part_nodes[i] = units[index].part_nodes[i];
        kept_part_entries[i] = units[index].part_entries[i];
        state->parts[i].used = 0;
    }
    kept_part_count = state->part_count;
}

int object_make(const ObjectPlacement *placement)
{
    int index = 0;
    while (index < UNITS && units[index].family != UNIT_NO_FAMILY) {
        index++;
    }
    if (index == UNITS) {
        return UNITS;
    }
    int record = 0;
    while (record < OBJECTS && object_infos[record].used) {
        record++;
    }
    if (record == OBJECTS) {
        return UNITS;
    }
    Unit *unit = &units[index];
    ObjectInfo *info = &object_infos[record];
    ObjectState *state = &object_states[record];
    unit_reset(unit);
    unit->fresh = 1;
    unit->family = UNIT_OBJECT;
    unit->casts_shadow = 0;
    unit->kind = placement->kind;
    unit->move = placement->move;
    unit->number = placement->number;
    unit->record = record;
    vector_copy3(&unit->positions[0], &placement->position);
    matrix_copy(unit->matrices, &placement->matrix);
    if (stage_id_count() != placement->stage && placement->room != ROOM_NONE) {
        unit->stage = placement->stage;
        unit->room = placement->room;
    }
    unit_bind(unit);
    if (unit->model && unit->file) {
        int count = model_part_count(unit->model);
        if (count) {
            unit->part_count = count;
        }
        // @hack redundant: an info_byte of 0, replaced below
        info->info_byte = 0;
        info->part_count = 0;
        info->used = 1;
        info->info_byte = placement->info_byte;
        object_state_reset(state);
        state->made = 1;
        // @hack redundant: next_move, move_requested, both matrices,
        // move_steps, age and clock set again after object_state_reset
        state->next_move = 0;
        state->move_requested = 0;
        matrix_copy_inline(&state->carrier_matrix, &matrix_base);
        matrix_copy_inline(&state->on_carrier, &matrix_base);
        vector_copy3(&state->home, &placement->position);
        state->move_steps = 0;
        state->age = 0;
        state->clock = 0.0F;
        object_state_bind_move(unit);
        state->part_count = 1;
        state->unit = unit;
        object_parts_setup(index);
        object_parts_load(unit);
        if (!unit->model) {
            object_state_reset(state);
            info->used = 0;
            info->info_byte = 0;
            info->part_count = 0;
        } else {
            object_parts_make(unit);
            UnitIndexByte index_byte = {(unsigned char)index};
            unit_setup_with_children(index_byte);
            object_features_take(index);
            object_features_begin(index);
            unit_shadow_receivers_take(index, 0);
            return index;
        }
    }
    unit_reset(unit);
    return UNITS;
}

#define PLACEMENT_RESET_MOVE 1

void object_placement_reset(ObjectPlacement *placement)
{
    vector_set(&placement->position, 0.0F, 0.0F, 0.0F, 1.0F);
    matrix_base_get(&placement->matrix);
    placement->kind = OBJECT_NO_KIND;
    placement->number = 0;
    placement->move = PLACEMENT_RESET_MOVE;
    placement->info_byte = 0;
    int count = 0;
    if (DATA_FILE) {
        int offset = DATA_FILE->stage_rows_added;
        if (offset) {
            count = *(int *)((char *)DATA_FILE + offset);
        }
    }
    placement->stage = count + STAGE_IDS;
    placement->room = ROOM_NONE;
}

void object_placement_pick_number(ObjectPlacement *placement)
{
    unsigned char kind_numbers[UNITS];
    unsigned int count = 0;
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && placement->kind == unit->kind) {
            kind_numbers[count++] = unit->number;
        }
    }
    unsigned int number;
    for (number = 0; number < UNITS; number++) {
        bool found = false;
        for (unsigned int j = 0; j < count; j++) {
            if (number == kind_numbers[j]) {
                found = true;
                break;
            }
        }
        if (!found) {
            break;
        }
    }
    placement->number = number;
}

static inline void object_move_request_unchecked(unsigned char index,
                                                 unsigned char move)
{
    ObjectState *state = &object_states[units[index].record];
    state->move_requested = 1;
    state->next_move = move;
}

int object_move_restart(ObjectPlacement *placement)
{
    int result = -1;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family != UNIT_OBJECT) {
            continue;
        }
        Unit *unit = &units[i];
        if (placement->kind == unit->kind &&
            placement->number == unit->number) {
            object_move_request_unchecked(i, placement->move);
            unit_shadow_receivers_release(i, 1);
            object_parts_keep(i);
            object_parts_setup(i);
            object_parts_load(unit);
            object_parts_restore(unit);
            unit_shadow_receivers_take(i, 0);
            object_features_enter(i);
            result = i;
            break;
        }
    }
    return result;
}

bool object_move_by(unsigned char index, const Vector *offset, int steps)
{
    if (index >= UNITS || !offset || steps < 0) {
        return false;
    }
    if (units[index].family != UNIT_OBJECT) {
        return false;
    }
    unsigned char record = units[index].record;
    // record indexes object_states, so the bound should be OBJECTS. valid
    // object records fit within both limits
    if (record >= UNITS) {
        return false;
    }
    ObjectState *state = &object_states[record];
    if (steps > 0) {
        vector_copy3(&state->shift, offset);
        vector_scale(&state->shift, &state->shift, 1.0F / steps);
        state->shift.w = 0.0F;
        state->shift_steps = steps;
        return true;
    }
    vector_set(&state->shift, 0.0F, 0.0F, 0.0F, 0.0F);
    state->shift_steps = 0;
    Vector moved;
    vector_set(&moved, offset->x, offset->y, offset->z, 0.0F);
    floats4_transform(&moved.x, &moved.x,
                      &map_frames[map_frame_current].to_world);
    units[index].position[0] += moved.x;
    units[index].position[1] += moved.y;
    units[index].position[2] += moved.z;
    return true;
}

void object_attach(ObjectPlacement *placement)
{
    Unit *unit = &units[placement->unit];
    unit->carrier = placement->carrier;
    unit->carrier_part = placement->part;
    matrix_push(0);
    matrix_load_at(&placement->matrix, placement->position_floats);
    matrix_current_get(&object_states[unit->record].on_carrier);
    matrix_pop(1);
    // @bug memory: for a UNIT_NONE carrier, the key is read past the units
#ifdef NGB_ARM64
    if (placement->carrier == UNIT_NONE) {
        // nothing reads the key's kind and number
        CarrierKey *key = &carrier_keys[placement->unit];
        key->family = UNIT_NONE_FAMILY;
        key->kind = unit_none_kind();
        key->number = 0;
        return;
    }
#endif
    carrier_keys[placement->unit].family = units[placement->carrier].family;
    carrier_keys[placement->unit].kind = units[placement->carrier].kind;
    carrier_keys[placement->unit].number = units[placement->carrier].number;
}

int object_move_request(unsigned char index, unsigned char move)
{
    ObjectState *state = &object_states[units[index].record];
    if (state->move_requested) {
        return 0;
    }
    state->move_requested = 1;
    state->next_move = move;
    return 1;
}

void object_parts_load(Unit *unit)
{
    unsigned char record = unit->record;
    object_infos[record].part_count = object_states[record].part_count;
    if (object_states[record].shown != object_states[record].shown_before) {
        unit->shown = object_states[record].shown;
    }
    int i;
    for (i = 0; i < object_states[record].part_count; i++) {
        unit->part_used[i] = object_states[record].parts[i].used;
        unit->part_entries[i] = object_states[record].parts[i].entry;
    }
    for (; i < UNIT_PARTS; i++) {
        unit->part_used[i] = 0;
    }
}

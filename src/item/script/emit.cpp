#include "item/aim.h"
#include "item/current.h"
#include "item/hand.h"
#include "item/placement.h"
#include "item/script/flow.h"
#include "item/script/hang.h"
#include "item/script/script.h"
#include "item/script/show.h"
#include "item/state.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "sound/play.h"
#include "sound/table.h"
#include "unit/unit.h"

void item_command_give_item(ItemGiveCommand **at)
{
    ItemGiveCommand *command = *at;
    character_hand_set_and_bring(item_current_index, command->item, 0,
                                 command->key);
    *at = command + 1;
}

void item_command_sound(ItemSoundCommand **at)
{
    ItemSoundCommand *command = *at;
    int sound;
    switch (command->mode) {
    case ITEM_SOUND_PLAY:
        item_unit_sound_start(command->sound);
        break;
    case ITEM_SOUND_BY_SURFACE:
        sound = sound_on_surface(command->sound,
                                 item_current_state->target_surface);
        if (sound >= 0) {
            item_unit_sound_start(sound);
        }
        break;
    case ITEM_SOUND_VARIANT:
        sound = sound_pick_variant(command->sound);
        if (sound >= 0) {
            item_unit_sound_start(sound);
        }
        break;
    case ITEM_SOUND_VARIANT_BY_SURFACE:
        sound = sound_pick_variant(command->sound);
        if (sound >= 0) {
            sound = sound_on_surface(sound, item_current_state->target_surface);
            if (sound >= 0) {
                item_unit_sound_start(sound);
            }
        }
        break;
    case ITEM_SOUND_STOP:
        channels_stop(command->sound);
        break;
    case ITEM_SOUND_STOP_UNIT:
        channels_stop_unit(item_current_index);
        break;
    }
    *at = command + 1;
}

int item_command_arrive(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    ItemState *state = item_current_state;
    Unit *unit = item_current_unit;
    int result;
    if (vector_distance(&state->target, &unit->positions[1]) <= state->speed) {
        state->next_point.x = state->target.x;
        state->next_point.y = state->target.y;
        state->next_point.z = state->target.z;
        unit->position[0] = state->next_point.x;
        unit->position[1] = state->next_point.y;
        unit->position[2] = state->next_point.z;
        item_unit_request(item_current_index, command->value);
        item_script_end();
        command = 0;
        result = 0;
    } else {
        command++;
        result = 1;
    }
    *at = command;
    return result;
}

int item_command_arrive_with_sound(ItemArriveSoundCommand **at)
{
    ItemArriveSoundCommand *command = *at;
    ItemState *state = item_current_state;
    Unit *unit = item_current_unit;
    int result;
    if (vector_distance(&state->target, &unit->positions[1]) <= state->speed) {
        state->next_point.x = state->target.x;
        state->next_point.y = state->target.y;
        state->next_point.z = state->target.z;
        unit->position[0] = state->next_point.x;
        unit->position[1] = state->next_point.y;
        unit->position[2] = state->next_point.z;
        if (!command->quiet) {
            item_unit_sound_start(command->sound);
        }
        item_unit_request(item_current_index, command->move);
        item_script_end();
        result = 0;
        command = 0;
    } else {
        command++;
        result = 1;
    }
    *at = command;
    return result;
}

void item_command_make_item(ItemMakeCommand **at)
{
    ItemMakeCommand *command = *at;
    ItemPlacement placement;
    item_placement_reset(&placement);
    Unit *unit = item_current_unit;
    switch (command->position_from) {
    case ITEM_MAKE_GIVEN:
        placement.position.x = command->position[0];
        placement.position.y = command->position[1];
        placement.position.z = command->position[2];
        placement.position.w = 1.0F;
        break;
    case ITEM_MAKE_KEPT:
        placement.position.x = item_current_state->limit.x;
        placement.position.y = item_current_state->limit.y;
        placement.position.z = item_current_state->limit.z;
        placement.position.w = 1.0F;
        break;
    case ITEM_MAKE_LIKE_UNIT:
    case ITEM_MAKE_ON_UNIT:
        placement.position = unit->positions[0];
        // @hack redundant: w set to 1, which the copy gave it
        placement.position.w = 1.0F;
        break;
    case ITEM_MAKE_IN_UNIT_SPACE:
        matrix_stack_push();
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_translate_xyz(command->position[0], command->position[1],
                             command->position[2]);
        matrix_rotate_z_radians(DEGREES_RADIANS(command->degrees[2]));
        matrix_rotate_y_radians(DEGREES_RADIANS(command->degrees[1]));
        matrix_rotate_x_radians(DEGREES_RADIANS(command->degrees[0]));
        placement.position.x = matrix_current.m[12];
        placement.position.y = matrix_current.m[13];
        placement.position.z = matrix_current.m[14];
        matrix_copy_inline(&placement.matrix, &matrix_current);
        matrix_pop(1);
        break;
    }
    switch (command->matrix_from) {
    case ITEM_MAKE_GIVEN: {
        // @hack redundant: a fourth angle, set to 0, that nothing reads
        int angles[4];
        angles[0] = angle_from_degrees_by_reciprocal(command->degrees[0]);
        angles[1] = angle_from_degrees_by_reciprocal(command->degrees[1]);
        angles[2] = angle_from_degrees_by_reciprocal(command->degrees[2]);
        angles[3] = 0;
        matrix_from_angles(&placement.matrix, angles);
        break;
    }
    case ITEM_MAKE_KEPT:
        matrix_copy_inline(&placement.matrix, &item_current_state->kept_matrix);
        break;
    case ITEM_MAKE_LIKE_UNIT:
    case ITEM_MAKE_ON_UNIT: {
        const Matrix *own = &unit->matrices[0];
        matrix_copy_inline(&placement.matrix, own);
        break;
    }
    }
    switch (command->carrier_from) {
    case ITEM_MAKE_GIVEN:
        placement.carrier = command->carrier;
        break;
    case ITEM_MAKE_KEPT:
        placement.carrier =
            item_states[units[(unsigned char)(unit - units)].record]
                .first_owner;
        break;
    case ITEM_MAKE_LIKE_UNIT:
        placement.carrier = unit->carrier;
        break;
    case ITEM_MAKE_ON_UNIT:
    case ITEM_MAKE_IN_UNIT_SPACE:
        placement.carrier = item_current_index;
        break;
    }
    switch (command->owner_from) {
    case ITEM_MAKE_GIVEN:
    case ITEM_MAKE_KEPT:
        placement.owner = command->owner;
        break;
    case ITEM_MAKE_LIKE_UNIT:
        placement.owner = item_current_state->owner;
        break;
    case ITEM_MAKE_ON_UNIT:
    case ITEM_MAKE_IN_UNIT_SPACE:
        placement.owner = item_current_index;
        break;
    }
    placement.item = command->item;
    placement.unit = command->unit;
    placement.move = command->move;
    placement.side = command->side;
    placement.info_byte = command->info_byte;
    item_placement_bring(&placement);
    *at = command + 1;
}

void item_command_keep_point(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    if (command->value == ITEM_KEEP_NEXT_POINT) {
        vector_copy3(&item_current_state->limit,
                     &item_current_state->next_point);
    } else {
        vector_copy3(&item_current_state->limit,
                     &item_current_unit->positions[0]);
    }
    matrix_copy_inline(&item_current_state->kept_matrix, &matrix_base);
    *at = command + 1;
}

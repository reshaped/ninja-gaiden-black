#include <stdlib.h>
#include "actor/actor.h"
#include "character/info.h"
#include "game/mode.h"
#include "game/play.h"
#include "item/current.h"
#include "item/hand.h"
#include "item/script/flow.h"
#include "item/script/hang.h"
#include "item/script/move.h"
#include "item/script/script.h"
#include "item/script/show.h"
#include "item/script/turn.h"
#include "item/script/velocity.h"
#include "item/state.h"
#include "item/unit.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"

static inline float item_unit_volume_nearest(Vector *nearest)
{
    return volumes_nearest(VOLUME_ITEM_SCRIPT, &item_current_unit->positions[0],
                           nearest);
}

void item_command_face_velocity(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    // @bug logic: matrix_rotation_toward normalizes velocity in place.
    // item_command_move passes a copy
    matrix_rotation_toward(&item_current_unit->matrices[0],
                           &item_current_state->velocity);
    *at = command + 1;
}

void item_command_fade_on_ryu(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    Unit *unit = item_current_unit;
    if (unit->carrier != UNIT_NONE &&
        units[unit->carrier].family == UNIT_CHARACTER &&
        units[unit->carrier].kind == CHAR_RYU) {
        float alpha = player_alpha_kept;
        if (alpha < 1.0F && !world_paused) {
            unit->alpha *= alpha;
        }
    }
    *at = command + 1;
}

void item_command_move_to_volume(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    Vector nearest;
    // @hack spelling: test the returned distance as !(0.0F > distance) instead
    // of distance >= 0.0F
    if (!(0.0F > item_unit_volume_nearest(&nearest))) {
        ItemState *state = item_current_state;
        vector_copy3(&item_current_unit->positions[0], &nearest);
        vector_copy3(&state->origin, &nearest);
        vector_copy3(&state->next_point, &nearest);
        state->origin.w = 1.0F;
        state->next_point.w = 1.0F;
    }
    *at = command + 1;
}

#define OFF_VOLUME_DISTANCE 0.01F

void item_command_test_off_volume(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    Vector nearest;
    if (item_unit_volume_nearest(&nearest) >= OFF_VOLUME_DISTANCE) {
        item_unit_request(item_current_index, command->value);
    }
    *at = command + 1;
}

#define SCATTER_HUNDREDTHS_PER_DEGREE 100.0F

void item_command_scatter_target(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    matrix_push_base();
    ItemState *state = item_current_state;
    Vector way;
    vector_subtract(&way, &state->target, &state->origin);
    way.w = 1.0F;
    __declspec(align(16)) Matrix turn;
    matrix_rotation_toward(&turn, &way);
    matrix_load(&turn);
    state->origin.w = 1.0F;
    matrix_current.m[12] = state->origin.x;
    matrix_current.m[13] = state->origin.y;
    matrix_current.m[14] = state->origin.z;
    matrix_rotate_z(angle_from_degrees_by_reciprocal(rand() % 360));
    matrix_rotate_y(angle_from_degrees_by_reciprocal(
        rand() % command->value * (1.0F / SCATTER_HUNDREDTHS_PER_DEGREE)));
    // @hack spelling: item_current_state is reread though state holds it,
    // and way is reused for the point ahead though that point can have its
    // own vector
    float distance = vector_distance(&item_current_state->target,
                                     &item_current_state->origin);
    matrix_current_point_ahead(&way, distance);
    vector_copy3(&item_current_state->target, &way);
    matrix_pop(1);
    *at = command + 1;
}

void item_command_count_for_owner(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    // @bug logic: owner indexes units. checking against the character record
    // limit excludes owners with indices of CHARACTERS or more
    if (item_current_state->owner < CHARACTERS) {
        character_hands[units[item_current_state->owner].record].brought++;
    }
    *at = command + 1;
}

void item_command_actor(ItemActorCommand **at)
{
    ItemActorCommand *command = *at;
    actor_take(item_current_unit, command->script, command->argument, 0, 0);
    *at = command + 1;
}

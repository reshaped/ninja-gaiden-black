#include <stdlib.h>
#include "camera/rig.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/current.h"
#include "item/script/flow.h"
#include "item/script/show.h"
#include "item/script/velocity.h"
#include "item/state.h"
#include "math/vector.h"
#include "unit/unit.h"

void item_command_shake_camera(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    camera_rig_shake_at(camera_system.current, command->value,
                        units[item_current_index].position);
    *at = command + 1;
}

void item_command_random(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    unsigned char range = (unsigned char)command->value;
    // @bug arithmetic: the test reads the whole word, but the range is its low
    // byte. for a nonzero multiple of 0x100, rand() % range divides by zero
    if (command->value == 0) {
        range = 1;
    }
    item_current_state->random = rand() % range;
    *at = command + 1;
}

void item_command_rumble(ItemRumbleCommand **at)
{
    ItemRumbleCommand *command = *at;
    if (command->point == ITEM_RUMBLE_UNPOSITIONED) {
        rumble_request_set(player_pads[0], command->kind, command->priority,
                           RUMBLE_NO_OWNER, 0);
    } else {
        const float *point;
        // @bug memory: the only command->point that selects Unit.points is
        // 0xffff, so the read is points[0xffff], far past the units. the rumble
        // reads it in every step it plays
        if (command->point != ITEM_RUMBLE_PART_INDEX) {
            point = units[item_current_index].position;
        } else {
            point = &units[item_current_index].points[command->point].x;
        }
        rumble_request_set(player_pads[0], command->kind, command->priority,
                           item_current_index, point);
    }
    *at = command + 1;
}

void item_command_rise_by_distance(ItemRiseByDistanceCommand **at)
{
    ItemRiseByDistanceCommand *command = *at;
    ItemState *state = item_current_state;
    float distance =
        vector_distance(&state->target, &item_current_unit->positions[0]);
    float height;
    if (distance <= command->near) {
        height = command->near_height;
    } else if (distance >= command->far) {
        height = command->far_height;
    } else {
        height = (distance - command->near) / (command->far - command->near) *
                     (command->far_height - command->near_height) +
                 command->near_height;
    }
    int rise_steps = (int)(distance / state->speed) >> 1;
    if (rise_steps == 0) {
        rise_steps = 1;
    }
    // the rise loses one share per step. total shares sum 1 through rise_steps
    int odd_extra = 0;
    if (rise_steps & 1) {
        odd_extra = rise_steps / 2 + 1;
    }
    int shares = (rise_steps >> 1) * (rise_steps + 1) + odd_extra;
    float share = height / shares;
    // @hack spelling: build limit in x, z, y, w order and add the whole vector
    // to velocity before replacing limit.y with -share
    state->limit.x = 0.0F;
    state->limit.z = 0.0F;
    state->limit.y = (rise_steps + 1) * share;
    state->limit.w = 1.0F;
    vector_add(&state->velocity, &state->velocity, &state->limit);
    state->limit.y = -share;
    state->acceleration.x = 0.0F;
    state->acceleration.y = 0.0F;
    state->acceleration.z = 0.0F;
    state->acceleration.w = 1.0F;
    *at = command + 1;
}

#include <string.h>
#include "character/actions.h"
#include "ai/aim.h"
#include "ai/decision.h"
#include "ai/route.h"
#include "ai/staged_program.h"
#include "character/blow.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/spaces.h"
#include "character/ground_fit.h"
#include "character/heading.h"
#include "character/hold.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/reset.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/strike.h"
#include "character/surface.h"
#include "character/touch.h"
#include "game/pads.h"
#include "input/pad.h"
#include "input/pad_queue.h"
#include "item/table.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

void decision_block_reset(DecisionBlock *block);

static inline void hang_reset(Hang *hang)
{
    hang->hung = 0;
    hang->released = 0;
    hang->part = UNIT_WHOLE;
    hang->index = UNITS;
    matrix_base_get(&hang->matrix);
    hang->unit = 0;
}

static inline void linked_units_reset(LinkedUnits *linked)
{
    linked->count = 0;
    for (int i = 0; i < LINKED_UNITS; i++) {
        linked->indices[i] = UNITS;
        linked->units[i] = 0;
    }
}

// @hack spelling: store code before offset_mode and point instead of calling
// decision_value_stand_on(value, DECISION_CODE_NONE)
static inline void decision_value_clear(DecisionValue *value)
{
    value->space = DECISION_SPACE_NONE;
    value->code = DECISION_CODE_NONE;
    value->offset_mode = DECISION_OFFSET_NONE;
    floats4_clear(value->point);
    value->offset[0] = 0.0F;
    value->offset[1] = 0.0F;
    value->offset[2] = 0.0F;
    value->offset_w = 0.0F;
}

void unit_state_restart(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    character_state_reset(unit->record);
    CharacterState *state = &character_states[unit->record];
    play_pad_reset(state->pad);
    vector_copy3(&state->decision.start_point, &unit->positions[0]);
    vector_copy3(&state->decision.last_point, &unit->positions[0]);
    vector_copy3(&state->decision.rest_point, &unit->positions[0]);
    vector_copy3(&state->decision.standing_point, &unit->positions[0]);
    unit_surface_up(unit, &state->heading_up.x);
    vector_copy3(&state->decision.ground_normal, &state->heading_up);
    vector_copy3(&state->decision.rest_normal, &state->heading_up);
    vector_copy3(&state->decision.snapshot.unit_point, &unit->positions[0]);
    matrix_copy(&state->decision.snapshot.unit_matrix, &unit->matrices[0]);
    unit_spaces_update(unit);
    if (unit->kind == CHAR_TANK) {
        ground_fit_reset();
    }
}

void unit_states_forget(unsigned short index)
{
    for (int i = 0; i < UNITS; i++) {
        if (index == i) {
            continue;
        }
        // @hack redundant: character_in_range_signed(i) repeats the loop's
        // range check. the loop can call character_at(i) directly
        Unit *unit = character_in_range_signed(i);
        if (!unit) {
            continue;
        }
        CharacterState *state = &character_states[unit->record];
        if (state->partner_set && index == state->partner) {
            state->partner_set = 0;
        }
        if (state->touch.state && index == state->touch.unit) {
            state->touch.state = TOUCH_NONE;
        }
        if (state->hold.state && index == state->hold.partner) {
            state->hold.state = HOLD_NONE;
        }
    }
}

#define STRUCK_OWNER_NONE 0xffff

void character_state_reset(unsigned short record)
{
    CharacterState *state = &character_states[record];
    memset(state, 0, sizeof(CharacterState));
    // @hack redundant: the fields the memset clears are set to 0 again
    state->pad = record == 0 ? player_pads[0] : PAD_STAND_IN;
    state->enabled = true;
    state->input_on = 0;
    state->kotei = 0;
    state->action = ACTION_NONE;
    state->action_next = ACTION_NONE;
    state->blow_stance_rule = STANCE_RULE_DEFAULT;
    state->position_mode = POSITION_NO_OFFSET;
    state->view_mode = VIEW_MODE_ACROSS;
    state->move_restart = 1;
    state->move_continued = 0;
    state->move_started = 0;
    state->part_shifted = 0;
    state->move_timed = 0;
    state->strike_continued = 0;
    state->program_mark = 0;
    state->move_repeats = 0;
    state->unk_11 = 0;
    state->move_part = MOVE_PART_NONE;
    state->rule_part = 0;
    state->previous_move = MOVE_NONE;
    state->rule_move = MOVE_NONE;
    state->loss_carried = 0.0F;
    vector_set(&state->rule_part_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->smoothed_travel, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->body_up, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->heading_up, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->axes_offset, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->drop_offset, 0.0F, 0.0F, 0.0F, 0.0F);
    matrix_base_get(&state->body_space);
    matrix_base_get(&state->body_space_inverse);
    matrix_base_get(&state->heading_space);
    matrix_base_get(&state->heading_space_inverse);
    state->move_steps = 0;
    state->class_steps = 0;
    state->action_steps = 0;
    state->motion_held_steps = 0;
    state->blow_steps = 0;
    state->defeat_ready_steps = 0;
    state->defeat_steps = 0;
    state->rule_action_steps = 0;
    state->enabled_steps = 0;
    state->menu_done_steps = 0;
    state->move_timed_steps = 0;
    state->start_steps = 0;
    state->chain_open_steps = 0;
    state->chain_closed_steps = 0;
    state->chain_open_steps_kept = 0;
    state->chain_idle_steps = 0;
    chain_counts_reset(&state->chain);
    state->action_countdown_over = 0;
    state->action_countdown = 0;
    state->unk_20a = 0;
    state->defeat = DEFEAT_NONE;
    state->defeat_aloft_entries = 0;
    state->defeat_deadline = 0;
    state->hang_carried = 0;
    vector_set(&state->hang_point, 0.0F, 0.0F, 0.0F, 0.0F);
    matrix_base_get(&state->hang_matrix);
    matrix_base_get(&state->hang_carry);
    surroundings_reset(&state->surroundings);
    state->wall_met = 0;
    state->wall_unit = UNIT_NONE;
    vector_set(&state->wall_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    state->hold_target.found = 0;
    state->hold_target.kept = 0;
    state->hold_target.first = 0;
    state->hold_target.unit = UNIT_NONE;
    state->hold_target.part = UNIT_WHOLE;
    state->hold_target.kind = OBJECT_CLASS_NONE;
    state->hold_target.mode = 0;
    vector_set(&state->hold_target.point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->hold_target.way, 0.0F, 1.0F, 0.0F, 0.0F);
    state->unused_transition = 0;
    vector_set(&state->snap_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->unk_3c0, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->away_direction, 0.0F, 1.0F, 0.0F, 0.0F);
    state->water_below = 0;
    state->water_below_copy = 0;
    state->water_far_below = 0;
    state->stick_quarter = STICK_QUARTER_REST;
    state->water_distance = 0.0F;
    vector_set(&state->water_up, 0.0F, 0.0F, 0.0F, 0.0F);
    state->slope_or_jump = 0;
    state->toward_point_set = 0;
    state->unk_402 = 0;
    state->carried_moves = 0;
    state->angled_jump_moves = 0;
    state->carried_heading = 0;
    state->carried_stick_angle = 0;
    vector_set(&state->toward_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->unk_420, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < CONTACT_NORMAL_HISTORY; i++) {
        state->contact_normals[i] = 0;
    }
    for (int i = 0; i < EDGE_HISTORY; i++) {
        state->ledges[i].found = 0;
        state->ledges[i].pushes_back = 0;
        state->ledges[i].clear_above = 0;
        state->ledges[i].brink_group_beyond = 0;
        vector_set(&state->ledges[i].point, 0.0F, 0.0F, 0.0F, 0.0F);
        state->brinks[i].found = 0;
        state->brinks[i].pushes_back = 0;
        state->brinks[i].clear_above = 0;
        state->brinks[i].brink_group_beyond = 0;
        vector_set(&state->brinks[i].point, 0.0F, 0.0F, 0.0F, 0.0F);
    }
    state->partner_set = 0;
    state->partner = UNITS;
    touch_clear(&state->touch);
    aim_reset(&state->aim);
    state->face_point_set = 0;
    state->face_point_kept = 0;
    state->face_turn_speed = 0.0F;
    vector_set(&state->face_point, 0.0F, 0.0F, 0.0F, 0.0F);
    state->goal_set = 0;
    state->goal_kept = 0;
    state->heading = 0;
    vector_set(&state->goal, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->direction, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->pull, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->action_travel, 0.0F, 0.0F, 0.0F, 0.0F);
    state->dealt = 0;
    state->dealt_action = ACTION_NONE;
    state->dealt_index = UNIT_NONE;
    state->dealt_unit = 0;
    state->hit_by.found = 0;
    state->hit_by.part = UNIT_WHOLE;
    state->hit_by.index = UNITS;
    state->hit_by.unit = 0;
    state->contact.kind = CONTACT_NONE;
    state->contact.part = UNIT_WHOLE;
    state->contact.part_key = 0;
    state->contact.word = 0;
    state->contact.index = UNITS;
    state->contact.unit = 0;
    state->streak_on = 0;
    state->streak = 0;
    state->streak_steps = 0;
    state->streak_index = UNITS;
    state->streak_unit = 0;
    state->items.count = 0;
    for (int i = 0; i < MOVE_ITEMS; i++) {
        state->items.items[i] = ITEM_NONE;
        state->items.numbers[i] = MOVE_ITEM_ANY_NUMBER;
    }
    blow_reset(&state->blow);
    hold_reset(&state->hold);
    hang_reset(&state->hang);
    linked_units_reset(&state->linked);
    state->stick.heading = 0;
    state->stick.push_heading = 0;
    state->stick.length = 0;
    state->stick.band = STICK_REST;
    pad_stand_in_reset(&state->stand_in);
    decision_block_reset(&state->decision);
    staged_program_reset(&state->decision.staged);
    CharacterSnapshot *snapshot = &state->decision.snapshot;
    snapshot->action = ACTION_NONE;
    snapshot->action_next = ACTION_NONE;
    snapshot->blow_stance_rule = STANCE_RULE_DEFAULT;
    snapshot->position_mode = POSITION_NO_OFFSET;
    snapshot->blow_pending = 0;
    snapshot->unit_held_end_state = 0;
    snapshot->dealt = 0;
    snapshot->dealt_index = UNIT_NONE;
    snapshot->unit_motion_request = 0;
    snapshot->move_repeats = 0;
    snapshot->move_part = MOVE_PART_NONE;
    snapshot->surroundings_found = 0;
    snapshot->hold_target_kept = 0;
    snapshot->hold_state = HOLD_NONE;
    snapshot->pad_drop_to_count = 0;
    snapshot->unit_motion_state = 0;
    snapshot->chain_started = 0;
    snapshot->chain_ended = 0;
    snapshot->chain_chained = 0;
    snapshot->chain_contacts = 0;
    snapshot->move_steps = 0;
    snapshot->class_steps = 0;
    snapshot->surface_tilt = 0;
    vector_set(&snapshot->action_travel, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&snapshot->smoothed_travel, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&snapshot->rule_part_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&snapshot->heading_up, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&snapshot->rest_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&snapshot->ground_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&snapshot->hold_target_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&snapshot->unit_point, 0.0F, 0.0F, 0.0F, 0.0F);
    matrix_base_get(&snapshot->unit_matrix);
    snapshot->stick.heading = 0;
    snapshot->stick.push_heading = 0;
    snapshot->stick.length = 0;
    snapshot->stick.band = STICK_REST;
    for (int i = 0; i < SNAPSHOT_HISTORY; i++) {
        snapshot->goal_set[i] = 0;
        snapshot->previous_action[i] = ACTION_NONE;
        snapshot->previous_action_next[i] = ACTION_NONE;
        snapshot->previous_class_steps[i] = 0;
    }
    for (int i = 0; i < RECENT_MOVES; i++) {
        state->decision.recent_moves[i].move = MOVE_NONE;
        state->decision.recent_moves[i].steps = 0;
    }
    state->decision.struck_streak = 0;
    state->decision.struck_owner = STRUCK_OWNER_NONE;
    state->decision.struck_move = MOVE_NONE;
    state->decision.struck_item_class = ITEM_NONE;
    state->decision.unk_528 = 0;
    state->decision.struck_rate = 0.0F;
    vector_set(&state->decision.start_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->decision.last_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->decision.last_direction, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->decision.ground_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->decision.rest_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->decision.rest_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->decision.last_travel, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->decision.last_across, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->decision.wall_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&state->decision.highest_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->decision.standing_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&state->decision.rule_offset, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < MOVE_COUNTS; i++) {
        state->decision.move_counts[i] = 0;
    }
    state->decision.streak_bonus = 0;
    state->struck_ahead = 0;
    state->unk_181 = 0;
    state->struck_ahead_steps = 0;
    vector_set(&state->struck_from, 0.0F, 0.0F, 0.0F, 0.0F);
    matrix_base_get(&state->struck_from_matrix);
}

void play_pad_reset(int pad)
{
    if (pad < 0 || pad >= PAD_PORTS) {
        return;
    }
    PlayPad *play_pad = &play_pads[pad];
    memset(play_pad, 0, sizeof(PlayPad));
    play_pad->held = pads[pad].held;
    // the open event starts at age zero here. pad_queue_restart starts it at
    // one
    // @hack redundant: head and tail cleared again after the memset
    play_pad->queue.head = 0;
    play_pad->queue.tail = 0;
}

void surroundings_reset(Surroundings *surroundings)
{
    surroundings->found = 0;
    surroundings->heading_in_range = 0;
    surroundings->ground_probed = 0;
    surroundings->on_passed_over = 0;
    surroundings->rest_unit = UNIT_NONE;
    surroundings->rest_part = UNIT_WHOLE;
    surroundings->rest_face = 0;
    surroundings->level_ground_face = 0;
    surroundings->ground_face = 0;
    surroundings->ahead_face = 0;
    surroundings->tilt = 0;
    surroundings->heading = 0;
    surroundings->heading_limit = 0;
    surroundings->level_ground_height = 0.0F;
    surroundings->ground_height = 0.0F;
    surroundings->ahead_distance = 0.0F;
    surroundings->headroom = 0.0F;
    surroundings->unk_2c = 0.0F;
    vector_set(&surroundings->normal, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&surroundings->rest_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&surroundings->rest_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&surroundings->level_ground_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&surroundings->ground_normal, 0.0F, 1.0F, 0.0F, 0.0F);
    vector_set(&surroundings->ahead_normal, 0.0F, 1.0F, 0.0F, 0.0F);
}

void aim_reset(Aim *aim)
{
    aim->state = AIM_NONE;
    aim->period = 0;
    aim->spread_shift = 0;
    aim->spread_step = 0;
    aim->lift_from = 0;
    aim->lift_shift = 0;
    aim->lift_stride = 0;
    aim->turn = 0;
    aim->tilt = 0;
    aim->reach = 0.0F;
    aim->lift = 0.0F;
    vector_set(&aim->point, 0.0F, 0.0F, 0.0F, 0.0F);
}

void blow_reset(Blow *blow)
{
    blow->pending = 0;
    blow->taken = 0;
    blow->kind = STRIKE_KIND_NONE;
    blow->part = UNIT_WHOLE;
    blow->part_key = 0;
    blow->side = 0;
    blow->face = 0;
    blow->stance = BLOW_STANCE_NONE;
    blow->unit_class = 0;
    blow->wall = 0;
    blow->near = 0;
    blow->own = 0;
    blow->hit_level = 0;
    blow->attacker_family = UNIT_NO_FAMILY;
    blow->jump_recent = 0;
    blow->special_attack_recent = 0;
    blow->slot_0_recent = 0;
    blow->queue_restart = 0;
    blow->wait_steps = 0;
    blow->slowed_steps = 0;
    blow->hit_cooldown = 0;
    blow->action = ACTION_IDLE;
    blow->hitter = UNITS;
    blow->attacker = UNITS;
    blow->owner = UNITS;
    blow->move = MOVE_NONE;
    blow->item_class = ITEM_NONE;
    blow->scale = 1.0F;
    vector_set(&blow->direction, 0.0F, 1.0F, 0.0F, 0.0F);
    blow->attacker_unit = 0;
    blow->owner_unit = 0;
    blow->reaction = 0;
    blow->items.count = 0;
    for (int i = 0; i < MOVE_ITEMS; i++) {
        blow->items.items[i] = ITEM_NONE;
        blow->items.numbers[i] = MOVE_ITEM_ANY_NUMBER;
    }
}

void hold_reset(Hold *hold)
{
    hold->state = HOLD_NONE;
    hold->fresh = 0;
    hold->kind = HOLD_KINDS;
    hold->takes_matrix = 0;
    hold->lapses = 0;
    hold->part = UNIT_WHOLE;
    hold->held_move = MOVE_NONE;
    hold->partner = UNITS;
    matrix_base_get(&hold->matrix);
    hold->unit = 0;
}

void pad_stand_in_reset(PadStandIn *stand_in)
{
    vector_set(&stand_in->stick, 0.0F, 0.0F, 1.0F, 0.0F);
    stand_in->stick_bands = STICK_REST;
    stand_in->gesture_count = 0;
    stand_in->press_count = 0;
    stand_in->slot_press_count = 0;
    stand_in->hold_count = 0;
    stand_in->slot_hold_count = 0;
    for (int i = 0; i < STAND_IN_LIST; i++) {
        stand_in->gestures[i] = 0;
        stand_in->presses[i] = 0;
        stand_in->slot_presses[i] = ITEM_NONE;
        stand_in->holds[i] = 0;
        stand_in->slot_holds[i] = ITEM_NONE;
    }
}

// character_state_reset initializes the rest of the decision block
void decision_block_reset(DecisionBlock *block)
{
    block->mode = DECISION_MODE_RUN;
    block->started = 0;
    block->settled = 0;
    block->level_ready = 0;
    block->area = ROUTE_NONE;
    block->aim_reset = 0;
    block->raised = 0;
    block->latch = 0;
    for (int i = 0; i < DECISION_VARIABLES; i++) {
        block->variables[i] = 0;
    }
    block->target = 0;
    block->other = 0;
    vector_set(&block->route_point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&block->area_point, 0.0F, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < DECISION_SITES; i++) {
        block->sites[i].reached = 0;
        block->sites[i].variable = DECISION_VARIABLES;
        block->sites[i].value = 0;
        block->sites[i].command = 0;
    }
    for (int i = 0; i < DECISION_VALUES; i++) {
        decision_value_clear(&block->values[i]);
    }
}

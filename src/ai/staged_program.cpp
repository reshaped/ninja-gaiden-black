#include <math.h>
#include "ai/aim.h"
#include "ai/decision.h"
#include "ai/staged_program.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/input.h"
#include "character/reset.h"
#include "character/state.h"
#include "game/pad_control.h"
#include "game/world.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// return codes for staged_command_run
#define STAGED_RUN_NEXT 0
#define STAGED_RUN_HOLD 1 // retry the same command next step
#define STAGED_RUN_WAIT 2
#define STAGED_RUN_CALL 3
#define STAGED_RUN_RETURN 4
#define STAGED_RUN_LOOP 5
#define STAGED_RUN_LOOP_END 6
#define STAGED_RUN_LEAVE 7

void staged_program_step(void);
int staged_command_run(int *argument, const unsigned char *command);
unsigned char *staged_program_skip_loop(unsigned char *p);
int staged_unit_test(unsigned char code, int value);
void staged_point_clear(int which);
void staged_point_set_direction(int which, unsigned short value);
void staged_point_set_listed(int which, unsigned short value);
void staged_point_set_unit(int which, unsigned short value);
void staged_point_set_unit_kind(int which, unsigned short kind,
                                unsigned char number);
void staged_point_set_still(int which);
void staged_point_heading(Matrix *out, int which);
void staged_character_matrix_or_base(Matrix *out, unsigned short index);
void staged_kind_matrix_or_base(Matrix *out, int kind, int number);
void staged_direction_offset(unsigned char direction, float *out, float amount);
void staged_point_move(int which, const Matrix *space, const float *offset);
void staged_points_apply(void);
void staged_point_where(float *out, StagedPoint *source);
void staged_step_vector(int step, Vector *out);

static inline void staged_point_reset(StagedPoint *source)
{
    source->kind = STAGED_NONE;
    source->number = 0;
    source->value = 0;
    floats4_clear(source->point);
}

// in bytes
unsigned char staged_command_lengths[STAGED_COMMANDS] = {
#include "ai/staged_program/staged_command_lengths.inc"
};

StagedProgram *staged_program_current;

// current command, never read
unsigned char *staged_command_current;

void staged_program_reset(StagedProgram *program)
{
    program->stick_bands = STICK_REST;
    program->running = 0;
    program->started = 0;
    program->aim_changed = 0;
    program->steps_up = 0;
    program->steps_down = 0;
    for (int i = 0; i < STAGED_POINTS; i++) {
        staged_point_reset(&program->points[i]);
    }
    program->listed = 0;
    program->labels = 0;
    program->at = 0;
    for (int i = 0; i < STAGED_STACK_DEPTH; i++) {
        program->stack[i].at = 0;
        program->stack[i].count = 0;
    }
    program->depth = 0;
    program->scene_camera_allowed = 0;
}

void staged_program_run(void)
{
    staged_program_current = &current_state->decision.staged;
    if (staged_program_current->running == 1 &&
        staged_program_current->labels) {
        staged_program_step();
        staged_points_apply();
        count_step(&staged_program_current->steps_up);
        if (staged_program_current->steps_down > 0) {
            staged_program_current->steps_down--;
        }
        staged_program_current->started = 1;
    }
}

// stop on a hold, wait or zero opcode. waits include the current step and last
// at least one step
void staged_program_step(void)
{
    StagedStackEntry *wait =
        &staged_program_current->stack[staged_program_current->depth];
    // @hack spelling: refresh program_at after each command and copy it for the
    // loop test instead of reading staged_program_current->at directly
    unsigned char **program_at = &staged_program_current->at;
    if (*program_at == wait->at) {
        if (wait->count >= 2) {
            wait->count--;
            return;
        }
        wait->at = 0;
        wait->count = 0;
    }
    for (unsigned char *at = *program_at; at && *at; at = *program_at) {
        unsigned char *command = *program_at;
        int argument;
        staged_command_current = command;
        int run = staged_command_run(&argument, command);
        StagedProgram *program = staged_program_current;
        program_at = &program->at;
        *program_at += staged_command_lengths[**program_at];
        switch (run) {
        case STAGED_RUN_HOLD:
            program->at = command;
            return;
        case STAGED_RUN_WAIT:
            program->stack[program->depth].at = *program_at;
            program->stack[program->depth].count = argument;
            return;
        case STAGED_RUN_CALL:
            program->stack[program->depth].at = *program_at;
            program->stack[program->depth].count = STAGED_STACK_CALL;
            program->at = program->labels[argument];
            // @bug logic: calls and loops fill the last stack slot without
            // advancing depth. RETURN unwinds to an earlier call or falls
            // through. LOOP_END uses the previous frame, even counting down
            // STAGED_STACK_CALL as iterations
            if (program->depth < STAGED_STACK_DEPTH - 1) {
                program->depth++;
            }
            break;
        case STAGED_RUN_RETURN:
            while (program->depth > 0) {
                program->depth--;
                if (program->stack[program->depth].count == STAGED_STACK_CALL) {
                    program->at = program->stack[program->depth].at;
                    program->stack[program->depth].at = 0;
                    program->stack[program->depth].count = 0;
                    break;
                }
            }
            break;
        case STAGED_RUN_LOOP:
            program->stack[program->depth].at = *program_at;
            program->stack[program->depth].count = argument;
            if (program->depth < STAGED_STACK_DEPTH - 1) {
                program->depth++;
            }
            break;
        case STAGED_RUN_LOOP_END:
            if (program->depth > 0) {
                if (program->stack[program->depth - 1].count == 0) {
                    program->at = program->stack[program->depth - 1].at;
                } else if (program->stack[program->depth - 1].count >= 2) {
                    program->at = program->stack[program->depth - 1].at;
                    program->stack[program->depth - 1].count--;
                } else {
                    program->depth--;
                    program->stack[program->depth].at = 0;
                    program->stack[program->depth].count = 0;
                }
            }
            break;
        case STAGED_RUN_LEAVE:
            if (program->depth > 0) {
                program->depth--;
            }
            program->at = staged_program_skip_loop(*program_at);
            program->stack[program->depth].at = 0;
            program->stack[program->depth].count = 0;
            break;
        }
    }
}

// return a STAGED_RUN_ code and write the wait duration, loop count or label to
// *argument as needed
int staged_command_run(int *argument, const unsigned char *command)
{
    // matrix operations require 16-byte alignment
    __declspec(align(16)) Matrix space;
    Vector offset;
    int result = STAGED_RUN_NEXT;
    switch (command[0]) {
    case STAGED_COMMAND_WAIT:
        result = STAGED_RUN_WAIT;
        *argument = command_word(command, 1);
        break;
    case STAGED_COMMAND_CALL:
        result = STAGED_RUN_CALL;
        *argument = command[1];
        break;
    case STAGED_COMMAND_RETURN:
        result = STAGED_RUN_RETURN;
        break;
    case STAGED_COMMAND_LOOP:
        result = STAGED_RUN_LOOP;
        *argument = command_word(command, 1);
        break;
    case STAGED_COMMAND_LOOP_END:
        result = STAGED_RUN_LOOP_END;
        break;
    case STAGED_COMMAND_LEAVE:
        result = STAGED_RUN_LEAVE;
        break;
    case STAGED_COMMAND_STICK_BANDS_SET:
        staged_program_current->stick_bands = command[1];
        break;
    case STAGED_COMMAND_POINT_CLEAR: {
        unsigned char which = command[1];
        staged_point_clear(which);
        if (which == STAGED_POINT_AIM) {
            staged_program_current->aim_changed = 1;
        }
        break;
    }
    case STAGED_COMMAND_POINT_DIRECTION: {
        unsigned char which = command[1];
        staged_point_set_direction(which, command_word(command, 2));
        if (which == STAGED_POINT_AIM) {
            staged_program_current->aim_changed = 1;
        }
        break;
    }
    case STAGED_COMMAND_POINT_LISTED: {
        unsigned char which = command[1];
        staged_point_set_listed(which, command[2]);
        if (which == STAGED_POINT_AIM) {
            staged_program_current->aim_changed = 1;
        }
        break;
    }
    case STAGED_COMMAND_POINT_UNIT: {
        unsigned char which = command[1];
        staged_point_set_unit(which, command[2]);
        if (which == STAGED_POINT_AIM) {
            staged_program_current->aim_changed = 1;
        }
        break;
    }
    case STAGED_COMMAND_POINT_UNIT_KIND: {
        unsigned char which = command[1];
        staged_point_set_unit_kind(which, command_word(command, 2), command[4]);
        if (which == STAGED_POINT_AIM) {
            staged_program_current->aim_changed = 1;
        }
        break;
    }
    case STAGED_COMMAND_POINT_STILL: {
        unsigned char which = command[1];
        staged_point_set_still(which);
        if (which == STAGED_POINT_AIM) {
            staged_program_current->aim_changed = 1;
        }
        break;
    }
    case STAGED_COMMAND_POINT_MOVE_HEADING: {
        unsigned char which = command[1];
        unsigned char direction = command[2];
        float amount = command[3] * COMMAND_TENTH;
        staged_point_heading(&space, which);
        staged_direction_offset(direction, &offset.x, amount);
        staged_point_move(which, &space, &offset.x);
        break;
    }
    case STAGED_COMMAND_POINT_MOVE_UNIT: {
        unsigned char which = command[1];
        unsigned char direction = command[3];
        float amount = command[4] * COMMAND_TENTH;
        staged_character_matrix_or_base(&space, command[2]);
        staged_direction_offset(direction, &offset.x, amount);
        staged_point_move(which, &space, &offset.x);
        break;
    }
    case STAGED_COMMAND_POINT_MOVE_UNIT_KIND: {
        unsigned char which = command[1];
        unsigned char direction = command[5];
        float amount = command[6] * COMMAND_TENTH;
        staged_kind_matrix_or_base(&space, command_word(command, 2),
                                   command[4]);
        staged_direction_offset(direction, &offset.x, amount);
        staged_point_move(which, &space, &offset.x);
        break;
    }
    case STAGED_COMMAND_POINT_OFFSET_HEADING: {
        unsigned char which = command[1];
        staged_point_heading(&space, which);
        offset.x = (signed char)command[2] * COMMAND_TENTH;
        offset.y = (signed char)command[3] * COMMAND_TENTH;
        offset.z = (signed char)command[4] * COMMAND_TENTH;
        // @hack redundant: all three offset commands set w, but only xyz
        // contribute to the move
        offset.w = 1.0F;
        staged_point_move(which, &space, &offset.x);
        break;
    }
    case STAGED_COMMAND_POINT_OFFSET_UNIT: {
        unsigned char which = command[1];
        staged_character_matrix_or_base(&space, command[2]);
        offset.x = (signed char)command[3] * COMMAND_TENTH;
        offset.y = (signed char)command[4] * COMMAND_TENTH;
        offset.z = (signed char)command[5] * COMMAND_TENTH;
        offset.w = 1.0F;
        staged_point_move(which, &space, &offset.x);
        break;
    }
    case STAGED_COMMAND_POINT_OFFSET_UNIT_KIND: {
        unsigned char which = command[1];
        staged_kind_matrix_or_base(&space, command_word(command, 2),
                                   command[4]);
        // @bug logic: bytes 4..6 supply the offset instead of 5..7. the unit
        // number doubles as offset.x and the last byte goes unused
        offset.x = (signed char)command[4] * COMMAND_TENTH;
        offset.y = (signed char)command[5] * COMMAND_TENTH;
        offset.z = (signed char)command[6] * COMMAND_TENTH;
        offset.w = 1.0F;
        staged_point_move(which, &space, &offset.x);
        break;
    }
    case STAGED_COMMAND_AIM_TURN:
        current_state->aim.turn = command[1] << COMMAND_ANGLE_SHIFT;
        break;
    case STAGED_COMMAND_AIM_TILT:
        current_state->aim.tilt = command[1] << COMMAND_ANGLE_SHIFT;
        break;
    case STAGED_COMMAND_AIM_REACH:
        current_state->aim.reach = (signed char)command[1] * COMMAND_TENTH;
        break;
    case STAGED_COMMAND_AIM_PERIOD:
        current_state->aim.period = command[1];
        break;
    case STAGED_COMMAND_AIM_LIFT:
        current_state->aim.lift = (signed char)command[1] * COMMAND_TENTH;
        break;
    case STAGED_COMMAND_AIM_LIFT_RANDOM: {
        float a = (signed char)command[1] * COMMAND_TENTH;
        float b = (signed char)command[2] * COMMAND_TENTH;
        float low;
        float range;
        if (a <= b) {
            low = a;
            range = b - a;
        } else {
            low = b;
            range = a - b;
        }
        current_state->aim.lift = random_fraction() * range + low;
        break;
    }
    case STAGED_COMMAND_SPREAD_SHIFT:
        current_state->aim.spread_shift = command[1];
        break;
    case STAGED_COMMAND_SPREAD_SHIFT_RANDOM:
        current_state->aim.spread_shift = random_below(command[1]);
        break;
    case STAGED_COMMAND_SPREAD_STEP:
        current_state->aim.spread_step = command[1];
        break;
    case STAGED_COMMAND_SPREAD_STEP_RANDOM: {
        int a = command[1];
        int b = command[2];
        int low;
        int range;
        if (a <= b) {
            low = a;
            range = b - a;
        } else {
            low = b;
            range = a - b;
        }
        current_state->aim.spread_step = random_below(range) + low;
        break;
    }
    case STAGED_COMMAND_AIM_LIFT_FROM:
        current_state->aim.lift_from = command[1];
        break;
    case STAGED_COMMAND_LIFT_SHIFT:
        current_state->aim.lift_shift = command[1];
        break;
    case STAGED_COMMAND_LIFT_SHIFT_RANDOM:
        current_state->aim.lift_shift = random_below(command[1]);
        break;
    case STAGED_COMMAND_LIFT_STRIDE:
        current_state->aim.lift_stride = command[1];
        break;
    case STAGED_COMMAND_LIFT_STRIDE_RANDOM: {
        int a = command[1];
        int b = command[2];
        int low;
        int range;
        if (a <= b) {
            low = a;
            range = b - a;
        } else {
            low = b;
            range = a - b;
        }
        current_state->aim.lift_stride = random_below(range) + low;
        break;
    }
    case STAGED_COMMAND_GESTURE:
        current_stand_in_gesture(command[1]);
        break;
    case STAGED_COMMAND_PRESS:
        current_stand_in_press(command[1]);
        break;
    case STAGED_COMMAND_SLOT_PRESS_CLASS:
        current_stand_in_slot_press_class(command_word(command, 1));
        break;
    case STAGED_COMMAND_SLOT_PRESS_COMPONENT:
        current_stand_in_slot_press_component(command[1]);
        break;
    case STAGED_COMMAND_HOLD:
        current_stand_in_hold(command[1]);
        break;
    case STAGED_COMMAND_SLOT_HOLD_CLASS:
        current_stand_in_slot_hold_class(command_word(command, 1));
        break;
    case STAGED_COMMAND_SLOT_HOLD_COMPONENT:
        current_stand_in_slot_hold_component(command[1]);
        break;
    case STAGED_COMMAND_STEPS_UP_CLEAR:
        staged_program_current->steps_up = 0;
        break;
    case STAGED_COMMAND_STEPS_DOWN_SET:
        staged_program_current->steps_down = command_word(command, 1);
        break;
    case STAGED_COMMAND_TEST_STEPS_UP_REACHED:
        // @hack redundant: this word already fits in an unsigned short, as in
        // TEST_STEPS_DOWN_REACHED
        if ((unsigned short)command_word(command, 1) >
            staged_program_current->steps_up) {
            result = STAGED_RUN_HOLD;
        }
        break;
    case STAGED_COMMAND_TEST_STEPS_DOWN_REACHED:
        if ((unsigned short)command_word(command, 1) <
            staged_program_current->steps_down) {
            result = STAGED_RUN_HOLD;
        }
        break;
    case STAGED_COMMAND_TEST_HELD:
        if (current_unit->motion_state != UNIT_MOTION_HELD) {
            result = STAGED_RUN_HOLD;
        }
        break;
    case STAGED_COMMAND_TEST_MOVE_CLASS:
    case STAGED_COMMAND_TEST_MOVE_SUBCLASS:
    case STAGED_COMMAND_TEST_ACTION:
        if (!staged_unit_test(command[0], command[1])) {
            result = STAGED_RUN_HOLD;
        }
        break;
    case STAGED_COMMAND_TEST_MOVE:
        if (!staged_unit_test(command[0], command_word(command, 1))) {
            result = STAGED_RUN_HOLD;
        }
        break;
    case STAGED_COMMAND_SCENE_CAMERA_ALLOWED_SET:
        staged_program_current->scene_camera_allowed = command[1];
        break;
    case STAGED_COMMAND_PAD_RECENTRE:
        pad_control.action = PAD_CONTROL_RECENTRE;
        break;
    case STAGED_COMMAND_EVENT_ENTRY_SELECT:
        if (command[1]) {
            event_entry_selected = command[3];
            model_camera_settings_index = command[2];
        } else {
            event_entry_selected = EVENT_ENTRY_NONE;
            model_camera_settings_index = 0;
        }
        break;
    case STAGED_COMMAND_PROGRAM_MARK_SET:
        current_state->program_mark = command[1];
        break;
    }
    return result;
}

// resume after the enclosing loop or at the end of the program
unsigned char *staged_program_skip_loop(unsigned char *p)
{
    int depth = 1;
    while (*p) {
        switch (*p) {
        case STAGED_COMMAND_LOOP:
            depth++;
            break;
        case STAGED_COMMAND_LOOP_END:
            depth--;
            break;
        }
        p += staged_command_lengths[*p];
        if (depth == 0) {
            break;
        }
    }
    return p;
}

int staged_unit_test(unsigned char code, int value)
{
    // @hack spelling: set 1 conditionally instead of assigning each test result
    int result = 0;
    switch (code) {
    case STAGED_COMMAND_TEST_MOVE_CLASS:
        if (current_unit->move_class == value) {
            result = 1;
        }
        break;
    case STAGED_COMMAND_TEST_MOVE_SUBCLASS:
        if (current_unit->move_subclass == value) {
            result = 1;
        }
        break;
    case STAGED_COMMAND_TEST_MOVE:
        if (current_unit->move == value) {
            result = 1;
        }
        break;
    case STAGED_COMMAND_TEST_ACTION:
        if (current_state->action == value) {
            result = 1;
        }
        break;
    }
    return result;
}

// selected point source, or null for an invalid index
StagedPoint *staged_point(int which)
{
    // @hack spelling: switch on each source instead of checking the range and
    // indexing once
    StagedPoint *result = 0;
    switch (which) {
    case STAGED_POINT_STICK:
        result = &staged_program_current->points[STAGED_POINT_STICK];
        break;
    case STAGED_POINT_FACE:
        result = &staged_program_current->points[STAGED_POINT_FACE];
        break;
    case STAGED_POINT_AIM:
        result = &staged_program_current->points[STAGED_POINT_AIM];
        break;
    case STAGED_POINT_FROM:
        result = &staged_program_current->points[STAGED_POINT_FROM];
        break;
    case STAGED_POINT_GOAL:
        result = &staged_program_current->points[STAGED_POINT_GOAL];
        break;
    }
    return result;
}

void staged_point_clear(int which)
{
    StagedPoint *source = staged_point(which);
    if (source) {
        staged_point_reset(source);
    }
}

void staged_point_set_direction(int which, unsigned short value)
{
    StagedPoint *source = staged_point(which);
    if (source) {
        staged_point_reset(source);
        source->kind = STAGED_DIRECTION;
        source->value = value;
    }
}

void staged_point_set_listed(int which, unsigned short value)
{
    StagedPoint *source = staged_point(which);
    if (source) {
        staged_point_reset(source);
        source->kind = STAGED_LISTED;
        source->value = value;
    }
}

void staged_point_set_unit(int which, unsigned short value)
{
    StagedPoint *source = staged_point(which);
    if (source) {
        staged_point_reset(source);
        source->kind = STAGED_UNIT;
        source->value = value;
    }
}

void staged_point_set_unit_kind(int which, unsigned short kind,
                                unsigned char number)
{
    StagedPoint *source = staged_point(which);
    if (source) {
        staged_point_reset(source);
        source->kind = STAGED_UNIT_KIND;
        source->number = number;
        source->value = kind;
    }
}

// copy STAGED_POINT_FROM. copying it onto itself resets it to the world origin
// before the read
void staged_point_set_still(int which)
{
    StagedPoint *source = staged_point(which);
    if (!source) {
        return;
    }
    // @hack spelling: copy into a local instead of using source->point
    float *point = source->point;
    staged_point_reset(source);
    staged_point_where(point,
                       &staged_program_current->points[STAGED_POINT_FROM]);
    source->kind = STAGED_STILL;
}

// write the horizontal rotation toward the source point, or matrix_base if the
// source is missing
void staged_point_heading(Matrix *out, int which)
{
    StagedPoint *source = staged_point(which);
    if (source) {
        Vector point;
        staged_point_where(&point.x, source);
        point.x -= current_unit->position[0];
        point.z -= current_unit->position[2];
        matrix_push_base();
        matrix_rotate_y_radians(atan2(point.x, point.z));
        matrix_current_get(out);
        matrix_pop(1);
        return;
    }
    matrix_base_get(out);
}

void staged_character_matrix_or_base(Matrix *out, unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (unit) {
        matrix_copy(out, unit->matrices);
    } else {
        matrix_base_get(out);
    }
}

void staged_kind_matrix_or_base(Matrix *out, int kind, int number)
{
    Unit *unit = unit_of_kind_number(kind, number);
    if (unit) {
        matrix_copy(out, unit->matrices);
    } else {
        matrix_base_get(out);
    }
}

void staged_direction_offset(unsigned char direction, float *out, float amount)
{
    Vector offset;
    vector_set_xyz(&offset, 0.0F, 0.0F, 0.0F);
    switch (direction) {
    case DECISION_DIRECTION_Z:
        offset.z = amount;
        break;
    case DECISION_DIRECTION_BACK_Z:
        offset.z = -amount;
        break;
    case DECISION_DIRECTION_X:
        offset.x = amount;
        break;
    case DECISION_DIRECTION_BACK_X:
        offset.x = -amount;
        break;
    case DECISION_DIRECTION_Y:
        offset.y = amount;
        break;
    case DECISION_DIRECTION_BACK_Y:
        offset.y = -amount;
        break;
    }
    floats3_copy(out, &offset.x);
}

void staged_point_move(int which, const Matrix *space, const float *offset)
{
    StagedPoint *source = staged_point(which);
    if (source) {
        Vector moved;
        matrix_push(space);
        matrix_current_transform_direction(&moved.x, offset);
        matrix_pop(1);
        staged_point_where(source->point, source);
        source->kind = STAGED_STILL;
        floats3_add(source->point, source->point, &moved.x);
    }
}

void staged_points_apply(void)
{
    CharacterState *state = current_state;
    StagedProgram *program = staged_program_current;
    Vector point;
    state->stand_in.stick_bands = program->stick_bands;
    staged_point_where(&point.x, &program->points[STAGED_POINT_STICK]);
    floats3_subtract(&state->stand_in.stick.x, &point.x,
                     current_unit->position);
    if (program->points[STAGED_POINT_FACE].kind != STAGED_NONE) {
        state->face_point_set = 1;
        staged_point_where(&state->face_point.x,
                           &program->points[STAGED_POINT_FACE]);
    } else {
        state->face_point_set = 0;
        state->face_point_kept = 0;
        state->face_turn_speed = 0.0F;
        floats4_clear(&state->face_point.x);
    }
    if (program->points[STAGED_POINT_GOAL].kind != STAGED_NONE) {
        state->goal_set = 1;
        staged_point_where(&state->goal.x, &program->points[STAGED_POINT_GOAL]);
    } else {
        state->goal_set = 0;
        floats4_clear(&state->goal.x);
    }
    if (program->aim_changed) {
        if (program->points[STAGED_POINT_AIM].kind != STAGED_NONE) {
            state->aim.state = AIM_POINT;
            staged_point_where(&state->aim.point.x,
                               &program->points[STAGED_POINT_AIM]);
        } else {
            aim_reset(&state->aim);
        }
        program->aim_changed = 0;
    }
}

void staged_point_where(float *out, StagedPoint *source)
{
    Vector point;
    vector_set(&point, 0.0F, 0.0F, 0.0F, 0.0F);
    switch (source->kind) {
    case STAGED_DIRECTION: {
        Vector step;
        staged_step_vector(source->value, &step);
        matrix_push(0);
        matrix_load_at(&current_state->heading_space, current_unit->position);
        matrix_current_transform_point(&point.x, &step.x);
        matrix_pop(1);
        break;
    }
    case STAGED_LISTED: {
        Vector *listed = staged_program_current->listed;
        if (listed) {
            vector_copy3(&point, &listed[source->value]);
        }
        break;
    }
    case STAGED_UNIT: {
        // @hack spelling: split character_in_range into a range check and
        // character_at
        Unit *unit = 0;
        if (source->value < UNITS) {
            unit = character_at(source->value);
        }
        if (unit) {
            floats3_copy(&point.x, unit->position);
        }
        break;
    }
    case STAGED_UNIT_KIND: {
        Unit *unit = unit_of_kind_number(source->value, source->number);
        if (unit) {
            floats3_copy(&point.x, unit->position);
        }
        break;
    }
    case STAGED_STILL:
        floats3_copy(&point.x, source->point);
        break;
    }
    floats3_copy(out, &point.x);
}

void staged_step_vector(int step, Vector *out)
{
    float x = 0.0F;
    float z = 0.0F;
    switch (step) {
    case STAGED_STEP_X:
    case STAGED_STEP_X << STAGED_STEP_SHIFT:
        x = 1.0F;
        break;
    case STAGED_STEP_BACK_Z:
    case STAGED_STEP_BACK_Z << STAGED_STEP_SHIFT:
        z = -1.0F;
        break;
    case STAGED_STEP_BACK_X:
    case STAGED_STEP_BACK_X << STAGED_STEP_SHIFT:
        x = -1.0F;
        break;
    case STAGED_STEP_X_Z:
    case STAGED_STEP_X_Z << STAGED_STEP_SHIFT:
        x = z = 1.0F;
        break;
    // @hack spelling: write z before x here and in STAGED_STEP_BACK_X_Z
    case STAGED_STEP_X_BACK_Z:
    case STAGED_STEP_X_BACK_Z << STAGED_STEP_SHIFT:
        z = -1.0F;
        x = 1.0F;
        break;
    case STAGED_STEP_BACK_X_BACK_Z:
    case STAGED_STEP_BACK_X_BACK_Z << STAGED_STEP_SHIFT:
        x = z = -1.0F;
        break;
    case STAGED_STEP_BACK_X_Z:
    case STAGED_STEP_BACK_X_Z << STAGED_STEP_SHIFT:
        z = 1.0F;
        x = -1.0F;
        break;
    default:
        z = 1.0F;
        break;
    }
    vector_set_xyz(out, x, 0.0F, z);
}

void staged_program_start(int index, int entry, unsigned char **labels)
{
    Unit *unit = character_in_range_signed(index);
    if (!unit) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    StagedProgram *program = &state->decision.staged;
    program->labels = labels;
    if (labels) {
        program->running = 1;
        program->at = labels[entry];
        state->pad = PAD_STAND_IN;
    } else {
        program->running = 0;
        program->at = 0;
        // @bug logic: ending the player's staged program restores port 0 even
        // when player_pads[0] selects a different port
        state->pad = index == 0 ? 0 : PAD_STAND_IN;
    }
}

void staged_program_points_set(int index, Vector *points)
{
    Unit *unit = character_in_range_signed(index);
    if (!unit) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->decision.staged.running) {
        state->decision.staged.listed = points;
    }
}

// part commands place, turn and show an object part each step. they are here,
// with the runners of the part commands and part steps

#include <math.h>
#include "camera/view.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "object/command.h"
#include "object/part.h"
#include "object/state.h"
#include "render/texture_animation.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// fixed step rate for part commands, independent of steps_per_second
#define STEPS_PER_SECOND 60.0F

typedef void (*PartCommandHandler)(int index, ObjectCommand *command, int part);
typedef int (*PartStepHandler)(int index, PartStep *step, int part);

void part_command_set_used(int index, ObjectCommand *command, int part);
void part_command_set_position(int index, ObjectCommand *command, int part);
void part_command_set_x(int index, ObjectCommand *command, int part);
void part_command_set_y(int index, ObjectCommand *command, int part);
void part_command_set_z(int index, ObjectCommand *command, int part);
void part_command_sweep_x(int index, ObjectCommand *command, int part);
void part_command_sweep_y(int index, ObjectCommand *command, int part);
void part_command_sweep_z(int index, ObjectCommand *command, int part);
void part_command_accelerate_x(int index, ObjectCommand *command, int part);
void part_command_accelerate_y(int index, ObjectCommand *command, int part);
void part_command_accelerate_z(int index, ObjectCommand *command, int part);
void part_command_move_to_position(int index, ObjectCommand *command, int part);
void part_command_turn_x(int index, ObjectCommand *command, int part);
void part_command_turn_y(int index, ObjectCommand *command, int part);
void part_command_turn_z(int index, ObjectCommand *command, int part);
void part_command_turn_x_degrees(int index, ObjectCommand *command, int part);
void part_command_turn_y_degrees(int index, ObjectCommand *command, int part);
void part_command_turn_z_degrees(int index, ObjectCommand *command, int part);
void part_command_sweep_turn_x(int index, ObjectCommand *command, int part);
void part_command_sweep_turn_y(int index, ObjectCommand *command, int part);
void part_command_sweep_turn_z(int index, ObjectCommand *command, int part);
void part_command_sweep_turn_x_degrees(int index, ObjectCommand *command,
                                       int part);
void part_command_sweep_turn_y_degrees(int index, ObjectCommand *command,
                                       int part);
void part_command_sweep_turn_z_degrees(int index, ObjectCommand *command,
                                       int part);
void part_command_set_entry(int index, ObjectCommand *command, int part);
void part_command_set_fade_level(int index, ObjectCommand *command, int part);
void part_command_sweep_fade_level(int index, ObjectCommand *command, int part);
float command_sweep(int index, const ObjectCommand *command);
void part_command_wave_turn_x(int index, ObjectCommand *command, int part);
void part_command_wave_turn_y(int index, ObjectCommand *command, int part);
void part_command_wave_turn_z(int index, ObjectCommand *command, int part);
void part_command_advance_clock(int index, ObjectCommand *command, int part);
void part_command_undo_object_turn(int index, ObjectCommand *command, int part);
void part_command_sweep_x_eased(int index, ObjectCommand *command, int part);
void part_command_sweep_y_eased(int index, ObjectCommand *command, int part);
void part_command_sweep_z_eased(int index, ObjectCommand *command, int part);
void part_command_use_between(int index, ObjectCommand *command, int part);
void part_command_sweep_y_quintic(int index, ObjectCommand *command, int part);
void part_command_scale_y_axis(int index, ObjectCommand *command, int part);
void part_command_turn_as_camera(int index, ObjectCommand *command, int part);
void part_command_scale_x_axis(int index, ObjectCommand *command, int part);
void part_command_face_camera_from_part(int index, ObjectCommand *command,
                                        int part);
void part_command_copy_part(int index, ObjectCommand *command, int part);
void part_command_set_z_bias(int index, ObjectCommand *command, int part);
void part_command_sweep_turn_x_eased(int index, ObjectCommand *command,
                                     int part);
void part_command_sweep_turn_y_eased(int index, ObjectCommand *command,
                                     int part);
void part_command_sweep_turn_z_eased(int index, ObjectCommand *command,
                                     int part);
void part_command_sweep_turn_x_degrees_eased(int index, ObjectCommand *command,
                                             int part);
void part_command_sweep_turn_y_degrees_eased(int index, ObjectCommand *command,
                                             int part);
void part_command_sweep_turn_z_degrees_eased(int index, ObjectCommand *command,
                                             int part);
void part_command_set_scroll(int index, ObjectCommand *command, int part);

// a share that goes from 0 to 1 and back over twice period, slow at each end
static inline float eased_share(float steps, float period)
{
    return (sin(steps / period * HALF_TURN_RADIANS - QUARTER_TURN_RADIANS) +
            1.0F) *
           0.5F;
}

PartCommandHandler part_command_handlers[PART_COMMANDS] = {
    part_command_set_used,
    part_command_set_position,
    part_command_set_x,
    part_command_set_y,
    part_command_set_z,
    part_command_sweep_x,
    part_command_sweep_y,
    part_command_sweep_z,
    part_command_move_to_position,
    part_command_turn_x,
    part_command_turn_y,
    part_command_turn_z,
    part_command_turn_x_degrees,
    part_command_turn_y_degrees,
    part_command_turn_z_degrees,
    part_command_sweep_turn_x,
    part_command_sweep_turn_y,
    part_command_sweep_turn_z,
    part_command_sweep_turn_x_degrees,
    part_command_sweep_turn_y_degrees,
    part_command_sweep_turn_z_degrees,
    part_command_set_entry,
    part_command_set_fade_level,
    part_command_accelerate_x,
    part_command_accelerate_y,
    part_command_accelerate_z,
    part_command_wave_turn_x,
    part_command_wave_turn_y,
    part_command_wave_turn_z,
    part_command_advance_clock,
    part_command_undo_object_turn,
    part_command_sweep_x_eased,
    part_command_sweep_y_eased,
    part_command_sweep_z_eased,
    part_command_spring_lean,
    part_command_turn_by_counter,
    part_command_use_between,
    part_command_sweep_y_quintic,
    part_command_sweep_fade_level,
    part_command_scale_y_axis,
    part_command_turn_as_camera,
    part_command_face_camera,
    part_command_scale_x_axis,
    part_command_face_camera_from_part,
    part_command_copy_part,
    part_command_set_z_bias,
    part_command_sweep_turn_x_eased,
    part_command_sweep_turn_y_eased,
    part_command_sweep_turn_z_eased,
    part_command_sweep_turn_x_degrees_eased,
    part_command_sweep_turn_y_degrees_eased,
    part_command_sweep_turn_z_degrees_eased,
    part_command_set_scroll,
    part_command_ease_y,
};

PartStepHandler part_step_handlers[PART_STEP_KINDS] = {
    part_step_turn_up,
    part_step_turn_down,
    part_step_rise,
    part_step_thrown,
    part_step_spin_up,
    part_step_spin,
    part_step_face_player,
    part_step_pin_turned,
    part_step_tilt_settle,
    part_step_sink,
    part_step_follow_previous,
    part_step_circuit,
    part_step_swing,
    part_step_swing_slow,
    part_step_face_player_snapped,
    part_step_origin,
    part_step_emit_toward_camera,
    part_step_sink_late,
    part_step_pin_entry_11,
    part_step_pin_entry_0,
};

ObjectCommand *part_commands_run(int index, ObjectCommand *list, int part)
{
    ObjectCommand *command = list;
    ObjectState *state = &object_states[units[index].record];
    matrix_copy_inline(&state->parts[part].matrix, &matrix_base);
    matrix_push_base();
    while (command->op != COMMANDS_END) {
        part_command_handlers[command->op](index, command, part);
        command++;
    }
    if (units[index].kind != SOBJ_GL_SAVE &&
        (units[index].motion_state != UNIT_MOTION_PLAYING ||
         part >= units[index].part_count)) {
        matrix_copy_inline(&state->unit->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
    }
    // @hack spelling: set unit after the copy. the assignment can also go first
    Unit *unit = state->unit;
    vector_copy(&unit->points[part],
                (const Vector *)&unit->matrices[UNIT_OWN_MATRICES + part]._41);
    matrix_pop(1);
    return command;
}

PartStep *part_step_run(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    matrix_copy_inline(&state->parts[part].matrix, &matrix_base);
    matrix_push_base();
    if (part_step_handlers[step->kind](index, step, part)) {
        matrix_copy_inline(&state->unit->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
        // @hack spelling: set unit after the copy. the assignment can
        // also go first
        Unit *unit = state->unit;
        vector_copy(
            &unit->points[part],
            (const Vector *)&unit->matrices[UNIT_OWN_MATRICES + part]._41);
    }
    matrix_pop(1);
    return step + 1;
}

void part_command_set_used(int index, ObjectCommand *command, int part)
{
    object_states[units[index].record].parts[part].used = command->words[0];
}

void part_command_set_position(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].position[0] = FIXED_FLOAT(command->words[0]);
    state->parts[part].position[1] = FIXED_FLOAT(command->words[1]);
    state->parts[part].position[2] = FIXED_FLOAT(command->words[2]);
}

void part_command_set_x(int index, ObjectCommand *command, int part)
{
    object_states[units[index].record].parts[part].position[0] =
        FIXED_FLOAT(command->words[0]);
}

void part_command_set_y(int index, ObjectCommand *command, int part)
{
    object_states[units[index].record].parts[part].position[1] =
        FIXED_FLOAT(command->words[0]);
}

void part_command_set_z(int index, ObjectCommand *command, int part)
{
    object_states[units[index].record].parts[part].position[2] =
        FIXED_FLOAT(command->words[0]);
}

void part_command_sweep_x(int index, ObjectCommand *command, int part)
{
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    float period = (float)command->words[2];
    object_states[units[index].record].parts[part].position[0] =
        (to - from) / period *
            (float)object_states[units[index].record].move_steps +
        from;
}

void part_command_sweep_y(int index, ObjectCommand *command, int part)
{
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    float period = (float)command->words[2];
    object_states[units[index].record].parts[part].position[1] =
        (to - from) / period *
            (float)object_states[units[index].record].move_steps +
        from;
}

void part_command_sweep_z(int index, ObjectCommand *command, int part)
{
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    float period = (float)command->words[2];
    object_states[units[index].record].parts[part].position[2] =
        (to - from) / period *
            (float)object_states[units[index].record].move_steps +
        from;
}

void part_command_accelerate_x(int index, ObjectCommand *command, int part)
{
    float seconds = (float)object_states[units[index].record].move_steps *
                    (1.0F / STEPS_PER_SECOND);
    float distance = FIXED_FLOAT(command->words[1]) * seconds * seconds * 0.5F;
    object_states[units[index].record].parts[part].position[0] =
        distance + FIXED_FLOAT(command->words[0]);
}

void part_command_accelerate_y(int index, ObjectCommand *command, int part)
{
    float seconds = (float)object_states[units[index].record].move_steps *
                    (1.0F / STEPS_PER_SECOND);
    float distance = FIXED_FLOAT(command->words[1]) * seconds * seconds * 0.5F;
    object_states[units[index].record].parts[part].position[1] =
        distance + FIXED_FLOAT(command->words[0]);
}

void part_command_accelerate_z(int index, ObjectCommand *command, int part)
{
    float seconds = (float)object_states[units[index].record].move_steps *
                    (1.0F / STEPS_PER_SECOND);
    float distance = FIXED_FLOAT(command->words[1]) * seconds * seconds * 0.5F;
    object_states[units[index].record].parts[part].position[2] =
        distance + FIXED_FLOAT(command->words[0]);
}

void part_command_move_to_position(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].position[3] = 1.0F;
    matrix_current._41 = state->parts[part].position[0];
    matrix_current._42 = state->parts[part].position[1];
    matrix_current._43 = state->parts[part].position[2];
}

void part_command_turn_x(int index, ObjectCommand *command, int part)
{
    matrix_rotate_x(command->words[0]);
}

void part_command_turn_y(int index, ObjectCommand *command, int part)
{
    matrix_rotate_y(command->words[0]);
}

void part_command_turn_z(int index, ObjectCommand *command, int part)
{
    matrix_rotate_z(command->words[0]);
}

void part_command_turn_x_degrees(int index, ObjectCommand *command, int part)
{
    matrix_rotate_x_radians(DEGREES_RADIANS(FIXED_FLOAT(command->words[0])));
}

void part_command_turn_y_degrees(int index, ObjectCommand *command, int part)
{
    matrix_rotate_y_radians(DEGREES_RADIANS(FIXED_FLOAT(command->words[0])));
}

void part_command_turn_z_degrees(int index, ObjectCommand *command, int part)
{
    matrix_rotate_z_radians(DEGREES_RADIANS(FIXED_FLOAT(command->words[0])));
}

// @bug arithmetic: here and in part_command_sweep_turn_y and _z, move_steps
// makes the division unsigned, so a downward sweep turns about 2^32 / words[2]
// too far. the excess is whole turns only if words[2] divides ANGLE_TURN, and
// even then converting so large an angle to float rounds it
void part_command_sweep_turn_x(int index, ObjectCommand *command, int part)
{
    matrix_rotate_x((command->words[1] - command->words[0]) *
                        object_states[units[index].record].move_steps /
                        command->words[2] +
                    command->words[0]);
}

void part_command_sweep_turn_y(int index, ObjectCommand *command, int part)
{
    matrix_rotate_y((command->words[1] - command->words[0]) *
                        object_states[units[index].record].move_steps /
                        command->words[2] +
                    command->words[0]);
}

void part_command_sweep_turn_z(int index, ObjectCommand *command, int part)
{
    matrix_rotate_z((command->words[1] - command->words[0]) *
                        object_states[units[index].record].move_steps /
                        command->words[2] +
                    command->words[0]);
}

void part_command_sweep_turn_x_degrees(int index, ObjectCommand *command,
                                       int part)
{
    matrix_rotate_x_radians(DEGREES_RADIANS(command_sweep(index, command)));
}

void part_command_sweep_turn_y_degrees(int index, ObjectCommand *command,
                                       int part)
{
    matrix_rotate_y_radians(DEGREES_RADIANS(command_sweep(index, command)));
}

void part_command_sweep_turn_z_degrees(int index, ObjectCommand *command,
                                       int part)
{
    matrix_rotate_z_radians(DEGREES_RADIANS(command_sweep(index, command)));
}

void part_command_set_entry(int index, ObjectCommand *command, int part)
{
    object_states[units[index].record].parts[part].entry = command->words[0];
}

void part_command_set_fade_level(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    if (state->parts[part].used && unit->part_nodes[part]) {
        unit->part_nodes[part]->fade_level = FIXED_FLOAT(command->words[0]);
    }
}

void part_command_sweep_fade_level(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    if (state->parts[part].used && unit->part_nodes[part]) {
        unit->part_nodes[part]->fade_level = command_sweep(index, command);
    }
}

// return the value of the command's sweep at the move's step
float command_sweep(int index, const ObjectCommand *command)
{
    float period = (float)command->words[2];
    return lerp(FIXED_FLOAT(command->words[0]), FIXED_FLOAT(command->words[1]),
                (float)object_states[units[index].record].move_steps / period);
}

// return the value of the command's eased sweep at the move's step
float command_sweep_eased(int index, const ObjectCommand *command)
{
    return lerp(
        FIXED_FLOAT(command->words[0]), FIXED_FLOAT(command->words[1]),
        eased_share((float)object_states[units[index].record].move_steps,
                    (float)command->words[2]));
}

// the same for words that are whole numbers
int command_sweep_eased_int(int index, const ObjectCommand *command)
{
    return (int)lerp(
        (float)command->words[0], (float)command->words[1],
        eased_share((float)object_states[units[index].record].move_steps,
                    (float)command->words[2]));
}

// sample a sine wave from -1 to 1 at clock + offset. the wave falls first and
// repeats every period steps
float object_clock_wave(int period, int offset, int index)
{
    float cycles =
        ((float)offset + object_states[units[index].record].clock) / period;
    return sin((cycles - floor(cycles)) * TURN_RADIANS - HALF_TURN_RADIANS);
}

void part_command_wave_turn_x(int index, ObjectCommand *command, int part)
{
    if (command->words[1]) {
        float wave =
            object_clock_wave(command->words[1], command->words[2], index);
        matrix_rotate_x_radians(angle_radians((short)command->words[0]) * wave);
    }
}

void part_command_wave_turn_y(int index, ObjectCommand *command, int part)
{
    if (command->words[1]) {
        float wave =
            object_clock_wave(command->words[1], command->words[2], index);
        matrix_rotate_y_radians(angle_radians((short)command->words[0]) * wave);
    }
}

void part_command_wave_turn_z(int index, ObjectCommand *command, int part)
{
    if (command->words[1]) {
        float wave =
            object_clock_wave(command->words[1], command->words[2], index);
        matrix_rotate_z_radians(angle_radians((short)command->words[0]) * wave);
    }
}

void part_command_advance_clock(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    float rate = FIXED_FLOAT(command->words[0]);
    state->clock_rate = rate;
    if (part == 0) {
        state->clock += rate;
    }
}

void part_command_undo_object_turn(int index, ObjectCommand *command, int part)
{
    matrix_load(&units[index].matrices[0]);
    matrix_invert_rigid();
}

void part_command_sweep_x_eased(int index, ObjectCommand *command, int part)
{
    object_states[units[index].record].parts[part].position[0] =
        command_sweep_eased(index, command);
}

void part_command_sweep_y_eased(int index, ObjectCommand *command, int part)
{
    object_states[units[index].record].parts[part].position[1] =
        command_sweep_eased(index, command);
}

void part_command_sweep_z_eased(int index, ObjectCommand *command, int part)
{
    object_states[units[index].record].parts[part].position[2] =
        command_sweep_eased(index, command);
}

void part_command_use_between(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int start = command->words[0];
    unsigned int end = command->words[1];
    if (start <= state->move_steps) {
        if (start <= end && end < state->move_steps) {
            state->parts[part].used = 0;
        } else {
            state->parts[part].used = 1;
        }
    }
}

void part_command_sweep_y_quintic(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    unsigned int period = command->words[2];
    float span = (float)command->words[2];
    float angle = (float)state->move_steps / span * HALF_TURN_RADIANS;
    if (state->move_steps <= period / 2) {
        float x = angle * (4.0F / TURN_RADIANS);
        state->parts[part].position[1] =
            (to - from) * x * x * x * x * x * 0.5F + from;
    } else {
        float x = (angle - HALF_TURN_RADIANS) * (4.0F / TURN_RADIANS);
        state->parts[part].position[1] =
            (x * x * x * x * x + 2.0F) * (to - from) * 0.5F + from;
    }
}

void part_command_scale_y_axis(int index, ObjectCommand *command, int part)
{
    float scale = FIXED_FLOAT(command->words[0]);
    matrix_current._21 *= scale;
    matrix_current._22 *= scale;
    matrix_current._23 *= scale;
}

void part_command_turn_as_camera(int index, ObjectCommand *command, int part)
{
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
}

void part_command_scale_x_axis(int index, ObjectCommand *command, int part)
{
    float scale = FIXED_FLOAT(command->words[0]);
    matrix_current._11 *= scale;
    matrix_current._12 *= scale;
    matrix_current._13 *= scale;
}

// the current matrix is left at the world's origin in the object's space, not
// at the part's position
void part_command_face_camera_from_part(int index, ObjectCommand *command,
                                        int part)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    if (state->unit) {
        unit = state->unit;
    }
    matrix_load_at(&unit->matrices[0], unit->position);
    __declspec(align(16)) Matrix to_world;
    matrix_copy_inline(&to_world, &matrix_current);
    matrix_product(&matrix_current,
                   &unit->matrices[UNIT_OWN_MATRICES + command->words[0]],
                   &matrix_current);
    Vector point;
    matrix_current_point_ahead(&point, FIXED_FLOAT(command->words[1]));
    Vector place;
    vector_subtract(&place, &camera.position, &point);
    vector_set_length(&place, &place, FIXED_FLOAT(command->words[2]));
    vector_add(&place, &place, &point);
    matrix_load_inverse(&to_world);
    matrix_transform_point_from_to(&matrix_current, &place.x,
                                   state->parts[part].position);
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_copy_inline(&unit->matrices[UNIT_OWN_MATRICES + part],
                       &matrix_current);
    vector_copy(&unit->points[part],
                (const Vector *)&unit->matrices[UNIT_OWN_MATRICES + part]._41);
}

void part_command_copy_part(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    matrix_copy(&unit->matrices[UNIT_OWN_MATRICES + part],
                &unit->matrices[UNIT_OWN_MATRICES + command->words[0]]);
    floats3_copy(state->parts[part].position,
                 &unit->matrices[UNIT_OWN_MATRICES + command->words[0]]._41);
    matrix_load(&unit->matrices[UNIT_OWN_MATRICES + command->words[0]]);
}

#define Z_BIAS_MASK 0xf

void part_command_set_z_bias(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    if (state->parts[part].used && units[index].part_nodes[part]) {
        state->parts[part].z_bias = command->words[0] & Z_BIAS_MASK;
    }
}

void part_command_sweep_turn_x_eased(int index, ObjectCommand *command,
                                     int part)
{
    matrix_rotate_x(command_sweep_eased_int(index, command));
}

void part_command_sweep_turn_y_eased(int index, ObjectCommand *command,
                                     int part)
{
    matrix_rotate_y(command_sweep_eased_int(index, command));
}

void part_command_sweep_turn_z_eased(int index, ObjectCommand *command,
                                     int part)
{
    matrix_rotate_z(command_sweep_eased_int(index, command));
}

void part_command_sweep_turn_x_degrees_eased(int index, ObjectCommand *command,
                                             int part)
{
    matrix_rotate_x_radians(
        DEGREES_RADIANS(command_sweep_eased(index, command)));
}

void part_command_sweep_turn_y_degrees_eased(int index, ObjectCommand *command,
                                             int part)
{
    matrix_rotate_y_radians(
        DEGREES_RADIANS(command_sweep_eased(index, command)));
}

void part_command_sweep_turn_z_degrees_eased(int index, ObjectCommand *command,
                                             int part)
{
    matrix_rotate_z_radians(
        DEGREES_RADIANS(command_sweep_eased(index, command)));
}

void part_command_set_scroll(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    if (state->move_steps == command->words[0] && unit->part_nodes[part]) {
        texture_animations_scroll_speed_set(unit->part_nodes[part]->animations,
                                            FIXED_FLOAT(command->words[1]),
                                            FIXED_FLOAT(command->words[2]));
    }
}

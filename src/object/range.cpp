// run DRIVE_RANGES lists. range commands move, turn and fade an object over a
// range of steps in its move

#include <math.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "game/mode.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/node.h"
#include "object/command.h"
#include "object/drive.h"
#include "object/part.h"
#include "object/state.h"
#include "unit/unit.h"

#define FADE_POINTS_END (-1) // part index that terminates the list

// a sphere on a part, in 16.16. the object fades as the camera nears it
struct FadePoint {
    int part;
    int point[4]; // x, y and z in the part's space, and a radius
    int near; // within this of the sphere, the object is gone
    int far; // beyond this, it is whole
};

ObjectCommand *range_commands_run(ObjectCommand *list, int index, int start,
                                  int end);
void range_mark_offset(int index, const ObjectCommand *command);
void range_mark_x(int index, const ObjectCommand *command);
void range_mark_y(int index, const ObjectCommand *command);
void range_mark_z(int index, const ObjectCommand *command);
void range_return_to_mark(int index);
void range_move_eased_x(int index, const ObjectCommand *command, int start,
                        int end);
void range_move_eased_y(int index, const ObjectCommand *command, int start,
                        int end);
void range_move_eased_z(int index, const ObjectCommand *command, int start,
                        int end);
void range_velocity_sweep_x(int index, const ObjectCommand *command, int start,
                            int end);
void range_velocity_sweep_y(int index, const ObjectCommand *command, int start,
                            int end);
void range_velocity_sweep_z(int index, const ObjectCommand *command, int start,
                            int end);
void range_turn_x(int index, const ObjectCommand *command);
void range_turn_y(int index, const ObjectCommand *command);
void range_turn_z(int index, const ObjectCommand *command);
void range_turn_spread_x(int index, const ObjectCommand *command, int start,
                         int end);
void range_turn_spread_y(int index, const ObjectCommand *command, int start,
                         int end);
void range_turn_spread_z(int index, const ObjectCommand *command, int start,
                         int end);
void range_turn_sweep_x(int index, const ObjectCommand *command, int start,
                        int end);
void range_turn_sweep_y(int index, const ObjectCommand *command, int start,
                        int end);
void range_turn_sweep_z(int index, const ObjectCommand *command, int start,
                        int end);
void range_alpha_scale(int index, const ObjectCommand *command);
void range_alpha_sweep(int index, const ObjectCommand *command, int start,
                       int end);
void object_fade_near_camera(int index, int offset);

void object_drive_ranges(int index, ObjectCommand *list)
{
    CommandCursor command;
    command_cursor_read(&command, list);
    while (command.op != RANGES_END) {
        switch (command.op) {
        case RANGES_COMMANDS: {
            int end = list->words[1];
            int start = *command.words;
            list = range_commands_run(command.next, index, start, end);
            break;
        }
        case RANGES_FADE_NEAR_CAMERA:
            object_fade_near_camera(index, command.first);
            break;
        }
        list++;
        command_cursor_read(&command, list);
    }
}

// run the commands from list if the move's step is from start to end, both
// counted. it returns their COMMANDS_END either way
ObjectCommand *range_commands_run(ObjectCommand *list, int index, int start,
                                  int end)
{
    int op = list->op;
    ObjectState *state = &object_states[units[index].record];
    bool active = true;
    if (state->move_steps < (unsigned int)start ||
        state->move_steps > (unsigned int)end) {
        active = false;
    }
    end++; // so that end - start counts the steps
    while (op != COMMANDS_END) {
        switch (op) {
        case RANGE_MARK_OFFSET:
            if (active) {
                range_mark_offset(index, list);
            }
            break;
        case RANGE_MARK_X:
            if (active) {
                range_mark_x(index, list);
            }
            break;
        case RANGE_MARK_Y:
            if (active) {
                range_mark_y(index, list);
            }
            break;
        case RANGE_MARK_Z:
            if (active) {
                range_mark_z(index, list);
            }
            break;
        case RANGE_RETURN_TO_MARK:
            if (active) {
                range_return_to_mark(index);
            }
            break;
        case RANGE_MOVE_X:
            if (active) {
                units[index].velocity[0] = (FIXED_FLOAT(list->words[1]) -
                                            FIXED_FLOAT(list->words[0])) /
                                           (end - start);
                units[index].velocity[1] = 0.0F;
                units[index].velocity[2] = 0.0F;
                units[index].velocity_w = 1.0F;
            }
            break;
        case RANGE_MOVE_Y:
            if (active) {
                float speed = (FIXED_FLOAT(list->words[1]) -
                               FIXED_FLOAT(list->words[0])) /
                              (end - start);
                units[index].velocity[0] = 0.0F;
                units[index].velocity[1] = speed;
                units[index].velocity[2] = 0.0F;
                units[index].velocity_w = 1.0F;
            }
            break;
        case RANGE_MOVE_Z:
            if (active) {
                float speed = (FIXED_FLOAT(list->words[1]) -
                               FIXED_FLOAT(list->words[0])) /
                              (end - start);
                units[index].velocity[0] = 0.0F;
                units[index].velocity[1] = 0.0F;
                units[index].velocity[2] = speed;
                units[index].velocity_w = 1.0F;
            }
            break;
        case RANGE_MOVE_EASED_X:
            if (active) {
                range_move_eased_x(index, list, start, end);
            }
            break;
        case RANGE_MOVE_EASED_Y:
            if (active) {
                range_move_eased_y(index, list, start, end);
            }
            break;
        case RANGE_MOVE_EASED_Z:
            if (active) {
                range_move_eased_z(index, list, start, end);
            }
            break;
        case RANGE_VELOCITY_SWEEP_X:
            if (active) {
                range_velocity_sweep_x(index, list, start, end);
            }
            break;
        case RANGE_VELOCITY_SWEEP_Y:
            if (active) {
                range_velocity_sweep_y(index, list, start, end);
            }
            break;
        case RANGE_VELOCITY_SWEEP_Z:
            if (active) {
                range_velocity_sweep_z(index, list, start, end);
            }
            break;
        case RANGE_TURN_X:
            if (active) {
                range_turn_x(index, list);
            }
            break;
        case RANGE_TURN_Y:
            if (active) {
                range_turn_y(index, list);
            }
            break;
        case RANGE_TURN_Z:
            if (active) {
                range_turn_z(index, list);
            }
            break;
        case RANGE_TURN_SPREAD_X:
            if (active) {
                range_turn_spread_x(index, list, start, end);
            }
            break;
        case RANGE_TURN_SPREAD_Y:
            if (active) {
                range_turn_spread_y(index, list, start, end);
            }
            break;
        case RANGE_TURN_SPREAD_Z:
            if (active) {
                range_turn_spread_z(index, list, start, end);
            }
            break;
        case RANGE_TURN_SWEEP_X:
            if (active) {
                range_turn_sweep_x(index, list, start, end);
            }
            break;
        case RANGE_TURN_SWEEP_Y:
            if (active) {
                range_turn_sweep_y(index, list, start, end);
            }
            break;
        case RANGE_TURN_SWEEP_Z:
            if (active) {
                range_turn_sweep_z(index, list, start, end);
            }
            break;
        // @hack spelling: RANGE_STOP sits out of order. its case could move
        // into sequence
        case RANGE_STOP:
            if (active) {
                units[index].velocity[0] = 0.0F;
                units[index].velocity[1] = 0.0F;
                units[index].velocity[2] = 0.0F;
                units[index].velocity_w = 1.0F;
            }
            break;
        case RANGE_ALPHA_SCALE:
            if (active) {
                range_alpha_scale(index, list);
            }
            break;
        case RANGE_ALPHA_SWEEP:
            if (active) {
                range_alpha_sweep(index, list, start, end);
            }
        }
        op = (++list)->op;
    }
    return list;
}

void range_mark_offset(int index, const ObjectCommand *command)
{
    ObjectState *state = &object_states[units[index].record];
    float x = FIXED_FLOAT(command->words[0]);
    float y = FIXED_FLOAT(command->words[1]);
    float z = FIXED_FLOAT(command->words[2]);
    floats3_copy(state->mark, units[index].position);
    state->mark[0] += x;
    state->mark[1] += y;
    state->mark[2] += z;
}

void range_mark_x(int index, const ObjectCommand *command)
{
    ObjectState *state = &object_states[units[index].record];
    float offset = FIXED_FLOAT(command->words[0]);
    floats3_copy(state->mark, units[index].position);
    state->mark[0] += offset;
}

void range_mark_y(int index, const ObjectCommand *command)
{
    ObjectState *state = &object_states[units[index].record];
    float offset = FIXED_FLOAT(command->words[0]);
    floats3_copy(state->mark, units[index].position);
    state->mark[1] += offset;
}

void range_mark_z(int index, const ObjectCommand *command)
{
    ObjectState *state = &object_states[units[index].record];
    float offset = FIXED_FLOAT(command->words[0]);
    floats3_copy(state->mark, units[index].position);
    state->mark[2] += offset;
}

void range_return_to_mark(int index)
{
    floats3_copy(units[index].position,
                 object_states[units[index].record].mark);
}

// the speed follows a half sine wave
//
// @bug logic: all three eased axes measure time from the start of the move.
// sweeps measure from the start of the range. starting later shifts the sampled
// part of the sine wave
void range_move_eased_x(int index, const ObjectCommand *command, int start,
                        int end)
{
    float span = end - start;
    float t = object_states[units[index].record].move_steps / span;
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    units[index].velocity[0] =
        (to - from) * cos(t * HALF_TURN_RADIANS - QUARTER_TURN_RADIANS) / span *
        QUARTER_TURN_RADIANS;
    units[index].velocity[1] = 0.0F;
    units[index].velocity[2] = 0.0F;
    units[index].velocity_w = 1.0F;
}

void range_move_eased_y(int index, const ObjectCommand *command, int start,
                        int end)
{
    float span = end - start;
    float t = object_states[units[index].record].move_steps / span;
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    units[index].velocity[1] =
        (to - from) * cos(t * HALF_TURN_RADIANS - QUARTER_TURN_RADIANS) / span *
        QUARTER_TURN_RADIANS;
    units[index].velocity[0] = 0.0F;
    units[index].velocity[2] = 0.0F;
    units[index].velocity_w = 1.0F;
}

void range_move_eased_z(int index, const ObjectCommand *command, int start,
                        int end)
{
    float span = end - start;
    float t = object_states[units[index].record].move_steps / span;
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    units[index].velocity[2] =
        (to - from) * cos(t * HALF_TURN_RADIANS - QUARTER_TURN_RADIANS) / span *
        QUARTER_TURN_RADIANS;
    units[index].velocity[0] = 0.0F;
    units[index].velocity[1] = 0.0F;
    units[index].velocity_w = 1.0F;
}

void range_velocity_sweep_x(int index, const ObjectCommand *command, int start,
                            int end)
{
    float from = FIXED_FLOAT(command->words[0]);
    float steps = object_states[units[index].record].move_steps - start;
    float product = steps * (FIXED_FLOAT(command->words[1]) - from);
    units[index].velocity[0] = product / (end - start) + from;
    units[index].velocity[1] = 0.0F;
    units[index].velocity[2] = 0.0F;
    units[index].velocity_w = 1.0F;
}

void range_velocity_sweep_y(int index, const ObjectCommand *command, int start,
                            int end)
{
    float from = FIXED_FLOAT(command->words[0]);
    float steps = object_states[units[index].record].move_steps - start;
    float product = steps * (FIXED_FLOAT(command->words[1]) - from);
    float velocity = product / (end - start) + from;
    units[index].velocity[0] = 0.0F;
    units[index].velocity[1] = velocity;
    units[index].velocity[2] = 0.0F;
    units[index].velocity_w = 1.0F;
}

void range_velocity_sweep_z(int index, const ObjectCommand *command, int start,
                            int end)
{
    float from = FIXED_FLOAT(command->words[0]);
    float steps = object_states[units[index].record].move_steps - start;
    float product = steps * (FIXED_FLOAT(command->words[1]) - from);
    float velocity = product / (end - start) + from;
    units[index].velocity[0] = 0.0F;
    units[index].velocity[1] = 0.0F;
    units[index].velocity[2] = velocity;
    units[index].velocity_w = 1.0F;
}

void range_turn_x(int index, const ObjectCommand *command)
{
    Unit *unit = &units[index];
    float degrees = FIXED_FLOAT(command->words[0]);
    matrix_push(&unit->matrices[0]);
    matrix_rotate_x_radians(DEGREES_RADIANS(degrees));
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_turn_y(int index, const ObjectCommand *command)
{
    Unit *unit = &units[index];
    float degrees = FIXED_FLOAT(command->words[0]);
    matrix_push(&unit->matrices[0]);
    matrix_rotate_y_radians(DEGREES_RADIANS(degrees));
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_turn_z(int index, const ObjectCommand *command)
{
    Unit *unit = &units[index];
    float degrees = FIXED_FLOAT(command->words[0]);
    matrix_push(&unit->matrices[0]);
    matrix_rotate_z_radians(DEGREES_RADIANS(degrees));
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_turn_spread_x(int index, const ObjectCommand *command, int start,
                         int end)
{
    Unit *unit = &units[index];
    float radians =
        DEGREES_RADIANS(FIXED_FLOAT(command->words[0])) / (end - start);
    matrix_push(&unit->matrices[0]);
    matrix_rotate_x_radians(radians);
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_turn_spread_y(int index, const ObjectCommand *command, int start,
                         int end)
{
    Unit *unit = &units[index];
    float radians =
        DEGREES_RADIANS(FIXED_FLOAT(command->words[0])) / (end - start);
    matrix_push(&unit->matrices[0]);
    matrix_rotate_y_radians(radians);
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_turn_spread_z(int index, const ObjectCommand *command, int start,
                         int end)
{
    Unit *unit = &units[index];
    float radians =
        DEGREES_RADIANS(FIXED_FLOAT(command->words[0])) / (end - start);
    matrix_push(&unit->matrices[0]);
    matrix_rotate_z_radians(radians);
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_turn_sweep_x(int index, const ObjectCommand *command, int start,
                        int end)
{
    Unit *unit = &units[index];
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    float steps = object_states[units[index].record].move_steps - start;
    float degrees = steps * (to - from) / (end - start) + from;
    matrix_push(&unit->matrices[0]);
    matrix_rotate_x_radians(DEGREES_RADIANS(degrees));
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_turn_sweep_y(int index, const ObjectCommand *command, int start,
                        int end)
{
    Unit *unit = &units[index];
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    float steps = object_states[units[index].record].move_steps - start;
    float degrees = steps * (to - from) / (end - start) + from;
    matrix_push(&unit->matrices[0]);
    matrix_rotate_y_radians(DEGREES_RADIANS(degrees));
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_turn_sweep_z(int index, const ObjectCommand *command, int start,
                        int end)
{
    Unit *unit = &units[index];
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    float steps = object_states[units[index].record].move_steps - start;
    float degrees = steps * (to - from) / (end - start) + from;
    matrix_push(&unit->matrices[0]);
    matrix_rotate_z_radians(DEGREES_RADIANS(degrees));
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
}

void range_alpha_scale(int index, const ObjectCommand *command)
{
    Unit *unit = &units[index];
    if (!world_paused) {
        unit->alpha *= FIXED_FLOAT(command->words[0]);
    }
}

void range_alpha_sweep(int index, const ObjectCommand *command, int start,
                       int end)
{
    float *alpha = &units[index].alpha;
    float from = FIXED_FLOAT(command->words[0]);
    if (!world_paused) {
        float steps = object_states[units[index].record].move_steps - start;
        *alpha *=
            steps * (FIXED_FLOAT(command->words[1]) - from) / (end - start) +
            from;
    }
}

// fade the object by whichever FadePoint of the list at offset fades it most.
// nothing fades while player_alpha_kept is 0 or the world is paused
void object_fade_near_camera(int index, int offset)
{
    Unit *unit = &units[index];
    float fade = 1.0F;
    if (player_alpha_kept == 0.0F) {
        return;
    }
    char *section = model_file_section_1(unit->file);
    FadePoint *entry;
    if (section) {
        entry = (FadePoint *)(section + offset);
    } else {
        entry = WORD_AS_POINTER(FadePoint *, offset);
    }
    for (; entry->part != FADE_POINTS_END; entry++) {
        Vector point;
        point.x = FIXED_FLOAT(entry->point[0]);
        point.y = FIXED_FLOAT(entry->point[1]);
        point.z = FIXED_FLOAT(entry->point[2]);
        point.w = FIXED_FLOAT(entry->point[3]);
        Vector placed;
        matrix_transform_point(unit->part_nodes[entry->part]->matrix, &placed.x,
                               &point.x);
        float distance = vector_distance(&placed, &camera.position);
        if (distance < FIXED_FLOAT(entry->near) + point.w) {
            fade = 0.0F;
            break;
        }
        float far = FIXED_FLOAT(entry->far);
        if (distance < far + point.w) {
            float width = far - FIXED_FLOAT(entry->near);
            float into = distance - point.w - FIXED_FLOAT(entry->near);
            float share_squared = into * into / (width * width);
            if (share_squared < fade) {
                fade = share_squared;
            }
        }
    }
    if (!world_paused) {
        unit->alpha *= fade;
    }
}

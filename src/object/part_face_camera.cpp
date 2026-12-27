// the part command that turns a part to the camera

#include <d3d8types.h>
#include "camera/view.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "object/part.h"
#include "object/state.h"
#include "render/color.h"
#include "render/pass_states.h"
#include "unit/unit.h"
#include "object/part_face_camera/values.inc"

void object_part_toward_camera(int index, int part);
void matrix_rotate_y_as_camera_clamped(void);
void part_queue_blend_color_white(ModelNode *node);

// how far the turn may stray either side of a half turn, in degrees
float camera_turn_half_width = CAMERA_TURN_HALF_WIDTH_INITIAL;

#define WHITE_BLEND_ENTRY 9 // the entry of the parts that blend with white

void part_command_face_camera(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    object_part_toward_camera(index, part);
    matrix_rotate_y_as_camera_clamped();
    for (unsigned int i = 0; i < state->part_count; i++) {
        if (state->parts[i].entry == WHITE_BLEND_ENTRY && unit->part_nodes[i]) {
            part_queue_blend_color_white(unit->part_nodes[i]);
        }
    }
}

#define TOWARD_CAMERA_DISTANCE 0.15F

// move the part toward the camera by TOWARD_CAMERA_DISTANCE and translate the
// current matrix to its new position
void object_part_toward_camera(int index, int part)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    matrix_push_base();
    matrix_load_at(&unit->matrices[0], unit->position);
    float *point = state->parts[part].position;
    Vector world;
    matrix_current_transform_point(&world.x, point);
    matrix_pop(1);
    Vector toward;
    toward.x = camera.position.x - world.x;
    toward.y = camera.position.y - world.y;
    toward.z = camera.position.z - world.z;
    vector_set_length(&toward, &toward, TOWARD_CAMERA_DISTANCE);
    __declspec(align(16)) Matrix inverse;
    matrix_inverse_rigid(&inverse, &unit->matrices[0]);
    point_transform_inline(&toward.x, &toward.x, &inverse);
    point[0] += toward.x;
    point[1] += toward.y;
    point[2] += toward.z;
    state->parts[part].position[3] = 1.0F;
    matrix_current._41 = point[0];
    matrix_current._42 = point[1];
    matrix_current._43 = point[2];
}

// apply camera yaw clamped to camera_turn_half_width degrees on either side of
// a half turn
void matrix_rotate_y_as_camera_clamped(void)
{
    float from = TURN_DEGREES / 2 - camera_turn_half_width;
    float to = camera_turn_half_width + TURN_DEGREES / 2;
    int angle = camera.angle_y & (ANGLE_TURN - 1);
    int low = angle_from_degrees_by_reciprocal(from);
    int high = angle_from_degrees_by_reciprocal(to);
    if (angle < low) {
        angle += ANGLE_TURN;
    }
    // @hack redundant: the test angle < low, false once the angle is wrapped,
    // and the test high <= ANGLE_TURN - 1 below, which every bound passes
    if (angle < low || high < angle) {
        // opposite the bounds' middle, where the nearer bound changes
        int opposite = (high + low) / 2 + ANGLE_HALF_TURN;
        if (high <= ANGLE_TURN - 1) {
            if (opposite > ANGLE_TURN - 1) {
                // never taken: at camera_turn_half_width's value, opposite
                // stays below a whole turn
                opposite -= ANGLE_TURN;
                angle = angle > opposite && angle < low ? low : high;
            } else {
                angle = angle > high && angle < opposite ? high : low;
            }
        } else {
            angle = angle > high && angle < opposite ? high : low;
        }
    }
    // @hack redundant: a wrap that neither bound nor an angle between needs
    if (angle > ANGLE_TURN - 1) {
        angle -= ANGLE_TURN;
    }
    matrix_rotate_y(angle);
}

// have part 0 of the node's mesh draw with a blend color of white
void part_queue_blend_color_white(ModelNode *node)
{
    PassStates *states = pass_states_find_or_add(&node->states, 0);
    if (!states) {
        return;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    command->kind = STATE_RENDER_STATE;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DRS_BLENDCOLOR;
    command->second = OPAQUE_WHITE;
    command->next = states->before;
    states->before = command;
    command++;
    state_command_count = command - state_commands;
}

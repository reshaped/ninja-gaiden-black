#include <math.h>
#include <string.h>
#include "character/actions.h"
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/settings.h"
#include "camera/subject.h"
#include "camera/view.h"
#include "character/state.h"
#include "collision/probe.h"
#include "collision/push_out.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "save/system_save.h"
#include "system/compiler.h"
#include "unit/unit.h"

void first_person_move(CameraRig *rig);
void first_person_look(CameraRig *rig);

// the heading of (x, z), from +z toward +x, in radians
static inline float heading_radians(float x, float z)
{
    return (atan2(x, z));
}

// local eye position for the unit's current move class
void unit_first_person_offset(Unit *unit, Vector *out)
{
    if (unit->move_class == MOVE_CLASS_UNDERWATER) {
        out->x = 0.02F;
        out->y = 0.7F;
    } else if (unit->move_class == MOVE_CLASS_AFLOAT) {
        out->x = -0.06F;
        out->y = 0.3F;
    } else {
        out->x = 0.0F;
        out->y = 1.5F;
    }
    out->z = 0.0F;
    out->w = 1.0F;
}

void camera_rig_first_person(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    CameraModeState *modes = &rig->modes;
    if (rig->starting) {
        rig->starting = 0;
        camera_rig_rates_reset(rig);
        // the target and the orbit ease by a quarter of the gap a step
        memset(&rig->slack.target, 0, sizeof(rig->slack.target));
        memset(&rig->slack.eye, 0, sizeof(rig->slack.eye));
        memset(&rig->slack.orbit, 0, sizeof(rig->slack.orbit));
        CameraPose *limit = &rig->limit;
        memset(limit, 0, sizeof(*limit));
        limit->target.w = 1.0F;
        limit->eye.w = 1.0F;
        rig->divisor.target.x = rig->divisor.target.y = rig->divisor.target.z =
            4.0F;
        rig->divisor.distance = 4.0F;
        rig->pose_solve = CAMERA_POSE_EYE_FROM_ORBIT;
        rig->approaching = 1;
        rig->unwall = rig->unk_8fe = rig->unk_8ff = 0;
        rig->goal.fov = CAMERA_FOV_DEFAULT;
        rig->divisor.tilt = 4;
        rig->divisor.turn = 4;
        modes->first_person_phase = FIRST_PERSON_MOVE;
        modes->first_person_steps = 0;
        modes->first_person_restart = 1;
        modes->first_person_entry = view->control_action;
        modes->first_person_blocked = 0;
    }
    do {
        if (modes->first_person_restart) {
            modes->first_person_restart = 0;
            modes->first_person_steps = 0;
        }
        switch (modes->first_person_phase) {
        case FIRST_PERSON_MOVE:
            first_person_move(rig);
            break;
        case FIRST_PERSON_HOLD:
            break;
        case FIRST_PERSON_LOOK:
            first_person_look(rig);
            break;
        default:
            camera_rig_request(rig->index, 0, CAMERA_MODE_FOLLOW);
            break;
        }
    } while (modes->first_person_restart);
    modes->first_person_steps++;
}

#define EYE_PROBE_BEYOND 0.3F // how far past the eased eye the probe runs
#define EYE_NEAR 3.0F // how near the goal's eye the move ends

void first_person_move(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    unsigned char subject = rig->system->subject.unit;
    rig->cut = 0;
    rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
    rig->pose_solve = CAMERA_POSE_EYE_FROM_ORBIT;
    bool probe = true;
    CameraPose *goal = &rig->goal;
    CameraPose *pose = &rig->pose;
    if ((!view->control_action && view->control_action_before &&
         (rig->modes.first_person_entry == PAD_CONTROL_STICK ||
          rig->modes.first_person_entry == PAD_CONTROL_MOVE)) ||
        (view->control_action && !view->control_action_before)) {
        Vector hit;
        if (rig->modes.aim_target_found &&
            (!rig->modes.aim_target_settings ||
             rig->modes.aim_target_settings->first_person_faces)) {
            // the subject view, turned about the subject's point to look the
            // way the aim target lies from it
            Vector look;
            Vector to_aim;
            vector_subtract(&look, &view->target, &view->eye);
            vector_subtract(&to_aim, &rig->modes.aim_target->positions[0],
                            &view->point);
            matrix_push_base();
            Vector target_offset;
            Vector eye_offset;
            vector_subtract(&target_offset, &view->target, &view->point);
            vector_subtract(&eye_offset, &view->eye, &view->point);
            matrix_rotate_y(
                ((int)(heading_radians(to_aim.x, to_aim.z) * RADIANS_TO_ANGLE) -
                 (int)(heading_radians(look.x, look.z) * RADIANS_TO_ANGLE)) &
                (ANGLE_TURN - 1));
            matrix_current_transform_direction_in_place(&target_offset.x);
            matrix_current_transform_direction_in_place(&eye_offset.x);
            vector_add(&goal->target, &target_offset, &view->point);
            vector_add(&goal->eye, &eye_offset, &view->point);
            matrix_pop(1);
        } else if (view->control_action && !view->control_action_before &&
                   rig->modes.first_person_entry == PAD_CONTROL_STICK) {
            // the subject's eyes, looking the way the subject lay from the old
            // goal's eye
            Vector to_point;
            to_point.x = view->point.x - goal->eye.x;
            float z = view->point.z - goal->eye.z;
            matrix_push_base();
            Vector offset;
            unit_first_person_offset(&units[subject], &offset);
            matrix_translate(units[subject].position);
            matrix_rotate_y(
                (int)(heading_radians(to_point.x, z) * RADIANS_TO_ANGLE));
            vector_copy3(&goal->eye, &offset);
            point_set(&goal->target, offset.x, offset.y, offset.z + 1.0F);
            matrix_current_transform_point_in_place(&goal->target.x);
            matrix_current_transform_point_in_place(&goal->eye.x);
            matrix_pop(1);
            probe = false;
        } else {
            vector_copy(&goal->target, &view->target);
            vector_copy(&goal->eye, &view->eye);
        }
        if (probe) {
            if (probe_segment_sight(&goal->target.x, &goal->eye.x, &hit, 0, 0,
                                    0)) {
                Vector to_hit;
                vector_subtract(&to_hit, &hit, &goal->target);
                float length = vector_length(&to_hit);
                if (length > FOLLOW_CLEARANCE) {
                    vector_set_length(&to_hit, &to_hit,
                                      length - FOLLOW_CLEARANCE);
                    vector_add(&goal->eye, &goal->target, &to_hit);
                } else {
                    vector_scale(&to_hit, &to_hit, FOLLOW_STOP_SHORT);
                    vector_subtract(&goal->eye, &hit, &to_hit);
                }
            }
            camera_rig_eye_settle(rig);
            {
                Vector sphere;
                vector_copy(&sphere, &goal->eye);
                sphere.w = FOLLOW_CLEARANCE;
                Vector push;
                if (sphere_push_out_rounds(&sphere.x, &push, 1)) {
                    vector_add(&goal->eye, &sphere, &push);
                }
            }
        }
    }
    // test the next point on the orbit. an obstruction switches easing to
    // the eye position and moves the eye past any surface blocking the goal
    {
        Vector hit;
        Vector target;
        vector_copy(&target, &pose->target);
        CameraPoseOrbit orbit;
        orbit.tilt = pose->tilt;
        orbit.turn = pose->turn;
        orbit.distance = pose->distance;
        CameraPose next;
        vector_copy(&next.target, &goal->target);
        vector_copy(&next.eye, &goal->eye);
        camera_pose_solve(&next, CAMERA_POSE_ORBIT_FROM_POINTS);
        float_approach(&target.x, next.target.x, rig->slack.target.x,
                       rig->divisor.target.x, rig->limit.target.x);
        float_approach(&target.y, next.target.y, rig->slack.target.y,
                       rig->divisor.target.y, rig->limit.target.y);
        float_approach(&target.z, next.target.z, rig->slack.target.z,
                       rig->divisor.target.z, rig->limit.target.z);
        angle_approach(&orbit.tilt, next.tilt, rig->slack.tilt,
                       rig->divisor.tilt, rig->limit.tilt);
        angle_approach(&orbit.turn, next.turn, rig->slack.turn,
                       rig->divisor.turn, rig->limit.turn);
        float_approach(&orbit.distance, next.distance, rig->slack.distance,
                       rig->divisor.distance, rig->limit.distance);
        vector_copy(&next.target, &target);
        next.tilt = orbit.tilt;
        next.turn = orbit.turn;
        next.distance = orbit.distance;
        camera_pose_solve(&next, CAMERA_POSE_EYE_FROM_ORBIT);
        Vector apart;
        vector_subtract(&apart, &goal->eye, &pose->eye);
        float probe_length = sqrt(vector_length_squared(&apart));
        vector_subtract(&apart, &next.eye, &pose->eye);
        float eased = sqrt(vector_length_squared(&apart));
        if (probe_length > eased + EYE_PROBE_BEYOND) {
            probe_length = eased + EYE_PROBE_BEYOND;
        }
        vector_set_length(&apart, &apart, probe_length);
        vector_add(&next.eye, &apart, &pose->eye);
        if (probe_segment_any_sight(&pose->eye.x, &next.eye.x)) {
            rig->modes.first_person_blocked = 1;
            if (probe_segment_sight(&goal->eye.x, &pose->eye.x, &hit, 0, 0,
                                    0)) {
                vector_subtract(&apart, &hit, &goal->eye);
                probe_length = sqrt(vector_length_squared(&apart));
                if (probe_length < FOLLOW_CLEARANCE) {
                    vector_copy(&pose->eye, &goal->eye);
                } else {
                    vector_set_length(&apart, &apart,
                                      probe_length - FOLLOW_CLEARANCE);
                    vector_add(&pose->eye, &goal->eye, &apart);
                }
                kept_view_matrix.kept = 1;
                kept_view_matrix.matrix = camera_matrices.view;
            }
        }
    }
    rig->pose_solve = rig->modes.first_person_blocked
                          ? CAMERA_POSE_ORBIT_FROM_POINTS
                          : CAMERA_POSE_EYE_FROM_ORBIT;
    if (vector_distance(&goal->eye, &pose->eye) < EYE_NEAR) {
        if (view->control_action != PAD_CONTROL_STICK &&
            view->control_action != PAD_CONTROL_MOVE) {
            // the mode that follows starts from the goal, its view held
            if (rig->modes.first_person_entry == PAD_CONTROL_STICK ||
                rig->modes.first_person_entry == PAD_CONTROL_MOVE) {
                camera_rig_resume(rig->index);
            } else {
                camera_rig_request(rig->index, 0, CAMERA_MODE_FOLLOW);
            }
            rig->starting = 1;
            rig->begin_from = CAMERA_BEGIN_GOAL;
            rig->modes.eye_held = 1;
            rig->modes.eye_hold_off = 0;
            vector_copy(&rig->modes.held_target, &goal->target);
            return;
        }
        // the look turns the goal's orbit
        camera_pose_solve(goal, CAMERA_POSE_ORBIT_FROM_POINTS);
        if (view->control_action == PAD_CONTROL_MOVE) {
            Vector offset;
            unit_first_person_offset(&units[subject], &offset);
            vector_copy(&goal->eye, &offset);
            point_set(&goal->target, offset.x, offset.y, offset.z + 1.0F);
            matrix_stack_push();
            matrix_load_at(&view->unit_matrix, units[subject].position);
            matrix_current_transform_point_in_place(&goal->eye.x);
            matrix_current_transform_point_in_place(&goal->target.x);
            matrix_pop(1);
            camera_pose_solve(goal, CAMERA_POSE_ORBIT_FROM_POINTS);
        }
        rig->modes.look_stick[1] = 0.0F;
        rig->modes.look_stick[0] = 0.0F;
        // @hack redundant: unk_d4 and unk_d8, which nothing reads
        rig->modes.unk_d4 = 0.0F;
        rig->modes.unk_d8 = 0.0F;
        rig->modes.first_person_phase = FIRST_PERSON_LOOK;
        rig->modes.first_person_zoomed = 0;
        rig->modes.first_person_restart = 1;
    }
}

#define LOOK_ZOOMED 3 // first_person_zoomed while zoomed in
#define ZOOM_FOV (15 * DEGREES_TO_RADIANS)
// the share of its speed the look keeps at ZOOM_FOV, rising evenly to all of it
// at CAMERA_FOV_DEFAULT
#define LOOK_SPEED_ZOOMED 0.15F
// the degrees a step the view tilts and turns at the stick's full throw
#define LOOK_TILT 1.6F
#define LOOK_TURN 2.0F
// extra turn in degrees on the first step. decays linearly over
// LOOK_START_STEPS
#define LOOK_START_TURN 15.0F
#define LOOK_START_STEPS 15.0F
// limit tilt to 70 degrees looking down and 80 looking up
#define LOOK_TILT_MOST 0x31c7
#define LOOK_TILT_LEAST (-0x38e3)

void first_person_look(CameraRig *rig)
{
    CameraModeState *modes = &rig->modes;
    CameraPose *goal = &rig->goal;
    CameraSubjectView *view = &rig->system->view;
    unsigned char subject = camera_system.subject.unit;
    // a stick at s, from 0 to 1, counts as 2s^3 - s^4, and one at -s as the
    // negative of that. look_stick eases toward it, and starts again from 0
    // once the stick is centred or changes sides
    float stick[2];
    for (int k = 0; k < 2; k++) {
        if (view->control_action != PAD_CONTROL_STICK) {
            stick[k] = pads[player_pads[0]].sticks[PAD_LEFT_STICK_Y + k];
        } else {
            stick[k] = pads[player_pads[0]].sticks[PAD_RIGHT_STICK_Y + k];
        }
        if (0.0F == stick[k] ||
            (stick[k] < 0.0F && modes->look_stick[k] >= 0.0F) ||
            (stick[k] >= 0.0F && modes->look_stick[k] < 0.0F)) {
            modes->look_stick[k] = 0.0F;
        }
        stick[k] *= 1.0F / PAD_STICK_FULL;
        float cube = stick[k] * stick[k] * stick[k];
        if (stick[k] > 0.0F) {
            stick[k] = cube * 2.0F - (stick[k] * cube);
        } else {
            stick[k] = (stick[k] * cube) + cube * 2.0F;
        }
        // @hack redundant: the ease here, with a barrier before each store,
        // repeats float_approach by hand
        float gap = stick[k] - modes->look_stick[k];
        if (gap > 0.0F) {
            float current = modes->look_stick[k] + gap * 0.125F;
            _ReadWriteBarrier();
            modes->look_stick[k] = current;
        } else if (gap < 0.0F) {
            float current = modes->look_stick[k] + gap * 0.125F;
            _ReadWriteBarrier();
            modes->look_stick[k] = current;
        }
        stick[k] = modes->look_stick[k];
    }
    rig->cut = 0;
    rig->goal_solve = CAMERA_POSE_TARGET_FROM_ORBIT;
    rig->pose_solve = CAMERA_POSE_EYE_FROM_ORBIT;
    if (pads[player_pads[0]].pressed & action_buttons(PAD_ACTION_CAMERA)) {
        modes->first_person_zoomed =
            modes->first_person_zoomed ? 0 : LOOK_ZOOMED;
    }
    if (view->action == ACTION_PAD_MOVE_ZOOM) {
        if (!modes->first_person_zoomed) {
            float_approach(&goal->fov, CAMERA_FOV_DEFAULT, 0.0F, 4.0F, 0.0F);
        } else {
            float_approach(&goal->fov, ZOOM_FOV, 0.0F, 4.0F, 0.0F);
        }
    }
    float turn_degrees = LOOK_TURN;
    float steps = modes->first_person_steps;
    if (steps < LOOK_START_STEPS) {
        turn_degrees =
            ((LOOK_START_STEPS - steps) * (1.0F / LOOK_START_STEPS)) *
                LOOK_START_TURN +
            LOOK_TURN;
    }
    float speed =
        ((goal->fov - ZOOM_FOV) * (1.0F / (CAMERA_FOV_DEFAULT - ZOOM_FOV))) *
            (1.0F - LOOK_SPEED_ZOOMED) +
        LOOK_SPEED_ZOOMED;
    float tilt = stick[0] * speed * LOOK_TILT;
    float turn = stick[1] * speed * turn_degrees;
    Unit *unit = &units[subject];
    Vector place;
    if (unit->move_class == MOVE_CLASS_UNDERWATER) {
        unit = &units[subject];
        place.x = 0.02F;
        place.y = 0.7F;
    } else if (unit->move_class == MOVE_CLASS_AFLOAT) {
        place.x = -0.06F;
        place.y = 0.3F;
    } else {
        place.x = 0.0F;
        place.y = 1.5F;
    }
    place.z = 0.0F;
    place.w = 1.0F;
    // @hack redundant: ahead turned and measured below, which nothing reads
    Vector ahead;
    vector_set(&ahead, 0.0F, 0.0F, 1.0F, 0.0F);
    matrix_stack_push();
    matrix_load_at(&view->unit_matrix, units[subject].position);
    matrix_current_transform_point_in_place(&place.x);
    matrix_current_transform_direction_in_place(&ahead.x);
    matrix_stack_pop();
    vector_copy3(&goal->eye, &place);
    // carry the goal target along with an attached subject
    //
    // @hack redundant: unit cannot be null. character_at(subject) would suffice
    if (unit && unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        CharacterState *state = &character_states[unit->record];
        if (state->hang_carried) {
            // @hack redundant: the carry gets copied before the push.
            // matrix_push(&state->hang_carry) takes the original directly
            Matrix carry;
            matrix_copy_inline(&carry, &state->hang_carry);
            matrix_push(&carry);
            matrix_current_transform_point_in_place(&goal->target.x);
            matrix_stack_pop();
            camera_pose_solve(goal, CAMERA_POSE_ORBIT_FROM_POINTS);
        }
    }
    if (!system_save.first_person_tilt_inverted) {
        goal->tilt += (int)((tilt * ANGLE_TURN) * -(1.0F / TURN_DEGREES));
    } else {
        goal->tilt += (int)((tilt * ANGLE_TURN) * (1.0F / TURN_DEGREES));
    }
    goal->turn += (int)((turn * ANGLE_TURN) * -(1.0F / TURN_DEGREES));
    int ahead_tilt;
    int ahead_turn;
    float ahead_length;
    vector_angles_and_length(&ahead_tilt, &ahead_turn, &ahead_length, &ahead);
    // @hack redundant: the tilt wrapped into one signed turn, which it never
    // leaves, as it is held within a quarter turn of level
    goal->tilt &= ANGLE_TURN - 1;
    if (goal->tilt > ANGLE_HALF_TURN) {
        goal->tilt -= ANGLE_TURN;
    }
    // @hack redundant: all three arms set the same tilt, so the branches
    // collapse to goal->tilt
    int angle;
    if (units[subject].move_class != MOVE_CLASS_UNDERWATER) {
        if (units[subject].move_class == MOVE_CLASS_AFLOAT) {
            angle = goal->tilt;
        } else {
            angle = goal->tilt;
        }
    } else {
        angle = goal->tilt;
    }
    goal->tilt = angle > LOOK_TILT_MOST ? LOOK_TILT_MOST : angle;
    goal->tilt = goal->tilt < LOOK_TILT_LEAST ? LOOK_TILT_LEAST : goal->tilt;
    if (camera_system.view.control_action != PAD_CONTROL_STICK &&
        camera_system.view.control_action != PAD_CONTROL_MOVE) {
        modes->first_person_phase = FIRST_PERSON_MOVE;
        modes->first_person_restart = 1;
    }
}

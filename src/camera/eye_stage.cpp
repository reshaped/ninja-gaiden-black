// check the view ahead of the subject against both stage geometry and object
// parts
#include <math.h>
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/rig.h"
#include "camera/settings.h"
#include "camera/subject.h"
#include "collision/probe.h"
#include "collision/push_out.h"
#include "math/angle.h"
#include "math/geometry.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "unit/unit.h"

void camera_follow_eye_stage_clear(CameraRig *rig);
void camera_follow_eye_turn_past(CameraRig *rig);

// a subject that moves no farther than this in a step is still
#define LOOK_STILL 0.025F
// look LOOK_FAR ahead along the motion when LOOK_PROBE_REACH is clear.
// when blocked or stationary, use LOOK_NEAR and stop short of the stage
#define LOOK_PROBE_REACH 2.0F
#define LOOK_NEAR 0.3F
#define LOOK_FAR 1.5F

// set look_point and test whether the stage blocks the view from the goal eye.
// a hit sets look_hit, look_hit_normal and look_eye_normal. while the stick
// steers, return 0 without probing
unsigned char camera_follow_look_probe(CameraRig *rig)
{
    CameraModeState *modes = &rig->modes;
    CameraSubjectView *view = &rig->system->view;
    float *eye = &rig->goal.eye.x;
    if (modes->stick_steering) {
        return 0;
    }
    unsigned char subject = camera_system.subject.unit;
    Vector way;
    vector_copy(&way, &units[subject].velocities[0]);
    // @hack redundant: way's w set to 1, which nothing reads
    way.w = 1.0F;
    if (sqrt(vector_dot_inline(&way, &way)) > LOOK_STILL) {
        vector_set_length(&way, &way, LOOK_PROBE_REACH);
        Vector *point = &view->point;
        modes->look_point.x = point->x + way.x;
        modes->look_point.y = point->y + way.y;
        modes->look_point.z = point->z + way.z;
        if (probe_segment_any_sight(&point->x, &modes->look_point.x)) {
            vector_set_length(&way, &way, LOOK_NEAR);
            modes->look_point.x = point->x + way.x;
            modes->look_point.y = point->y + way.y;
            modes->look_point.z = point->z + way.z;
            Vector found;
            if (probe_segment_sight(&point->x, &modes->look_point.x, &found, 0,
                                    0, 0)) {
                Vector pull;
                pull.x = found.x - point->x;
                pull.y = found.y - point->y;
                pull.z = found.z - point->z;
                vector_scale(&pull, &pull, FOLLOW_STOP_SHORT);
                modes->look_point.x = found.x - pull.x;
                modes->look_point.y = found.y - pull.y;
                modes->look_point.z = found.z - pull.z;
            }
        } else {
            vector_set_length(&way, &way, LOOK_FAR);
            vector_add(&modes->look_point, &way, &view->point);
        }
    } else {
        matrix_stack_push();
        Vector *point = &view->point;
        matrix_load_at(&view->unit_matrix, &point->x);
        {
            Vector offset;
            Vector found;
            offset.x = 0.0F;
            offset.y = 0.0F;
            offset.z = LOOK_NEAR;
            offset.w = 1.0F;
            matrix_current_transform_point(&modes->look_point.x, &offset.x);
            if (probe_segment_sight(&point->x, &modes->look_point.x, &found, 0,
                                    0, 0)) {
                offset.x = found.x - point->x;
                offset.y = found.y - point->y;
                offset.z = found.z - point->z;
                vector_scale(&offset, &offset, FOLLOW_STOP_SHORT);
                modes->look_point.x = found.x - offset.x;
                modes->look_point.y = found.y - offset.y;
                modes->look_point.z = found.z - offset.z;
            }
        }
        matrix_pop(1);
    }
    {
        Vector hit;
        Vector normal;
        Vector back_hit;
        Vector back_normal;
        unsigned char met =
            probe_segment_sight(eye, &modes->look_point.x, &hit, &normal, 0, 0);
        if (met) {
            // probe from look_point to get the opposite face. if that misses,
            // reuse the first hit and reverse its normal
            if (probe_segment_sight(&modes->look_point.x, eye, &back_hit,
                                    &back_normal, 0, 0)) {
                modes->look_hit = back_hit;
                modes->look_hit_normal = back_normal;
                modes->look_eye_normal = normal;
                return met;
            }
            modes->look_hit = hit;
            Vector *reversed = &modes->look_hit_normal;
            reversed->x = -normal.x;
            reversed->y = -normal.y;
            reversed->z = -normal.z;
            modes->look_eye_normal = normal;
        }
        return met;
    }
}

void camera_follow_eye_stage_step(CameraRig *rig)
{
    if (!rig->modes.aim_target_found && camera_follow_look_probe(rig)) {
        rig->modes.look_met = FOLLOW_LOOK_MET;
    } else {
        rig->modes.look_met = FOLLOW_LOOK_NONE;
    }
    switch (rig->modes.look_met) {
    case FOLLOW_LOOK_MET:
        camera_follow_eye_turn_past(rig);
        break;
    }
    if (!rig->modes.stick_steering) {
        camera_follow_eye_stage_clear(rig);
    }
}

#define CLEAR_ROUNDS 2 // of sphere_push_out_rounds
// the most the eye moves in a step as it is carried round, or as it rises
#define CLEAR_STEP_MOST 0.15F
// a carried or drawn eye keeps this clear
#define LANDING_RADIUS 0.285F
// a push whose way has a y under this points down
#define PUSH_DOWN (-0.02F)
// the least push that can hold back a rise, and the least distance along a push
// that its limit is divided by
#define PUSH_LEAST 0.01F
// a hit near look_hit identifies the obstruction hiding look_point.
// restart beyond the hit by PROBE_PAST times the full target-to-eye vector
#define LOOK_HIT_NEAR 1.5F
#define PROBE_PAST 0.01F
// a push this near straight toward the target doesn't carry the eye round
// unless it points down
#define CARRY_BACK_TURN (ANGLE_TURN / 8)
// maximum angle between the total push and the contribution from faces
// pointing toward the target that still allows pulling the eye inward
#define FACING_TURN_MOST (ANGLE_TURN / 18)
// how far the stage over a stopped rise pushes the eye
#define RISE_STOP_PUSH (FOLLOW_CLEARANCE * (1.0F - FOLLOW_STOP_SHORT))

// push the goal's eye clear of the stage: round the target, in toward it, or
// straight along the push. a pushed eye nearer the target or the subject than
// distance_least, across the ground, then rises, unless aim_characters,
// eye_held or stick_steering is set
//
// with look_met at FOLLOW_LOOK_MET, an eye hidden from the target first moves
// just short of the hit, passing over one hit near look_hit. in any mode, an
// eye that then needs no push, or is straight above or below the target, moves
// no further
void camera_follow_eye_stage_clear(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    CameraPose *goal;
    Vector *pivot = &(goal = &rig->goal)->target;
    Vector hit;
    Vector way;
    Vector sphere;
    Vector push;
    unsigned char met =
        probe_segment_sight(&pivot->x, &goal->eye.x, &hit, 0, 0, 0);
    if (met) {
        if (rig->modes.look_met == FOLLOW_LOOK_MET) {
            vector_subtract(&way, &rig->modes.look_hit, &hit);
            bool near_met = vector_length(&way) <= LOOK_HIT_NEAR;
            if (near_met) {
                vector_subtract(&way, &goal->eye, pivot);
                vector_scale(&way, &way, PROBE_PAST);
                vector_add(&way, &way, &hit);
                met = probe_segment_sight(&way.x, &goal->eye.x, &hit, 0, 0, 0);
            }
            if (met) {
                vector_subtract(&way, &hit, pivot);
                vector_scale(&way, &way, FOLLOW_STOP_SHORT);
                vector_subtract(&goal->eye, &hit, &way);
            }
        } else if (rig->modes.aim_target_found) {
            met = 0;
        }
    }
    {
        Vector flat;
        vector_copy3(&sphere, &goal->eye);
        sphere.w = FOLLOW_CLEARANCE;
        sphere_push_out_rounds(&sphere.x, &push, CLEAR_ROUNDS);
        flat.x = goal->eye.x - pivot->x;
        flat.z = goal->eye.z - pivot->z;
        flat.y = 0.0F;
        if (vector_length(&flat) == 0.0F || vector_length(&push) == 0.0F) {
            return;
        }
        vector_normalize(&way, &push);
        vector_normalize(&flat, &flat);
        int from_window = (vector_angle_units(&flat, &way) -
                           (ANGLE_HALF_TURN - CARRY_BACK_TURN)) &
                          (ANGLE_TURN - 1);
        // carry the eye round the target. the circle point must see the target
        // and stand no lower than it, and the step toward it, at most
        // CLEAR_STEP_MOST, must land clear of the stage. a push that points
        // down must not carry the eye toward the target
        if (way.y < PUSH_DOWN ||
            (rig->modes.look_met != FOLLOW_LOOK_MET &&
             view->settings->distance_least >= rig->modes.ground_distance &&
             rig->modes.eye_distance_change == FOLLOW_EYE_NEARER &&
             from_window >= 2 * CARRY_BACK_TURN)) {
            Vector point;
            {
                Vector pushed;
                vector_add(&pushed, &goal->eye, &push);
                vector_copy(&point, &goal->eye);
                axis_circle_point(&point, pivot, &goal->eye, &pushed, &push);
            }
            bool clear = !probe_segment_any_sight(&point.x, &pivot->x) &&
                         !(goal->target.y > point.y);
            if (clear) {
                Vector to_pivot;
                Vector to_point;
                to_pivot.x = pivot->x - goal->eye.x;
                to_pivot.z = pivot->z - goal->eye.z;
                to_point.x = point.x - goal->eye.x;
                to_point.z = point.z - goal->eye.z;
                to_pivot.y = 0.0F;
                to_point.y = 0.0F;
                if (!(way.y < PUSH_DOWN &&
                      vector_dot(&to_pivot, &to_point) >= 0.0F)) {
                    Vector step;
                    vector_subtract(&step, &point, &goal->eye);
                    if (vector_length(&step) > CLEAR_STEP_MOST) {
                        vector_set_length(&step, &step, CLEAR_STEP_MOST);
                        vector_add(&point, &goal->eye, &step);
                    }
                    Vector landing;
                    Vector out;
                    vector_copy(&landing, &point);
                    landing.w = LANDING_RADIUS;
                    if (!sphere_push_out_rounds(&landing.x, &out,
                                                CLEAR_ROUNDS)) {
                        vector_copy3(&goal->eye, &point);
                        goto rise;
                    }
                }
            }
        }
        {
            Vector away;
            Vector facing;
            vector_subtract(&away, &goal->eye, pivot);
            away.w = 1.0F;
            if (sphere_push_out_rounds_facing(&sphere.x, &facing, &away.x,
                                              CLEAR_ROUNDS)) {
                int turn;
                {
                    Vector push_way;
                    Vector facing_way;
                    vector_normalize(&push_way, &push);
                    vector_normalize(&facing_way, &facing);
                    turn = vector_angle_units(&push_way, &facing_way);
                }
                if (turn < FACING_TURN_MOST) {
                    // pull toward the target until the eye has moved limit
                    // along the push. test the new position before deciding
                    // whether to pull again or follow the push
                    float along = vector_offset_along(pivot, &goal->eye, &push);
                    float limit = met ? FOLLOW_CLEARANCE : vector_length(&push);
                    if (along >= PUSH_LEAST && along > limit) {
                        Vector was;
                        Vector pushed;
                        Vector in;
                        Vector out;
                        vector_copy(&was, &goal->eye);
                        vector_copy(&pushed, &push);
                        vector_subtract(&in, &goal->eye, pivot);
                        vector_scale(&in, &in, limit / along);
                        vector_subtract(&sphere, &goal->eye, &in);
                        sphere.w = LANDING_RADIUS;
                        sphere_push_out_rounds(&sphere.x, &out, CLEAR_ROUNDS);
                        limit = vector_length(&out);
                        along = vector_offset_along(pivot, &sphere, &out);
                        if (0.0F != limit && along >= PUSH_LEAST &&
                            along > limit) {
                            vector_subtract(&in, &sphere, pivot);
                            vector_scale(&in, &in, limit / along);
                            vector_subtract(&goal->eye, &sphere, &in);
                            // @hack redundant: a copy that only the redundant
                            // normalize at rise reads
                            vector_copy3(&push, &out);
                        } else {
                            vector_add(&goal->eye, &out, &sphere);
                        }
                        if (probe_segment_any_sight(&was.x, &goal->eye.x)) {
                            vector_add(&goal->eye, &goal->eye, &pushed);
                        }
                        goto rise;
                    }
                }
            }
        }
        goal->eye.x += push.x;
        goal->eye.y += push.y;
        goal->eye.z += push.z;
    rise: {
        float tx = goal->eye.x - pivot->x;
        float tz = goal->eye.z - goal->target.z;
        float target_distance = length_xz(tx, tz);
        float px = goal->eye.x - view->point.x;
        float pz = goal->eye.z - view->point.z;
        float point_distance = length_xz(px, pz);
        float nearest =
            target_distance > point_distance ? point_distance : target_distance;
        // @hack redundant: way, which is set again before any read
        vector_normalize(&way, &push);
        CameraSettings *settings = view->settings;
        if (!(settings->distance_least > nearest) ||
            rig->modes.aim_characters || rig->modes.eye_held ||
            rig->modes.stick_steering) {
            return;
        }
        float most = settings->eye_rise_most;
        const float &rise = most;
        float height = ((view->settings->distance_least - nearest) /
                        view->settings->distance_least) *
                           rise +
                       goal->target.y;
        if (goal->eye.y >= height) {
            return;
        }
        Vector point;
        vector_copy(&point, &goal->eye);
        if (height - goal->eye.y > CLEAR_STEP_MOST) {
            height = goal->eye.y + CLEAR_STEP_MOST;
        }
        point.y = height;
        unsigned char blocked =
            probe_segment_sight(&goal->eye.x, &point.x, &hit, 0, 0, 0);
        if (blocked) {
            Vector back;
            vector_subtract(&back, &hit, &goal->eye);
            vector_scale(&back, &back, FOLLOW_STOP_SHORT);
            vector_subtract(&point, &hit, &back);
        }
        vector_copy(&sphere, &point);
        sphere.w = FOLLOW_CLEARANCE;
        sphere_push_out_rounds(&sphere.x, &push, CLEAR_ROUNDS);
        if (!(vector_length(&push) >= PUSH_LEAST)) {
            goal->eye.y = point.y;
            return;
        }
        vector_normalize(&way, &push);
        if (!(way.y < PUSH_DOWN)) {
            goal->eye.y = point.y;
            return;
        }
        // the stage over the raised point pushes it down, and the eye rises
        // only as far as that push lets it
        float along = vector_offset_along(&goal->eye, &point, &push);
        float limit = blocked ? RISE_STOP_PUSH : vector_length(&push);
        if (along < PUSH_LEAST) {
            if (along >= 0.0F) {
                goal->eye.y = point.y;
            }
        } else if (along > limit) {
            Vector back;
            vector_subtract(&back, &point, &goal->eye);
            vector_scale(&back, &back, limit / along);
            vector_subtract(&goal->eye, &point, &back);
        }
    }
    }
}

#define TURN_PAST_MOST (ANGLE_TURN / 120) // the most the eye turns a step
// the least length of a cross product that serves as the turn's axis
#define NORMALS_CROSS_LEAST 0.1F
#define WAYS_CROSS_LEAST 0.01F

// turn the eye about the target, past the edge hiding look_point. the face
// normals give the axis by cross product. for nearly parallel normals, use the
// plane through look_point, the eye and the subject instead
void camera_follow_eye_turn_past(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    CameraModeState *modes = &rig->modes;
    CameraPose *goal = &rig->goal;
    Vector *met = &modes->look_hit;
    float along =
        vector_offset_along(&modes->look_point, met, &modes->look_hit_normal);
    Vector gap;
    vector_subtract(&gap, &modes->look_point, met);
    float met_distance = sqrt(vector_dot_inline(&gap, &gap));
    float cosine = along / met_distance;
    int angle;
    if (cosine >= 1.0F) {
        angle = 0;
    } else if (cosine <= -1.0F) {
        angle = TURN_PAST_MOST;
    } else {
        angle = (int)(acos(cosine) * RADIANS_TO_ANGLE);
        if (angle > TURN_PAST_MOST) {
            angle = TURN_PAST_MOST;
        }
    }
    float reach;
    {
        Vector out;
        vector_subtract(&out, &goal->eye, &modes->look_point);
        reach = sqrt(vector_dot_inline(&out, &out));
    }
    // @hack redundant: angle gets both a short cast and a clamp to 0 or more.
    // either one alone is enough
    float radians = angle_radians((short)(angle < 0 ? 0 : angle));
    if (reach > 0.0F) {
        radians = (reach - met_distance) / reach * radians;
    }
    int spin = angle_from_radians_by_reciprocal(radians);
    Vector axis;
    vector_cross_inline(&axis, &modes->look_eye_normal,
                        &modes->look_hit_normal);
    if (sqrt(vector_dot_inline(&axis, &axis)) < NORMALS_CROSS_LEAST) {
        Vector toward;
        Vector back;
        vector_subtract(&toward, &view->point, &modes->look_point);
        vector_subtract(&back, &goal->eye, &modes->look_point);
        vector_cross_inline(&axis, &back, &toward);
        if (sqrt(vector_dot_inline(&axis, &axis)) < WAYS_CROSS_LEAST) {
            // @bug logic: the pull is taken from the target, so the eye goes
            // past look_hit and not short of it. the stage then stands between
            // the target and the eye
            Vector pull;
            vector_subtract(&pull, &goal->target, met);
            vector_scale(&pull, &pull, FOLLOW_STOP_SHORT);
            vector_subtract(&goal->eye, met, &pull);
            return;
        }
    }
    Vector swing;
    vector_subtract(&swing, &goal->eye, &goal->target);
    matrix_push_base();
    // @bug mismatched-call: matrix_rotate_axis_angle_in_inline requires a
    // unit axis. the raw cross product can change both the angle of rotation
    // and the distance to the target
    matrix_rotate_axis_angle_in_inline(&matrix_current, &axis.x, spin);
    matrix_current_transform_direction_in_place(&swing.x);
    matrix_pop(1);
    vector_add(&swing, &swing, &goal->target);
    {
        Vector hit;
        if (probe_segment_sight(&goal->eye.x, &swing.x, &hit, 0, 0, 0)) {
            Vector pull;
            vector_subtract(&pull, &hit, &goal->eye);
            vector_scale(&pull, &pull, FOLLOW_STOP_SHORT);
            vector_subtract(&goal->eye, &hit, &pull);
            return;
        }
    }
    vector_copy3(&goal->eye, &swing);
}

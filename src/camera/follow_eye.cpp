#include <math.h>
#include "character/actions.h"
#include "camera/aim.h"
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/rig.h"
#include "camera/settings.h"
#include "camera/subject.h"
#include "camera/view.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "collision/probe.h"
#include "collision/push_out.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "unit/part.h"
#include "unit/unit.h"

#define TRACK_EASE 8.0F // the divisor of the target's easing
// and of its easing back to the subject once the stick has moved a held view
#define TRACK_EASE_HELD 128.0F
// target_sink_most for a subject aloft
#define TARGET_SINK_MOST_ALOFT 1.5F
// the share of the subject's drop to the stage that the target may sink
#define FLOOR_SHARE 0.99F
#define DISTANCE_STILL 0.01F
// a held view ends with the subject farther than this over or under the eye
#define HELD_RISE_MOST 4.5F
#define HELD_RISE_LEAST -1.5F

void camera_follow_target_track(CameraRig *rig)
{
    Vector *target = &rig->goal.target;
    unsigned char subject = camera_system.subject.unit;
    CameraSubjectView *view = &rig->system->view;
    Vector *held = &rig->modes.held_target;
    if (!rig->modes.eye_held || rig->modes.eye_hold_off) {
        vector_copy(held, target);
    }
    float distance;
    if (rig->modes.aim_target_found) {
        distance = distance_xz(rig->goal.eye.x, rig->goal.eye.z,
                               view->point_before.x, view->point_before.z);
    } else {
        distance =
            distance_xz(rig->goal.eye.x, rig->goal.eye.z, held->x, held->z);
    }
    if (!camera_rig_aim_follow(rig)) {
        float scale =
            (distance - view->settings->distance_least) /
            (view->settings->distance_most - view->settings->distance_least);
        if (scale > 1.0F) {
            scale = 1.0F;
        } else if (scale < 0.0F) {
            scale = 0.0F;
        }
        float reach = ((view->settings->target_reach -
                        view->settings->target_reach_near) *
                       scale) +
                      view->settings->target_reach_near;
        if (distance_xz(held->x, held->z, view->target.x, view->target.z) >
            reach) {
            Vector way;
            way.x = held->x - view->target.x;
            way.z = held->z - view->target.z;
            way.y = 0.0F;
            vector_set_length(&way, &way, reach);
            if (rig->cut) {
                target->x = view->target.x + way.x;
                target->z = view->target.z + way.z;
                held->x = view->target.x + way.x;
                held->z = view->target.z + way.z;
            } else {
                float_approach(&target->x, view->target.x + way.x, 0.0F,
                               TRACK_EASE, 0.0F);
                float_approach(&target->z, view->target.z + way.z, 0.0F,
                               TRACK_EASE, 0.0F);
                float_approach(&held->x, view->target.x + way.x, 0.0F,
                               TRACK_EASE, 0.0F);
                float_approach(&held->z, view->target.z + way.z, 0.0F,
                               TRACK_EASE, 0.0F);
            }
        }
        if (rig->modes.stick_moved) {
            float_approach(&target->x, view->target.x, 0.0F, TRACK_EASE_HELD,
                           0.0F);
            float_approach(&target->z, view->target.z, 0.0F, TRACK_EASE_HELD,
                           0.0F);
            float_approach(&held->x, view->target.x, 0.0F, TRACK_EASE_HELD,
                           0.0F);
            float_approach(&held->z, view->target.z, 0.0F, TRACK_EASE_HELD,
                           0.0F);
            float_approach(&target->y, view->target.y, 0.0F, TRACK_EASE_HELD,
                           0.0F);
            float_approach(&held->y, view->target.y, 0.0F, TRACK_EASE_HELD,
                           0.0F);
        }
    }
    if (held->y > view->settings->target_rise_most + view->point.y) {
        float_approach(&held->y,
                       view->settings->target_rise_most + view->point.y, 0.0F,
                       TRACK_EASE, 0.0F);
        float_approach(&target->y,
                       view->settings->target_rise_most + view->point.y, 0.0F,
                       TRACK_EASE, 0.0F);
    } else {
        float height = units[subject].move_class == MOVE_CLASS_ALOFT
                           ? TARGET_SINK_MOST_ALOFT
                           : view->settings->target_sink_most;
        Vector below;
        vector_copy(&below, &view->point);
        below.y -= height;
        Vector ground;
        if (probe_segment_sight(&view->point.x, &below.x, &ground, 0, 0, 0)) {
            height = (view->point.y - ground.y) * FLOOR_SHARE;
        }
        if (held->y < view->point.y - height) {
            float_approach(&target->y, view->point.y - height, 0.0F, TRACK_EASE,
                           0.0F);
            float_approach(&held->y, view->point.y - height, 0.0F, TRACK_EASE,
                           0.0F);
        }
    }
    float change;
    if (rig->modes.aim_target_found) {
        change = distance_xz(rig->goal.eye.x, rig->goal.eye.z, view->point.x,
                             view->point.z) -
                 distance;
    } else {
        change =
            distance_xz(rig->goal.eye.x, rig->goal.eye.z, held->x, held->z) -
            distance;
    }
    float size = ABS(change);
    if (size < DISTANCE_STILL || rig->modes.eye_held) {
        rig->modes.eye_distance_change = FOLLOW_EYE_STILL;
    } else if (change < 0.0F) {
        rig->modes.eye_distance_change = FOLLOW_EYE_NEARER;
    } else {
        rig->modes.eye_distance_change = FOLLOW_EYE_FARTHER;
    }
    if (rig->modes.aim_target_found) {
        rig->modes.eye_held = 0;
        rig->modes.eye_hold_off = 0;
    }
    if (rig->modes.eye_held && !rig->modes.eye_hold_off) {
        Unit *unit = &units[subject];
        CameraSettings *settings = view->settings;
        float apart = distance_xz(rig->goal.eye.x, rig->goal.eye.z,
                                  unit->position[0], unit->position[2]);
        float rise = unit->position[1] - rig->goal.eye.y;
        if (apart < settings->held_distance_most && rise < HELD_RISE_MOST &&
            rise > HELD_RISE_LEAST) {
            if (rig->modes.stick_moved) {
                return;
            }
            if (apart < settings->held_distance_least) {
                apart = settings->held_distance_least;
            }
            Vector way;
            way.x = rig->goal.eye.x - held->x;
            way.z = rig->goal.eye.z - held->z;
            way.y = 0.0F;
            vector_set_length(&way, &way, apart);
            // restore the vertical offset so subtraction preserves
            // goal.target.y
            way.y = rig->goal.eye.y - rig->goal.target.y;
            vector_subtract(&rig->goal.target, &rig->goal.eye, &way);
            return;
        }
        rig->modes.eye_held = 0;
        rig->modes.eye_hold_off = 0;
    }
}

// the most the eye moves in a step, before its height is settled
#define EYE_STEP_MOST 0.15F
// beyond a third of a turn, the eye is nearly behind the subject
#define BEHIND_TURN_FROM 2.0943952F
// divisors that ease the eye behind the subject
#define BEHIND_EASE_SLOW 24.0F // in ACTION_LEAN_STEER_CAMERA_BEHIND
#define BEHIND_EASE 8.0F // underwater
// level drift requires speed >= DRIFT_LEAST and vertical speed < CLIMB_MOST
#define DRIFT_LEAST 0.02F
#define CLIMB_MOST 0.005F
// fraction of the gap to the subject view's eye height during level drift
#define RISE_SHARE 0.2F
// with an aim target, how much deeper the eye looks for a volume under it, and
// the least margin it keeps over the volume's top
#define AIM_MARGIN 0.7F
// how far over and under a near eye the stage is probed
#define PROBE_ABOVE 2.0F
#define PROBE_BELOW 4.0F
// fraction of the remaining gap to the computed height per step
#define HEIGHT_EASE_AIM 0.25F
#define HEIGHT_EASE 0.0625F
// vertical probe mask. a volume top also counts as a hit below
#define HITS_NONE 0
#define HITS_BELOW 1
#define HITS_ABOVE 2

void camera_follow_eye_settle(CameraRig *rig)
{
    unsigned char subject = camera_system.subject.unit;
    CameraSubjectView *view = &rig->system->view;
    CameraModeState *modes = &rig->modes;
    CameraPose *goal = &rig->goal;
    Vector way;
    float length;
    float level;
    // @hack type: here and below, the code reaches the mode bytes as members of
    // the rig, though modes covers them
    if (rig->stick_steering) {
        return;
    }
    if (rig->aim_target_found) {
        ModelCameraSettings *aim_settings = modes->aim_target_settings;
        Vector point;
        float needed;
        float aim_needed;
        {
            vector_copy(&point, &modes->aim_target_point);
            needed = view_cone_fit_distance(goal, &view->point, false);
            aim_needed = view_cone_fit_distance(goal, &point, false);
            if (aim_needed > needed) {
                needed = aim_needed;
            }
            if (needed < view->settings->distance_least) {
                needed = view->settings->distance_least;
            }
            Vector ahead;
            Vector aimed;
            Vector behind;
            bool clamped = false;
            vector_subtract(&ahead, &goal->target, &goal->eye);
            vector_subtract(&aimed, &point, &view->point);
            aimed.y = 0.0F;
            ahead.y = 0.0F;
            float spread = vector_length(&aimed);
            int angle = ((int)(atan2(aimed.x, aimed.z) * RADIANS_TO_ANGLE) -
                         (int)(atan2(ahead.x, ahead.z) * RADIANS_TO_ANGLE)) &
                        (ANGLE_TURN - 1);
            if (angle >= ANGLE_HALF_TURN) {
                angle -= ANGLE_TURN;
            }
            // within distance_least, block the turn if the stage obstructs a
            // point EYE_STEP_MOST farther out
            unsigned char blocked;
            float apart = vector_length(&ahead);
            if (apart <= view->settings->distance_least) {
                vector_set_length(&way, &ahead, apart + EYE_STEP_MOST);
                vector_copy(&behind, &goal->target);
                vector_subtract(&way, &behind, &way);
                behind.y = goal->eye.y;
                way.y = behind.y;
                blocked = probe_segment_any_sight(&goal->target.x, &way.x);
                if (!blocked) {
                    way.w = FOLLOW_CLEARANCE;
                    blocked = probe_sphere_any_sight(&way.x);
                }
            } else {
                blocked = 0;
            }
            // measure the aim target's heading from the subject relative to the
            // view. rotate by angle_step toward the view axis, front or back.
            // clamp the result to angle_most and keep nearby targets in front
            // at least angle_near_least off the axis
            if (angle < 0) {
                if (angle < -ANGLE_QUARTER_TURN) {
                    angle -= aim_settings->angle_step;
                    if (-aim_settings->angle_near_least < angle &&
                        spread < aim_settings->spread_near) {
                        angle += aim_settings->angle_step -
                                 aim_settings->angle_near_least;
                        clamped = true;
                    } else if (-aim_settings->angle_most > angle) {
                        angle = -(aim_settings->angle_most +
                                  aim_settings->angle_step + angle);
                        clamped = true;
                    } else {
                        angle = -aim_settings->angle_step;
                    }
                } else {
                    angle += aim_settings->angle_step;
                    if (-aim_settings->angle_near_least < angle &&
                        spread < aim_settings->spread_near) {
                        angle = aim_settings->angle_step -
                                aim_settings->angle_near_least - angle;
                        clamped = true;
                    } else if (-aim_settings->angle_most > angle) {
                        angle = aim_settings->angle_step -
                                aim_settings->angle_most - angle;
                        clamped = true;
                    } else {
                        angle = aim_settings->angle_step;
                    }
                }
            } else if (angle < ANGLE_QUARTER_TURN) {
                angle -= aim_settings->angle_step;
                if (aim_settings->angle_near_least > angle &&
                    spread < aim_settings->spread_near) {
                    angle = aim_settings->angle_near_least -
                            aim_settings->angle_step - angle;
                    clamped = true;
                } else if (aim_settings->angle_most < angle) {
                    angle = aim_settings->angle_most -
                            aim_settings->angle_step - angle;
                    clamped = true;
                } else {
                    angle = -aim_settings->angle_step;
                }
            } else {
                angle += aim_settings->angle_step;
                if (aim_settings->angle_near_least > angle &&
                    spread < aim_settings->spread_near) {
                    angle -= aim_settings->angle_near_least +
                             aim_settings->angle_step;
                    clamped = true;
                } else if (aim_settings->angle_most < angle) {
                    angle = aim_settings->angle_most - angle +
                            aim_settings->angle_step;
                    clamped = true;
                } else {
                    angle = aim_settings->angle_step;
                }
            }
            if ((needed > aim_settings->turn_distance || clamped) && !blocked &&
                spread > aim_settings->spread_least) {
                CameraPose turned;
                vector_copy(&turned.eye, &goal->eye);
                vector_copy(&turned.target, &goal->target);
                camera_pose_solve(&turned, CAMERA_POSE_ORBIT_FROM_POINTS);
                turned.turn -= angle;
                camera_pose_solve(&turned, CAMERA_POSE_EYE_FROM_ORBIT);
                vector_copy(&goal->eye, &turned.eye);
            }
        }
        // back up until both points fit and the radius reaches distance_least.
        // add any shortfall in clearance from either point
        needed = view_cone_fit_distance(goal, &view->point, false);
        aim_needed = view_cone_fit_distance(goal, &point, false);
        if (aim_needed > needed) {
            needed = aim_needed;
        }
        if (needed < view->settings->distance_least) {
            needed = view->settings->distance_least;
        } else {
            vector_subtract(&way, &goal->eye, &goal->target);
            length = vector_length(&way);
            if (needed - length > EYE_STEP_MOST) {
                needed = length + EYE_STEP_MOST;
            }
        }
        level = modes->ground_distance = needed;
        vector_subtract(&way, &goal->eye, &goal->target);
        if (level > view->settings->distance_least) {
            way.y = 0.0F;
        }
        vector_set_length(&way, &way, level);
        if (level > view->settings->distance_least) {
            way.y = goal->eye.y - goal->target.y;
        }
        vector_add(&goal->eye, &goal->target, &way);
        vector_subtract(&way, &view->point, &goal->eye);
        way.y = 0.0F;
        length = vector_length(&way);
        vector_subtract(&way, &point, &goal->eye);
        way.y = 0.0F;
        float to_aim = vector_length(&way);
        if (length > to_aim) {
            length = to_aim;
        }
        if (length < view->settings->subject_distance_least) {
            length = view->settings->subject_distance_least - length;
            vector_subtract(&way, &goal->eye, &goal->target);
            way.y = 0.0F;
            vector_set_length(&way, &way, length);
            vector_add(&goal->eye, &goal->eye, &way);
        }
    } else {
        vector_subtract(&way, &goal->eye, &goal->target);
        length = vector_length(&way);
        CameraSettings *settings = view->settings;
        if (length > settings->distance_most) {
            vector_set_length(&way, &way, settings->distance_most);
            vector_add(&goal->eye, &goal->target, &way);
        } else if (length < settings->distance_least &&
                   (!rig->eye_held || rig->eye_hold_off)) {
            vector_set_length(&way, &way, settings->distance_least);
            vector_add(&goal->eye, &goal->target, &way);
        }
        modes->ground_distance = distance_xz(goal->target.x, goal->target.z,
                                             goal->eye.x, goal->eye.z);
        if (!rig->eye_held || rig->eye_hold_off) {
            float needed = view_cone_fit_distance(goal, &view->point, false);
            if (needed > view->settings->distance_most) {
                modes->ground_distance = needed;
                vector_subtract(&way, &goal->eye, &goal->target);
                way.y = 0.0F;
                vector_set_length(&way, &way, needed);
                way.y = goal->eye.y - goal->target.y;
                vector_add(&goal->eye, &goal->target, &way);
            }
            vector_subtract(&way, &view->point, &goal->eye);
            length = vector_length(&way);
            if (length < view->settings->subject_distance_least) {
                length = view->settings->subject_distance_least - length;
                vector_subtract(&way, &goal->eye, &goal->target);
                vector_set_length(&way, &way, length);
                vector_add(&goal->eye, &goal->eye, &way);
            }
        }
    }
    Vector *eye_before = &rig->goal_before.eye;
    // ease the eye directly behind the subject if the line of sight stays clear
    if (view->action == ACTION_LEAN_STEER_CAMERA_BEHIND &&
        ABS(modes->turn_from_subject) > BEHIND_TURN_FROM) {
        CameraPose turned;
        vector_copy(&turned.eye, &goal->eye);
        vector_copy(&turned.target, &goal->target);
        camera_pose_solve(&turned, CAMERA_POSE_ORBIT_FROM_POINTS);
        angle_approach(&turned.turn, view->angles.y + ANGLE_HALF_TURN, 0,
                       BEHIND_EASE_SLOW, 0);
        camera_pose_solve(&turned, CAMERA_POSE_EYE_FROM_ORBIT);
        if (!probe_segment_any_sight(&turned.target.x, &turned.eye.x)) {
            vector_copy(&goal->eye, &turned.eye);
        }
    } else if (view->underwater == 1) {
        CameraPose turned;
        vector_copy(&turned.eye, &goal->eye);
        vector_copy(&turned.target, &goal->target);
        camera_pose_solve(&turned, CAMERA_POSE_ORBIT_FROM_POINTS);
        angle_approach(&turned.turn, view->angles.y + ANGLE_HALF_TURN, 0,
                       BEHIND_EASE, 0);
        camera_pose_solve(&turned, CAMERA_POSE_EYE_FROM_ORBIT);
        if (!probe_segment_any_sight(&turned.target.x, &turned.eye.x)) {
            vector_copy(&goal->eye, &turned.eye);
        }
    }
    vector_subtract(&way, &goal->eye, eye_before);
    if (vector_length(&way) > EYE_STEP_MOST) {
        vector_set_length(&way, &way, EYE_STEP_MOST);
    }
    vector_add(&goal->eye, eye_before, &way);
    level = modes->ground_distance =
        distance_xz(goal->target.x, goal->target.z, goal->eye.x, goal->eye.z);
    modes->height = goal->eye.y - goal->target.y;
    vector_subtract(&way, &units[subject].positions[0],
                    &units[subject].positions[1]);
    vector_add(&modes->subject_move, &modes->subject_move, &way);
    vector_scale(&modes->subject_move, &modes->subject_move, 0.5F);
    vector_copy(&way, &modes->subject_move);
    float drift = vector_length(&way);
    float climb = way.y;
    Vector flat;
    vector_subtract(&flat, &goal->eye, &goal->target);
    flat.y = 0.0F;
    length = vector_length(&flat);
    // inside distance_least, a held eye scales its floor and ceiling clearance
    // by horizontal distance / distance_least
    float margin;
    if (length < view->settings->distance_least && rig->eye_held &&
        !rig->eye_hold_off) {
        margin = (length / view->settings->distance_least) *
                 view->settings->stage_margin;
    } else {
        margin = view->settings->stage_margin;
    }
    // during level drift away from the eye, ease toward the subject view's
    // eye height while preserving clearance above intervening surfaces
    float height;
    if (drift >= DRIFT_LEAST &&
        rig->eye_distance_change == FOLLOW_EYE_FARTHER &&
        rig->look_met_before != FOLLOW_LOOK_MET && ABS(climb) < CLIMB_MOST) {
        Vector low;
        bool raised = false;
        vector_add(&goal->eye, &goal->target, &flat);
        goal->eye.y = modes->height + goal->eye.y;
        float rise = (view->eye.y - goal->eye.y) * RISE_SHARE;
        vector_copy(&low, &goal->eye);
        {
            Vector met;
            Vector probe;
            if (rise < 0.0F) {
                low.y = low.y + rise - margin;
                vector_copy(&probe, &low);
                if (rig->aim_target_found) {
                    probe.y -= AIM_MARGIN;
                }
                if (view->underwater != 1) {
                    Vector top;
                    if (point_raise_to_volume_top(&top, &probe) &&
                        top.y < goal->eye.y) {
                        vector_copy(&low, &top);
                        raised = true;
                    }
                }
            } else {
                low.y = low.y + rise + margin;
            }
            if (probe_segment_sight(&goal->eye.x, &low.x, &met, 0, 0, 0)) {
                // @bug logic: on an upward probe this places the eye above
                // the ceiling and eases it into the surface
                height = met.y + margin;
            } else if (raised) {
                if (rig->aim_target_found && margin < AIM_MARGIN) {
                    margin = AIM_MARGIN;
                }
                height = low.y + margin;
            } else {
                height = goal->eye.y + rise;
            }
        }
    }
    // as the subject approaches a close eye, use the floor or volume top
    // plus margin. fall back to the eye height of the subject view
    else if (level <= view->settings->distance_least &&
             rig->look_met_before != FOLLOW_LOOK_MET &&
             rig->eye_distance_change == FOLLOW_EYE_NEARER) {
        Vector below;
        Vector above;
        bool raised = false;
        vector_add(&above, &goal->target, &flat);
        vector_copy(&below, &above);
        above.y = goal->eye.y + PROBE_ABOVE;
        below.y = goal->eye.y - PROBE_BELOW;
        {
            Vector met;
            Vector probe;
            vector_copy(&probe, &below);
            if (rig->aim_target_found) {
                probe.y -= AIM_MARGIN;
            }
            if (view->underwater != 1) {
                Vector top;
                if (point_raise_to_volume_top(&top, &probe) &&
                    top.y < above.y) {
                    vector_copy(&below, &top);
                    raised = true;
                }
            }
            if (probe_segment_sight(&above.x, &below.x, &met, 0, 0, 0)) {
                height = met.y + margin;
            } else if (raised) {
                if (rig->aim_target_found && margin < AIM_MARGIN) {
                    margin = AIM_MARGIN;
                }
                height = below.y + margin;
            } else {
                height = view->eye.y;
            }
        }
        goal->eye.x = above.x;
        goal->eye.z = above.z;
    }
    // keep the current height unless exactly one probe hits. a floor or
    // volume top pushes the eye up, a ceiling pushes it down
    else {
        Vector high;
        Vector low;
        unsigned char hits = HITS_NONE;
        bool raised = false;
        flat.y = modes->height;
        vector_add(&goal->eye, &goal->target, &flat);
        vector_copy(&low, &goal->eye);
        vector_copy(&high, &goal->eye);
        low.y = goal->eye.y - margin;
        high.y = goal->eye.y + margin;
        Vector top;
        {
            Vector probe;
            vector_copy(&probe, &low);
            if (rig->aim_target_found) {
                probe.y -= AIM_MARGIN;
            }
            if (view->underwater != 1) {
                Vector volume_top;
                if (point_raise_to_volume_top(&volume_top, &probe) &&
                    volume_top.y < goal->eye.y) {
                    vector_copy(&low, &volume_top);
                    vector_copy(&top, &volume_top);
                    hits = HITS_BELOW;
                    raised = true;
                }
            }
        }
        if (probe_segment_sight(&goal->eye.x, &low.x, &top, 0, 0, 0)) {
            hits = HITS_BELOW;
            raised = false;
        }
        Vector met_high;
        if (probe_segment_sight(&goal->eye.x, &high.x, &met_high, 0, 0, 0)) {
            hits += HITS_ABOVE;
        }
        switch (hits) {
        case HITS_NONE:
        case HITS_BELOW | HITS_ABOVE:
            height = goal->eye.y;
            break;
        case HITS_BELOW:
            if (raised && rig->aim_target_found && margin < AIM_MARGIN) {
                margin = AIM_MARGIN;
            }
            height = top.y + margin;
            break;
        case HITS_ABOVE:
            height = met_high.y - margin;
            break;
        // @hack redundant: a default nothing reaches
        default:
            height = low.y;
            break;
        }
    }
    {
        Vector low;
        vector_copy(&low, &goal->eye);
        // accept the new height only with a clear view of the target. then
        // clip the move from the previous eye position against the stage
        //
        // @hack redundant: both signs of rise use the same easing formula
        float rise = height - low.y;
        if (rig->aim_target_found) {
            if (rise > 0.0F) {
                low.y = rise * HEIGHT_EASE_AIM + low.y;
            } else if (rise < 0.0F) {
                low.y = rise * HEIGHT_EASE_AIM + low.y;
            }
        } else if (rise > 0.0F || rise < 0.0F) {
            low.y = rise * HEIGHT_EASE + low.y;
        }
        if (!probe_segment_any_sight(&low.x, &goal->target.x)) {
            goal->eye.y = low.y;
        }
        {
            Vector probe;
            if (probe_segment_sight(&eye_before->x, &goal->eye.x, &probe, 0, 0,
                                    0)) {
                vector_subtract(&way, &probe, eye_before);
                vector_scale(&way, &way, FOLLOW_STOP_SHORT);
                vector_subtract(&goal->eye, &probe, &way);
            }
        }
    }
    if (!rig->aim_target_found) {
        vector_subtract(&way, &goal->eye, &goal->target);
        if (vector_length(&way) > view->settings->distance_limit) {
            vector_set_length(&way, &way, view->settings->distance_limit);
            vector_add(&goal->eye, &goal->target, &way);
        }
    }
    camera_pose_solve(goal, CAMERA_POSE_ORBIT_FROM_POINTS);
}

void camera_follow_finish(CameraRig *rig)
{
    if (rig->cut) {
        vector_copy(&rig->pose.eye, &rig->goal.eye);
        vector_copy(&rig->pose.target, &rig->goal.target);
        kept_view_matrix.kept = 1;
        kept_view_matrix.matrix = camera_matrices.view;
    }
    if (rig->modes.swung == 1) {
        // @hack link: this repeats subject_keeps_swing from follow.cpp by hand.
        // moving that function to camera/mode.h and calling it changes the code
        // of camera_follow_finish
        CameraSubjectView *view = &rig->system->view;
        if (units[camera_system.subject.unit].move_subclass !=
                MOVE_SUBCLASS_STRUCK &&
            !ACTION_IS_PARRY(view->action)) {
            rig->modes.swung = 0;
        }
    }
}

// the sphere about the pose's eye that is kept clear of the stage
#define UNWALL_RADIUS 0.2F

void camera_rig_eye_unwall(CameraRig *rig)
{
    Vector *goal_eye = &rig->goal.eye;
    Vector *pose_eye = &rig->pose.eye;
    Vector eye;
    vector_copy(&eye, pose_eye);
    // predict the eye position after this step's easing
    float_approach(&eye.x, goal_eye->x, rig->slack.eye.x, rig->divisor.eye.x,
                   rig->limit.eye.x);
    float_approach(&eye.y, goal_eye->y, rig->slack.eye.y, rig->divisor.eye.y,
                   rig->limit.eye.y);
    float_approach(&eye.z, goal_eye->z, rig->slack.eye.z, rig->divisor.eye.z,
                   rig->limit.eye.z);
    Vector point;
    Vector away;
    Vector sphere;
    if (!probe_segment_sight(&pose_eye->x, &eye.x, &point, 0, 0, 0)) {
        if (rig->modes.stick_steering) {
            return;
        }
        vector_copy(&sphere, &eye);
        sphere.w = UNWALL_RADIUS;
        if (!probe_sphere_any_sight(&sphere.x)) {
            return;
        }
        vector_subtract(&away, &eye, goal_eye);
        float distance = vector_length(&away);
        if (distance > FOLLOW_CLEARANCE) {
            vector_set_length(&away, &away, distance - FOLLOW_CLEARANCE);
            vector_add(&point, goal_eye, &away);
        } else {
            vector_copy(&point, &eye);
        }
    }
    // when the stage hides the pose eye from the goal eye, point moves to the
    // goal side of the stage
    probe_segment_sight(&goal_eye->x, &pose_eye->x, &point, 0, 0, 0);
    vector_subtract(&away, &point, goal_eye);
    vector_scale(&away, &away, FOLLOW_STOP_SHORT);
    vector_subtract(&point, &point, &away);
    Vector total;
    vector_copy(&sphere, &point);
    sphere.w = UNWALL_RADIUS;
    if (sphere_push_out_rounds(&sphere.x, &total, 1)) {
        vector_add(&point, &total, &point);
    }
    vector_copy3(pose_eye, &point);
    kept_view_matrix.kept = 1;
    kept_view_matrix.matrix = camera_matrices.view;
}

// past any foe's distance from the player
#define FOE_FAR_AWAY 10000.0F

void camera_follow_turn_to_aim_target(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    CameraPose *goal = &rig->goal;
    Vector aim;
    if (rig->modes.aim_target_found) {
        vector_copy(&aim, &rig->modes.aim_target->positions[0]);
    } else {
        float least = FOE_FAR_AWAY;
        int nearest = UNITS;
        for (int i = 0; i < UNITS; i++) {
            if (unit_is_live_foe(i)) {
                Vector apart;
                vector_subtract(&apart, &units[i].positions[0],
                                &units[0].positions[0]);
                float distance = sqrt(vector_dot_inline(&apart, &apart));
                if (distance < least) {
                    least = distance;
                    nearest = i;
                }
            }
        }
        if (nearest < UNITS) {
            unit_focus_point(&aim, nearest);
        } else {
            vector_copy(&goal->target, &view->target);
            vector_copy(&goal->eye, &view->eye);
            return;
        }
    }
    Vector toward;
    toward.x = aim.x - view->point.x;
    toward.z = aim.z - view->point.z;
    Vector looking;
    looking.x = view->target.x - view->eye.x;
    looking.z = view->target.z - view->eye.z;
    {
        matrix_push_base();
        float seen_radians = atan2(looking.x, looking.z);
        int seen = (int)(seen_radians * RADIANS_TO_ANGLE);
        Vector target_offset;
        vector_subtract(&target_offset, &view->target, &view->point);
        {
            Vector eye_offset;
            vector_subtract(&eye_offset, &view->eye, &view->point);
            float wanted_radians = atan2(toward.x, toward.z);
            matrix_rotate_y(((int)(wanted_radians * RADIANS_TO_ANGLE) - seen) &
                            (ANGLE_TURN - 1));
            matrix_current_transform_direction_in_place(&target_offset.x);
            matrix_current_transform_direction_in_place(&eye_offset.x);
            vector_add(&goal->target, &view->point, &target_offset);
            vector_add(&goal->eye, &view->point, &eye_offset);
            matrix_stack_pop();
        }
    }
}

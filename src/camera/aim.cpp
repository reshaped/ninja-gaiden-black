#include <math.h>
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "camera/aim.h"
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/rig.h"
#include "camera/settings.h"
#include "camera/subject.h"
#include "camera/view.h"
#include "character/info.h"
#include "character/query.h"
#include "collision/probe.h"
#include "effect/request.h"
#include "game/world.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/geometry.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "unit/kinds.h"
#include "unit/part.h"
#include "unit/unit.h"

unsigned char aim_targets_count(void);
unsigned char character_nearest_player(void);
unsigned char crowd_count_and_centre(float *out, CameraRig *rig);

bool unit_is_aim_target(Unit *unit)
{
    if (event_entry_selected == EVENT_ENTRY_NONE) {
        return false;
    }
    ModelFile *file = unit->file;
    if (!file) {
        return false;
    }
    Unit *self = unit_by_byte_index(unit - units);
    CharacterInfo *info = &character_infos[self->record];
    if (self->family != UNIT_CHARACTER) {
        return false;
    }
    if (info->solid != 1) {
        return false;
    }
    if (info->side != SIDE_FOE) {
        return false;
    }
    if (info->health_total <= 0) {
        return false;
    }
#ifdef NGB_ARM64
    ModelCameraSection *section = ngb::unit_camera(&file->pack);
#else
    ModelCameraSection *section =
        (ModelCameraSection *)pack_child_at(&file->pack, UNIT_OWN_FILE_CAMERA);
#endif
    if (!section) {
        return false;
    }
    ModelCameraSettings **settings = section->settings;
    if (!settings) {
        return false;
    }
    ModelCameraSettings *in_force = settings[model_camera_settings_index];
    if (!in_force) {
        return false;
    }
    return in_force->aim_target;
}

void aim_target_reverse(void)
{
    if (aim_targets_count() <= 1) {
        return;
    }
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER &&
            (units[i].kind == CHAR_UNAGI || units[i].kind == CHAR_F_UNA)) {
            return;
        }
    }
    camera_system.view.backward ^= 1;
    effect_request(EFFECT_TOGGLE_FLASH, &units[0], 0, 1);
}

bool aim_target_find(Unit **found, unsigned char backward)
{
    for (int i = 0; i < UNITS; i++) {
        int index = i;
        if (backward == 1) {
            index = UNITS - 1 - i;
        }
        bool is_target = unit_is_aim_target(&units[index]);
        if (is_target) {
            if (found) {
                *found = &units[index];
            }
            return is_target;
        }
    }
    if (found) {
        *found = 0;
    }
    return false;
}

unsigned char aim_targets_count(void)
{
    unsigned char count = 0;
    for (int i = 0; i < UNITS; i++) {
        if (unit_is_aim_target(&units[i])) {
            count++;
        }
    }
    return count;
}

int point_raise_to_volume_top(Vector *to, const Vector *point)
{
    CameraModeState *modes = &camera_system.rigs[camera_system.current].modes;
    Vector axis;
    unsigned char kind = volumes_kind_at(&point->x, 0, 0, &axis, 0);
    if (!((kind == VOLUME_WATER && !modes->stick_steering) ||
          kind == VOLUME_SPLASH || kind == VOLUME_CAMERA_FLOOR)) {
        return 0;
    }
    Vector up;
    point_set(&up, 0.0F, 1.0F, 0.0F);
    // axis points along the volume's local Y and measures depth below the top.
    // divide by the tilt cosine to get the vertical distance to the surface
    if (axis.y > 0.0F) {
        // @hack redundant: the mask, and the test of cosine below, which change
        // nothing for an axis that points up
        int tilt = vector_angle_units(&up, &axis) & (ANGLE_QUARTER_TURN - 1);
        float depth_squared = vector_length_squared(&axis);
        float cosine = cos(angle_radians(tilt));
        float lift;
        if (cosine > 0.0F) {
            lift = sqrt(depth_squared) / cosine;
        } else {
            lift = 0.0F;
        }
        to->x = point->x;
        to->y = point->y + lift;
        to->z = point->z;
        to->w = 1.0F;
        return 1;
    }
    return 0;
}

#define AIM_EASE_DIVISOR 8.0F
#define AIM_CONE_EASE_DIVISOR 16.0F
// hold the current target inside this radius of aim_goal. with an aim target
// this applies to goal->target, otherwise to cone.target
#define AIM_GOAL_SLACK 0.2F
#define AIM_CONE_SLACK 0.6F
#define AIM_FOLLOW_REACH 3.0F
#define AIM_TOWARD_FOOT 0.8F
#define AIM_BACK_OFF_MARGIN 0.3F
#define AIM_EYE_LEAST 1.0F // a nearer eye doesn't try to back off
// maximum distance from the subject to the pivot beyond it
#define PIVOT_REACH 1.0F
#define AIM_EYE_NEAR 2.0F

unsigned char camera_rig_aim_follow(CameraRig *rig)
{
    CameraPose *goal = &rig->goal;
    CameraSubjectView *view = &rig->system->view;
    Vector work;
    Vector span;
    Vector gap;
    Vector point;
    Vector half_nearest;
    if (!rig->modes.aim_characters) {
        vector_copy(&rig->modes.aim_goal, &goal->target);
    }
    if (rig->modes.aim_target_found) {
        rig->modes.aim_characters = 1;
        // @hack type: view->point is read as points[3], and view->underwater
        // below as flags[6], instead of by name
        vector_add(&point, &view->points[3], &rig->modes.aim_target_point);
        vector_scale(&point, &point, 0.5F);
    } else {
        rig->modes.aim_characters = crowd_count_and_centre(&point.x, rig);
    }
    if (!camera_system.subject.unit && !view->flags[6] &&
        (!rig->modes.eye_held || rig->modes.stick_steering) &&
        rig->modes.look_met_before != FOLLOW_LOOK_MET &&
        rig->modes.aim_characters) {
        CameraPose cone;
        float fit;
        // without a lock, ease toward the crowd centre. for several foes,
        // prefer the midpoint between the subject and the nearest foe
        if (!rig->modes.aim_target_found) {
            unsigned char nearest = character_nearest_player();
            if (rig->modes.aim_characters != 1 && nearest) {
                unit_focus_point(&point, nearest);
                vector_scale(&gap, &view->points[3], 0.5F);
                vector_scale(&half_nearest, &point, 0.5F);
                vector_add(&point, &gap, &half_nearest);
            }
            float_approach(&rig->modes.aim_goal.x, point.x, 0.0F,
                           AIM_EASE_DIVISOR, 0.0F);
            float_approach(&rig->modes.aim_goal.y, point.y, 0.0F,
                           AIM_EASE_DIVISOR, 0.0F);
            float_approach(&rig->modes.aim_goal.z, point.z, 0.0F,
                           AIM_EASE_DIVISOR, 0.0F);
            vector_copy(&cone.target, &goal->target);
            vector_subtract(&gap, &cone.target, &rig->modes.aim_goal);
            if (vector_length(&gap) > AIM_CONE_SLACK) {
                float_approach(&cone.target.x, rig->modes.aim_goal.x, 0.0F,
                               AIM_CONE_EASE_DIVISOR, 0.0F);
                float_approach(&cone.target.y, rig->modes.aim_goal.y, 0.0F,
                               AIM_CONE_EASE_DIVISOR, 0.0F);
                float_approach(&cone.target.z, rig->modes.aim_goal.z, 0.0F,
                               AIM_CONE_EASE_DIVISOR, 0.0F);
            }
            float distance = distance_xz(goal->eye.x, goal->eye.z,
                                         cone.target.x, cone.target.z);
            vector_copy(&cone.eye, &goal->eye);
            cone.fov = goal->fov;
            // if the subject falls outside the view cone, pull both cone.target
            // and aim_goal toward the subject
            fit = view_cone_fit_distance(&cone, &view->points[3], false);
            if (fit > distance) {
                vector_subtract(&work, &cone.target, &view->points[3]);
                vector_scale(&work, &work, 1.0F - (fit - distance) / fit);
                vector_add(&cone.target, &work, &view->points[3]);
                vector_copy3(&rig->modes.aim_goal, &cone.target);
            }
            // clip an obstructed target to the subject's side of the wall.
            // if the eye still can't see it, let follow choose a target.
            // when the subject has a clear view, keep the current target
            // only within AIM_FOLLOW_REACH
            if (probe_segment_any_sight(&goal->eye.x, &cone.target.x)) {
                if (probe_segment_sight(&view->points[3].x, &cone.target.x,
                                        &span, 0, 0, 0)) {
                    vector_subtract(&work, &span, &view->points[3]);
                    vector_scale(&work, &work, FOLLOW_STOP_SHORT);
                    vector_subtract(&work, &span, &work);
                    if (probe_segment_any_sight(&goal->eye.x, &work.x)) {
                        return 0;
                    }
                    vector_copy3(&cone.target, &work);
                } else {
                    vector_subtract(&work, &goal->target, &view->points[3]);
                    if (vector_length(&work) > AIM_FOLLOW_REACH) {
                        return 0;
                    }
                    return 1;
                }
            }
            vector_copy3(&goal->target, &cone.target);
            return 1;
        }
        // orient span from the near endpoint to the far one along the view.
        // for an aim target behind the camera heading, the subject is the
        // far endpoint. beyond halfway, pull the far endpoint toward the
        // projection of the eye on span. otherwise aim a fraction of the
        // way along span based on the sine of the heading difference
        Vector aim_point;
        vector_copy(&aim_point, &rig->modes.aim_target_point);
        Vector look;
        vector_subtract(&look, &goal->target, &goal->eye);
        Vector *subject = &view->points[3];
        span.x = aim_point.x - subject->x;
        span.z = aim_point.z - subject->z;
        int turn = ((int)(atan2(span.x, span.z) * RADIANS_TO_ANGLE) -
                    (int)(atan2(look.x, look.z) * RADIANS_TO_ANGLE)) &
                   (ANGLE_TURN - 1);
        float sine = ABS(sin(angle_radians(turn)));
        if (turn >= ANGLE_HALF_TURN) {
            turn = ANGLE_TURN - turn;
        }
        Vector step;
        if (turn < ANGLE_QUARTER_TURN) {
            vector_subtract(&span, &aim_point, &view->points[3]);
            vector_scale(&step, &span, 0.5F);
            vector_add(&step, &step, &view->points[3]);
            vector_subtract(&step, &step, &goal->target);
            if (vector_dot(&span, &step) < 0.0F) {
                vector_distance_to_line(&step, &view->points[3], &aim_point,
                                        &goal->eye);
                vector_subtract(&step, &step, &aim_point);
                vector_scale(&step, &step, AIM_TOWARD_FOOT);
                vector_add(&work, &step, &aim_point);
            } else {
                vector_scale(&step, &span, sine * 0.5F);
                vector_add(&work, &view->points[3], &step);
            }
        } else {
            vector_subtract(&span, &view->points[3], &aim_point);
            vector_scale(&step, &span, 0.5F);
            vector_add(&step, &step, &aim_point);
            vector_subtract(&step, &step, &goal->target);
            if (vector_dot(&span, &step) < 0.0F) {
                vector_distance_to_line(&step, &aim_point, &view->points[3],
                                        &goal->eye);
                vector_subtract(&step, &step, &view->points[3]);
                vector_scale(&step, &step, AIM_TOWARD_FOOT);
                vector_add(&work, &step, subject);
            } else {
                // @bug logic: step points from the current target to the
                // midpoint. scaling step instead of span can pull the aim off
                // the line
                vector_scale(&step, &step, sine * 0.5F);
                vector_add(&work, &step, &aim_point);
            }
        }
        Vector *cone_target = &cone.target;
        CameraPose *cone_pose = &cone;
        vector_copy(cone_target, &work);
        vector_copy(&cone_pose->eye, &goal->eye);
        cone_pose->fov = goal->fov;
        fit = view_cone_fit_distance(cone_pose, subject, true);
        {
            Vector line;
            vector_subtract(&line, &cone_pose->target, &cone_pose->eye);
            float length = vector_length(&line);
            if (!(length >= fit || length < AIM_EYE_LEAST)) {
                vector_set_length(&line, &line, fit + AIM_BACK_OFF_MARGIN);
                vector_subtract(&line, cone_target, &line);
                // line now holds the eye position needed to frame the subject.
                // if the stage blocks it, move the aim toward the subject until
                // the pivot just beyond the subject reaches the edge of the
                // view
                if (probe_segment_any_sight(&cone_target->x, &line.x)) {
                    Vector side;
                    vector_subtract(&side, subject, &goal->eye);
                    float near = vector_length(&side);
                    if (near > PIVOT_REACH) {
                        near = PIVOT_REACH;
                    }
                    vector_subtract(&side, subject, &aim_point);
                    float wanted = vector_length(&side) + near;
                    vector_set_length(&side, &side, wanted);
                    Vector pivot;
                    vector_add(&pivot, &side, &aim_point);
                    Vector to_eye;
                    vector_subtract(&to_eye, &cone_pose->eye, &pivot);
                    Vector to_target;
                    vector_subtract(&to_target, &aim_point, &pivot);
                    Vector eye_way;
                    vector_normalize(&eye_way, &to_eye);
                    vector_normalize(&side, &to_target);
                    // the angle at pivot between the aim target and the eye. as
                    // a short, a half turn comes out as -pi
                    float angle = angle_radians(
                        (short)vector_angle_units(&side, &eye_way));
                    float half_fov = goal->fov * 0.5F;
                    if (!(angle >= HALF_TURN_RADIANS - half_fov &&
                          angle <= half_fov + HALF_TURN_RADIANS)) {
                        Vector axis;
                        vector_cross(&axis, &to_target, &to_eye);
                        vector_normalize(&axis, &axis);
                        matrix_push_base();
                        matrix_rotate_axis_radians(&axis.x, goal->fov * 0.5F);
                        Vector turned;
                        vector_subtract(&turned, &pivot, &cone_pose->eye);
                        matrix_current_transform_direction_in_place(&turned.x);
                        matrix_pop(1);
                        // the way to pivot, turned by half the field of view,
                        // meets the line this far from the eye, by the law of
                        // sines
                        float along = vector_length(&to_eye);
                        along *= sin(angle) / sin(goal->fov * 0.5F + angle);
                        if (!(along < 0.0F)) {
                            vector_set_length(&turned, &turned, along);
                            vector_add(&side, &cone_pose->eye, &turned);
                            vector_subtract(&eye_way, &work, &pivot);
                            vector_subtract(&pivot, &side, &pivot);
                            if (!(vector_length(&eye_way) <=
                                  vector_length(&pivot))) {
                                vector_copy3(&work, &side);
                            }
                        }
                    }
                }
            }
            vector_subtract(&line, &goal->eye, subject);
            float near = vector_length(&line);
            // the nearer the eye is to the subject, the nearer the aim comes to
            // the aim target
            if (near < AIM_EYE_NEAR) {
                vector_subtract(&line, &work, &aim_point);
                vector_scale(&line, &line, near * (1.0F / AIM_EYE_NEAR));
                vector_add(&work, &line, &aim_point);
            }
        }
        float_approach(&rig->modes.aim_goal.x, work.x, 0.0F, AIM_EASE_DIVISOR,
                       0.0F);
        float_approach(&rig->modes.aim_goal.y, work.y, 0.0F, AIM_EASE_DIVISOR,
                       0.0F);
        float_approach(&rig->modes.aim_goal.z, work.z, 0.0F, AIM_EASE_DIVISOR,
                       0.0F);
        vector_subtract(&gap, &goal->target, &rig->modes.aim_goal);
        if (vector_length(&gap) > AIM_GOAL_SLACK) {
            float_approach(&goal->target.x, rig->modes.aim_goal.x, 0.0F,
                           AIM_EASE_DIVISOR, 0.0F);
            float_approach(&goal->target.y, rig->modes.aim_goal.y, 0.0F,
                           AIM_EASE_DIVISOR, 0.0F);
            float_approach(&goal->target.z, rig->modes.aim_goal.z, 0.0F,
                           AIM_EASE_DIVISOR, 0.0F);
        }
        return 1;
    }
    return 0;
}

// past any distance or view-space coordinate the searches below meet
#define FAR_AWAY 10000.0F

#define NEAREST_REACH 2.0F
#define NEAREST_HEIGHT 4.0F

// the index of the live foe nearest the player across the ground, within
// NEAREST_REACH of it and NEAREST_HEIGHT above or below, or 0 for none
unsigned char character_nearest_player(void)
{
    unsigned char found = 0;
    float nearest = FAR_AWAY;
    Unit *stepped = units;
    for (int i = 0; i < UNITS; i++, stepped++) {
        if (unit_is_live_foe(i)) {
            float height = ABS(stepped->position[1] - units[0].position[1]);
            if (!(height > NEAREST_HEIGHT)) {
                float distance =
                    length_xz(units[0].position[2] - stepped->position[2],
                              units[0].position[0] - stepped->position[0]);
                if (distance < NEAREST_REACH && distance < nearest) {
                    nearest = distance;
                    found = i;
                }
            }
        }
    }
    return found;
}

// the crowd: the live foes within CROWD_REACH of the player across the ground,
// and from CROWD_LOW to CROWD_HIGH above it
#define CROWD_REACH 12.0F
#define CROWD_LOW -4.0F
#define CROWD_HIGH 3.0F
// outside this height band, pull the foe's focus point toward the player.
// at CROWD_LOW or CROWD_HIGH the foe contributes the player's position
#define CROWD_BAND_LOW -3.0F
#define CROWD_BAND_HIGH 2.0F
// fold distances beyond CROWD_FOLD back toward the player by the excess
#define CROWD_FOLD 6.0F

// bound the player and nearby foes in view space. return the foe count and
// write the box centre in world coordinates. with several foes, shift the
// centre halfway toward the subject. with none, leave out unchanged
unsigned char crowd_count_and_centre(float *out, CameraRig *rig)
{
    int indices[UNITS];
    int count;
    int i;
    Unit *stepped = units;
    for (i = 0, count = 0; i < UNITS; i++, stepped++) {
        if (unit_is_live_foe(i)) {
            if (stepped->position[1] - units[0].position[1] < CROWD_LOW ||
                stepped->position[1] - units[0].position[1] > CROWD_HIGH) {
                continue;
            }
            float distance =
                length_xz(units[0].position[2] - stepped->position[2],
                          units[0].position[0] - stepped->position[0]);
            if (distance < CROWD_REACH) {
                indices[count++] = i;
            }
        }
    }
    if (count) {
        Vector least;
        least.x = FAR_AWAY;
        least.y = FAR_AWAY;
        least.z = FAR_AWAY;
        Vector most;
        most.x = -FAR_AWAY;
        most.y = -FAR_AWAY;
        most.z = -FAR_AWAY;
        // the player joins the box
        indices[count++] = 0;
        matrix_push(&camera_matrices.view);
        Vector point;
        for (int k = 0; k < count; k++) {
            int index = indices[k];
            unit_focus_point(&point, index);
            float lift = 0.0F;
            float rise = units[index].position[1] - units[0].position[1];
            // @hack redundant: a test against 0, which the next test implies
            if (rise < 0.0F) {
                if (rise < CROWD_BAND_LOW) {
                    lift = (rise - CROWD_BAND_LOW) * -1.0F;
                }
            } else if (rise > CROWD_BAND_HIGH) {
                lift = rise - CROWD_BAND_HIGH;
            }
            Vector apart;
            float scale = 1.0F - lift;
            vector_subtract(&apart, &point, &units[0].positions[0]);
            float length = vector_length(&apart);
            if (length >= CROWD_FOLD) {
                length -= (length - CROWD_FOLD) * 2.0F;
            }
            vector_set_length(&apart, &apart, length * scale);
            vector_add(&point, &apart, &units[0].positions[0]);
            matrix_current_transform_point_in_place(&point.x);
            if (point.x < least.x) {
                least.x = point.x;
            }
            if (point.x > most.x) {
                most.x = point.x;
            }
            if (point.y < least.y) {
                least.y = point.y;
            }
            if (point.y > most.y) {
                most.y = point.y;
            }
            if (point.z < least.z) {
                least.z = point.z;
            }
            if (point.z > most.z) {
                most.z = point.z;
            }
        }
        point.x = most.x + least.x;
        point.y = most.y + least.y;
        point.z = most.z + least.z;
        vector_scale(&point, &point, 0.5F);
        matrix_invert_rigid();
        matrix_current_transform_point_in_place(&point.x);
        if (count >= 3) {
            Vector focus;
            vector_scale(&focus, &rig->system->view.point, 0.5F);
            Vector half;
            vector_scale(&half, &point, 0.5F);
            vector_add(&point, &focus, &half);
        }
        matrix_stack_pop();
        out[0] = point.x;
        out[1] = point.y;
        out[2] = point.z;
        return count - 1;
    }
    return 0;
}

// how far inside the view's edge the point is kept
#define VIEW_CONE_MARGIN 0.2F
// view_cone_fit_distance returns this if the point fits with eye at target
#define VIEW_CONE_BEHIND 0.01F

float view_cone_fit_distance(CameraPose *pose, const Vector *point,
                             bool with_heights)
{
    Vector target;
    Vector eye;
    Vector axis;
    Vector foot;
    Vector at;
    vector_copy(&target, &pose->target);
    vector_copy(&eye, &pose->eye);
    if (!with_heights) {
        eye.y = 0.0F;
        target.y = 0.0F;
    }
    vector_subtract(&axis, &eye, &target);
    vector_copy(&at, point);
    if (!with_heights) {
        at.y = 0.0F;
    }
    float distance =
        vector_distance_to_line(&foot, &target, &eye, &at) + VIEW_CONE_MARGIN;
    // @hack redundant: at set to the way from foot to the point, which the
    // second vector_set_length overwrites unread
    vector_subtract(&at, &at, &foot);
    vector_set_length(&at, &at, distance);
    float slope = tan(pose->fov * 0.5F);
    if (0.0F != slope) {
        // @hack redundant: ABS of a distance that is never negative
        distance = ABS(distance) / slope;
    } else {
        distance = 0.0F;
    }
    vector_set_length(&at, &axis, distance);
    vector_add(&foot, &foot, &at);
    vector_subtract(&at, &foot, &target);
    if (vector_dot_inline(&axis, &at) < 0.0F) {
        distance = VIEW_CONE_BEHIND;
    } else {
        distance = vector_length(&at);
    }
    return distance;
}

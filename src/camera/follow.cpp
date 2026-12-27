#include <math.h>
#include <string.h>
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "character/actions.h"
#include "camera/aim.h"
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/rig.h"
#include "camera/settings.h"
#include "camera/subject.h"
#include "character/blow.h"
#include "character/info.h"
#include "collision/probe.h"
#include "collision/push_out.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/world.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "system/compiler.h"
#include "unit/unit.h"

void camera_follow_cut_choose(CameraRig *rig);
void camera_follow_begin(CameraRig *rig);
void camera_follow_stick_turn(CameraRig *rig);

// @hack link: changing __forceinline to inline changes the code of
// camera_follow_cut_choose and camera_rig_follow
static __forceinline bool subject_keeps_swing(CameraSubjectView *view,
                                              unsigned char subject)
{
    if (units[subject].move_subclass == MOVE_SUBCLASS_STRUCK) {
        return true;
    }
    unsigned short action = view->action;
    return ACTION_IS_PARRY(action);
}

CharacterInfo character_infos[CHARACTERS];

void camera_rig_follow(CameraRig *rig)
{
    camera_follow_begin(rig);
    camera_follow_step_set_up(rig);
    camera_follow_cut_choose(rig);
    camera_follow_target_track(rig);
    camera_follow_stick_turn(rig);
    camera_follow_eye_settle(rig);
    rig->goal.fov = CAMERA_FOV_DEFAULT;
    rig->goal.roll = 0.0F;
    camera_follow_eye_stage_step(rig);
    camera_follow_finish(rig);
    camera_rig_eye_unwall(rig);
}

// the first three cuts require mode_steps > CUT_AFTER_STEPS
#define CUT_AFTER_STEPS 20
// horizontal distances that allow a swing cut. SWING_NEAR is for a subject that
// is struck or parries, SWING_NEAR_BLOW for one that lands a blow while the
// player isn't underwater
#define SWING_NEAR 1.0F
#define SWING_NEAR_BLOW 2.0F
#define SWING_LINES 3
// the third cut needs the subject's point this near the eye
#define AIM_CUT_REACH 4.0F
// maximum shortfall from the distance needed to frame the subject using the
// stick
#define CONE_SHORT_MOST 1.25F

// restart the follow camera with the first of seven cuts that applies
void camera_follow_cut_choose(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    CameraPose *goal = &rig->goal;
    CameraModeState *modes = &rig->modes;
    // the first cut: the subject is behind the eye
    if (rig->mode_steps > CUT_AFTER_STEPS &&
        (!modes->aim_target_found ||
         (modes->aim_target_settings &&
          modes->aim_target_settings->cuts_with_aim_target))) {
        Vector ahead;
        Vector toward;
        ahead.x = goal->target.x - goal->eye.x;
        ahead.z = goal->target.z - goal->eye.z;
        vector_subtract(&toward, &view->point, &goal->eye);
        toward.y = 0.0F;
        ahead.y = 0.0F;
        if (vector_dot_inline(&ahead, &toward) < 0.0F) {
            rig->starting = 1;
            rig->begin_from = CAMERA_BEGIN_SUBJECT;
            rig->cut = 1;
            camera_follow_begin(rig);
            return;
        }
    }
    // second cut when the eye is too close. try a half turn around the subject,
    // then a quarter turn in each direction. use the first clear view. if all
    // three are blocked, take the longest clear stretch only if it improves on
    // the current distance
    if (rig->mode_steps > CUT_AFTER_STEPS &&
        (!modes->aim_target_found ||
         (modes->aim_target_settings &&
          modes->aim_target_settings->cuts_with_aim_target))) {
        float distance =
            distance_xz(goal->eye.x, goal->eye.z, view->point.x, view->point.z);
        if (((distance < SWING_NEAR &&
              subject_keeps_swing(view, camera_system.subject.unit)) ||
             (units[0].move_class != MOVE_CLASS_UNDERWATER &&
              distance < SWING_NEAR_BLOW &&
              unit_dealt_blow(&units[camera_system.subject.unit]))) &&
            !modes->swung) {
            int turns[SWING_LINES];
            Vector targets[SWING_LINES];
            Vector eyes[SWING_LINES];
            Vector hit;
            turns[0] = ANGLE_HALF_TURN;
            turns[1] = ANGLE_QUARTER_TURN;
            turns[2] = -ANGLE_QUARTER_TURN;
            float farthest = distance;
            int best = -1;
            int heading = (int)(atan2(view->point.x - goal->eye.x,
                                      view->point.z - goal->eye.z) *
                                RADIANS_TO_ANGLE);
            for (int i = 0; i < SWING_LINES; i++) {
                matrix_push_base();
                matrix_translate_xyz(view->point.x, view->point.y,
                                     view->point.z);
                matrix_rotate_y(heading + turns[i]);
                matrix_transform_point(&matrix_current, &targets[i].x,
                                       view->settings->target_floats);
                matrix_transform_point(&matrix_current, &eyes[i].x,
                                       view->settings->eye_floats);
                matrix_pop(1);
                if (!probe_segment_sight(&targets[i].x, &eyes[i].x, &hit, 0, 0,
                                         0)) {
                    best = i;
                    break;
                }
                distance =
                    distance_xz(targets[i].x, targets[i].z, hit.x, hit.z);
                if (distance > farthest) {
                    best = i;
                    farthest = distance;
                }
            }
            if (best >= 0) {
                vector_copy(&goal->target, &targets[best]);
                vector_copy(&goal->eye, &eyes[best]);
                rig->starting = 1;
                rig->begin_from = CAMERA_BEGIN_GOAL;
                rig->cut = 1;
                modes->swung = 1;
                camera_follow_begin(rig);
                return;
            }
        }
    }
    // the third cut: the eye is too near its target to see the aim target,
    // which lies farther off than the subject
    if (rig->mode_steps > CUT_AFTER_STEPS && !modes->swung &&
        modes->aim_target_found && modes->aim_target_settings &&
        subject_keeps_swing(view, camera_system.subject.unit)) {
        Vector between;
        vector_subtract(&between, &goal->target, &goal->eye);
        float distance = vector_length(&between);
        vector_subtract(&between, &view->point, &goal->eye);
        float to_subject = vector_length(&between);
        vector_subtract(&between, &modes->aim_target_point, &goal->eye);
        if (vector_length(&between) > to_subject &&
            to_subject < AIM_CUT_REACH &&
            view_cone_fit_distance(goal, &modes->aim_target_point, false) >
                distance) {
            rig->starting = 1;
            rig->begin_from = CAMERA_BEGIN_AIM_TARGET;
            rig->cut = 1;
            modes->swung = 1;
            camera_follow_begin(rig);
            return;
        }
    }
    // the fourth cut: the stage hides the subject from a held view whose eye
    // the stick didn't place on the last step
    if (modes->eye_held && !modes->eye_hold_off && !modes->stick_steering &&
        probe_segment_any_sight(&goal->eye.x, &view->point.x)) {
        rig->starting = 1;
        rig->begin_from = CAMERA_BEGIN_SUBJECT;
        rig->cut = 1;
        camera_follow_begin(rig);
        return;
    }
    // the fifth cut: the stick has brought the eye too near its target to see
    // the subject
    if (modes->eye_held && !modes->eye_hold_off && modes->stick_steering &&
        modes->aim_characters > 0) {
        float distance = vector_distance(&goal->target, &goal->eye);
        if (distance + CONE_SHORT_MOST <
            view_cone_fit_distance(goal, &view->point, false)) {
            rig->starting = 1;
            rig->begin_from = CAMERA_BEGIN_SUBJECT;
            rig->cut = 1;
            camera_follow_begin(rig);
            return;
        }
    }
    // sixth cut when the eye is at least as close to the aim target as to the
    // subject in the horizontal plane
    //
    // @bug logic: aim_target_find returns a boolean. aim_target_found never
    // reaches 2, so this cut cannot run
    if (modes->aim_target_found == 2 && modes->aim_target_settings) {
        Vector way;
        Vector middle;
        way.x = modes->aim_target_point.x - view->point.x;
        way.z = modes->aim_target_point.z - view->point.z;
        way.y = 0.0F;
        if (vector_length(&way) > modes->aim_target_settings->spread_least) {
            vector_scale(&way, &way, 0.5F);
            vector_add(&middle, &view->point, &way);
            middle.x = goal->eye.x - middle.x;
            middle.z = goal->eye.z - middle.z;
            middle.y = 0.0F;
            if (vector_dot_inline(&way, &middle) >= 0.0F) {
                rig->starting = 1;
                rig->begin_from = CAMERA_BEGIN_AIM_TARGET;
                rig->cut = 1;
                camera_follow_begin(rig);
                return;
            }
        }
    }
    // seventh cut when the subject moves too far from the eye while aiming
    if (modes->aim_target_found && modes->aim_target_settings) {
        Vector apart;
        vector_subtract(&apart, &view->point, &goal->eye);
        if (vector_length(&apart) > view->settings->distance_limit) {
            rig->starting = 1;
            rig->begin_from = CAMERA_BEGIN_AIM_TARGET;
            rig->cut = 1;
            camera_follow_begin(rig);
        }
    }
}

// on entry, choose the view from begin_from and clear the stage. on later
// steps clear rig->cut
void camera_follow_begin(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    Vector *points = &rig->goal.eye;
    Vector *eye_before = &rig->goal_before.eye;
    if (rig->starting) {
        // camera_rig_rates_reset clears cut
        unsigned char cut = rig->cut;
        rig->starting = 0;
        camera_rig_rates_reset(rig);
        rig->cut = cut;
        rig->approaching = 1;
        if (rig->begin_from == CAMERA_BEGIN_SUBJECT) {
            vector_copy(&points[1], &view->target);
            vector_copy(&points[0], &view->eye);
        } else if (rig->begin_from == CAMERA_BEGIN_POSE) {
            vector_copy(&points[1], &rig->pose.target);
            vector_copy(&points[0], &rig->pose.eye);
        } else if (rig->begin_from == CAMERA_BEGIN_AIM_TARGET) {
            camera_follow_turn_to_aim_target(rig);
        }
        Vector hit;
        Vector way;
        if (probe_segment_sight(&points[1].x, &points[0].x, &hit, 0, 0, 0)) {
            vector_subtract(&way, &hit, &points[1]);
            float length = vector_length(&way);
            if (length > FOLLOW_CLEARANCE) {
                vector_set_length(&way, &way, length - FOLLOW_CLEARANCE);
                vector_add(&points[0], &points[1], &way);
            } else {
                vector_scale(&way, &way, FOLLOW_STOP_SHORT);
                vector_subtract(&points[0], &hit, &way);
            }
        }
        camera_rig_eye_settle(rig);
        Vector sphere;
        Vector push;
        vector_copy(&sphere, &points[0]);
        sphere.w = FOLLOW_CLEARANCE;
        if (sphere_push_out_rounds(&sphere.x, &push, 1)) {
            vector_add(&points[0], &sphere, &push);
        }
        vector_copy(eye_before, &points[0]);
        memset(&rig->slack.orbit, 0, sizeof(rig->slack.orbit));
        point_set(&rig->slack.target, 0.02F, 0.02F, 0.02F);
        point_set(&rig->slack.eye, 0.05F, 0.05F, 0.05F);
        CameraModeState *modes = &rig->modes;
        modes->unk_88 = 0.0F;
        modes->look_met_before = FOLLOW_LOOK_NONE;
        modes->look_met = FOLLOW_LOOK_NONE;
        modes->aim_characters = 0;
        modes->stick_steering = 0;
        modes->stick_moved = 0;
        point_set(&modes->subject_move, 0.0F, 0.0F, 1.0F);
        // keep the view held after leaving CAMERA_MODE_FIRST_PERSON
        if (rig->mode_before != CAMERA_MODE_FIRST_PERSON) {
            modes->eye_held = 0;
            modes->eye_hold_off = 0;
            modes->unk_a0 = 1.0F;
            modes->unk_a4 = 0;
        }
    } else {
        rig->cut = 0;
        rig->approaching = 1;
    }
}

void camera_follow_step_set_up(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    CameraPose *divisor = &rig->divisor;
    rig->modes.look_met_before = rig->modes.look_met;
    // @hack redundant: this stores the eye divisors and their w, then stores
    // them again below. the later stores are enough on their own
    rig->divisor.eye.x = rig->divisor.eye.y = divisor->eye.z = 8.0F;
    rig->divisor.target.x = rig->divisor.target.y = rig->divisor.target.z =
        4.0F;
    rig->divisor.distance = 8.0F;
    rig->divisor.fov = 4.0F;
    rig->divisor.roll = 72.0F;
    rig->divisor.eye.w = 1.0F;
    rig->divisor.tilt = 8;
    rig->divisor.turn = 8;
    rig->unwall = rig->unk_8fe = rig->unk_8ff = 0;
    rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
    rig->pose_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
    divisor->target.w = 1.0F;
    rig->divisor.eye.x = rig->divisor.eye.y = rig->divisor.eye.z =
        view->settings->eye_divisor;
    rig->limit.eye.x = rig->limit.eye.y = rig->limit.eye.z = 0.2F;
    divisor->eye.w = 1.0F;
    rig->limit.eye.w = 1.0F;
    // @hack redundant: subject_turn holds view->angles.y in a short across a
    // barrier. the angle expression can read view->angles.y directly
    short subject_turn = view->angles.y;
    _ReadWriteBarrier();
    float angle = (short)(rig->goal.turn - subject_turn) * ANGLE_TO_RADIANS;
    // @hack redundant: the short already keeps the angle within half a turn, so
    // this takes off nothing. the first test below only turns
    // -HALF_TURN_RADIANS positive, and the one reader takes the size alone
    angle -= (int)(angle * (1.0F / TURN_RADIANS)) * TURN_RADIANS;
    rig->modes.turn_from_subject = angle;
    if (rig->modes.turn_from_subject <= -HALF_TURN_RADIANS) {
        rig->modes.turn_from_subject += TURN_RADIANS;
    }
    if (rig->modes.turn_from_subject > HALF_TURN_RADIANS) {
        rig->modes.turn_from_subject -= TURN_RADIANS;
    }
    bool found = aim_target_find(&rig->modes.aim_target, view->backward);
    rig->modes.aim_target_found = found;
    if (found) {
        Unit *unit = rig->modes.aim_target;
        ModelFile *file = unit->file;
#ifdef NGB_ARM64
        ModelCameraSection *section = ngb::unit_camera(&file->pack);
#else
        ModelCameraSection *section = (ModelCameraSection *)pack_child_at(
            &file->pack, UNIT_OWN_FILE_CAMERA);
#endif
        rig->modes.aim_target_settings =
            section->settings[model_camera_settings_index];
        // @hack redundant: these stores spell out point_set with a barrier
        // among them
        Vector point;
        point.x = 0.0F;
        _ReadWriteBarrier();
        point.y = 0.0F;
        point.z = 0.0F;
        point.w = 1.0F;
        int part = 0;
        if (unit->model) {
            part = model_file_point(&point.x, unit->model->file, 0);
            if (part < 0) {
                PartTreeEntry *entry =
                    model_tree_entry_inline(unit->model, PART_TREE_FOCUS);
                part = entry ? entry->children[0] : 0;
            }
        }
        matrix_stack_push();
        matrix_load_at(&rig->modes.aim_target->matrices[0],
                       rig->modes.aim_target->position);
        matrix_product(
            &matrix_current,
            &rig->modes.aim_target->matrices[UNIT_OWN_MATRICES + part],
            &matrix_current);
        matrix_current_transform_point(&rig->modes.aim_target_point.x,
                                       &point.x);
        rig->modes.aim_target_point.w = 1.0F;
        matrix_pop(1);
    } else {
        rig->modes.aim_target_settings = 0;
    }
}

// a full push of the stick turns the eye STICK_TURN a step, 2.2 degrees in
// radians, and raises it STICK_RISE
#define STICK_TURN 0.038397245F
#define STICK_RISE 0.1F
// compare target-to-eye headings for the goal and the subject view. during
// a hold approach, a gap between 60 and 120 degrees restricts the stick to
// turns away from 90 degrees
#define SIDE_BAND_NEAR 0x2aaa
#define SIDE_BAND_FAR 0x5556
// how far over or under the subject view's eye the stick takes the eye
#define RISE_REACH 2.5F
// if blocked beyond NEAR_PULL_FROM, cap the radius at distance_most and
// subtract NEAR_PULL
#define NEAR_PULL_FROM 1.5F
#define NEAR_PULL 0.05F
// the divisor of the ease of an eye out to distance_least
#define DISTANCE_LEAST_EASE 128.0F

// turn the goal's eye about its target by the right stick's x, and raise or
// lower it by the y, short of the stage
void camera_follow_stick_turn(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    Vector *points = &rig->goal.eye;
    if (view->underwater == 1 || view->action == ACTION_HOLD_DIRECT ||
        view->action == ACTION_RESET_CAMERA_STICK ||
        rig->modes.aim_target_found || !pad_control_toggle) {
        rig->modes.stick_moved = 0;
        rig->modes.stick_steering = 0;
        return;
    }
    // the stick's y and x, each a share s of its throw taken to
    // s * s * s * (2 - |s|)
    float axes[2];
    unsigned int i = 0;
    short *stick = &pads[player_pads[0]].sticks[PAD_RIGHT_STICK_Y];
    do {
        axes[i] = *stick * (1.0F / PAD_STICK_FULL);
        float cube = axes[i] * axes[i] * axes[i];
        if (axes[i] > 0.0F) {
            axes[i] = cube * 2.0F - axes[i] * cube;
        } else {
            axes[i] = cube * 2.0F + (axes[i] * cube);
        }
        i++;
        stick++;
    } while (i < 2);
    if (!rig->modes.eye_held) {
        rig->modes.stick_moved = 0;
        if (0.0F == axes[0] && 0.0F == axes[1]) {
            rig->modes.stick_steering = 0;
            return;
        }
    }
    if (0.0F != axes[0] || 0.0F != axes[1]) {
        rig->modes.stick_moved = 1;
    }
    rig->modes.stick_steering = 1;
    rig->modes.eye_held = 1;

    Vector *target = &points[1];
    Vector offset;
    vector_subtract(&offset, &points[0], &points[1]);
    matrix_push_base();
    float turn = axes[1] * STICK_TURN;
    float rise = axes[0] * STICK_RISE;
    if (view->action == ACTION_HOLD_UPRIGHT ||
        view->action == ACTION_HOLD_ACROSS_CAPPED ||
        view->action == ACTION_HOLD_RULE_FACING ||
        view->action == ACTION_SNAP_TO_HOLD ||
        view->action == ACTION_HOLD_ACROSS) {
        // signed turn from the goal heading to the subject view's heading, both
        // measured from target to eye
        int heading_gap = (int)(atan2(view->eye.x - view->target.x,
                                      view->eye.z - view->target.z) *
                                RADIANS_TO_ANGLE);
        heading_gap -= (int)(atan2(offset.x, offset.z) * RADIANS_TO_ANGLE);
        heading_gap &= ANGLE_TURN - 1;
        if (heading_gap >= ANGLE_HALF_TURN) {
            heading_gap -= ANGLE_TURN;
        }
        if (heading_gap < 0) {
            if (heading_gap > -ANGLE_QUARTER_TURN) {
                if (heading_gap < -SIDE_BAND_NEAR && turn > 0.0F) {
                    turn = 0.0F;
                }
            } else if (heading_gap > -SIDE_BAND_FAR && turn < 0.0F) {
                turn = 0.0F;
            }
        } else if (heading_gap > ANGLE_QUARTER_TURN) {
            if (heading_gap < SIDE_BAND_FAR && turn > 0.0F) {
                turn = 0.0F;
            }
        } else if (heading_gap > SIDE_BAND_NEAR && turn < 0.0F) {
            turn = 0.0F;
        }
    }
    // @hack redundant: the base loaded again and moved to the target, which
    // change no direction
    matrix_load_base();
    matrix_translate(&target->x);
    matrix_rotate_y_radians(turn);
    matrix_current_transform_direction_in_place(&offset.x);
    matrix_pop(1);

    {
        Vector eye;
        Vector placed;
        Vector above;
        Vector below;
        vector_add(&eye, target, &offset);
        {
            Vector hit;
            Vector way;
            if (probe_segment_sight(&target->x, &eye.x, &hit, 0, 0, 0)) {
                vector_subtract(&way, &hit, target);
                float length = vector_length(&way);
                if (length <= FOLLOW_CLEARANCE) {
                    vector_scale(&way, &way, FOLLOW_STOP_SHORT);
                    vector_subtract(&eye, &hit, &way);
                    vector_subtract(&offset, &eye, target);
                } else {
                    vector_set_length(&offset, &way, length - FOLLOW_CLEARANCE);
                }
            }
            vector_add(&eye, target, &offset);
            // raise a submerged eye when the target is above the volume top
            //
            // @hack redundant: the early return already excludes underwater
            // views here and in the two tests below
            if (view->underwater != 1 &&
                point_raise_to_volume_top(&hit, &eye)) {
                float depth = hit.y - eye.y;
                if (offset.y < 0.0F && depth > 0.0F &&
                    points[1].y - hit.y > 0.0F) {
                    Vector under;
                    // @bug logic: depth / offset.y is negative, reversing
                    // the offset. applying the result from the target puts
                    // the eye above and beyond the target
                    vector_scale(&under, &offset, depth / offset.y);
                    float length = vector_length(&under);
                    if (length > FOLLOW_CLEARANCE) {
                        length -= FOLLOW_CLEARANCE;
                    }
                    vector_set_length(&offset, &under, length);
                }
            }
        }

        float height = points[1].y + offset.y + rise;
        if (rise > 0.0F && height > view->eye.y + RISE_REACH) {
            rise = 0.0F;
        } else if (rise < 0.0F && height < view->eye.y - RISE_REACH) {
            rise = 0.0F;
        }
        // test the vertical move, clearance above and below, and sight from
        // the target. an obstruction or a volume too close below the eye
        // sends control to the near label
        {
            Vector raised;
            Vector upper;
            bool blocked = false;
            vector_add(&placed, target, &offset);
            vector_copy(&raised, &placed);
            raised.y += rise;
            if (rise < 0.0F) {
                vector_copy(&eye, &raised);
                vector_copy(&upper, &placed);
            } else {
                vector_copy(&eye, &placed);
                vector_copy(&upper, &raised);
            }
            vector_copy(&above, &raised);
            vector_copy(&below, &raised);
            above.y += FOLLOW_CLEARANCE;
            below.y -= FOLLOW_CLEARANCE;
            if (probe_segment_any_sight(&upper.x, &below.x) ||
                probe_segment_any_sight(&eye.x, &above.x)) {
                goto near;
            }
            if (probe_segment_any_sight(&target->x, &raised.x)) {
                blocked = true;
                goto near;
            }
            Vector top;
            if (view->underwater != 1 &&
                point_raise_to_volume_top(&top, &below)) {
                goto near;
            }

            // cap horizontal distance at distance_most and ease out to
            // distance_least when clear. divide by the tilt cosine to
            // recover the full distance along the sight line
            {
                Vector between;
                Vector flat;
                vector_copy(&placed, &raised);
                between.x = placed.x - target->x;
                between.y = placed.y - target->y;
                between.z = placed.z - target->z;
                vector_copy(&flat, &between);
                flat.y = 0.0F;
                float across = vector_length(&flat);
                if (across > view->settings->distance_most) {
                    Vector flat_unit;
                    Vector between_unit;
                    across = view->settings->distance_most;
                    vector_normalize(&flat_unit, &flat);
                    vector_normalize(&between_unit, &between);
                    float cosine =
                        cos(vector_angle_units(&flat_unit, &between_unit) *
                            ANGLE_TO_RADIANS);
                    vector_set_length(&between, &between,
                                      0.0F == cosine
                                          ? view->settings->distance_least
                                          : across / cosine);
                    placed.x = target->x + between.x;
                    placed.y = target->y + between.y;
                    placed.z = target->z + between.z;
                    goto place;
                }
                if (across < view->settings->distance_least) {
                    Vector found;
                    Vector flat_unit;
                    Vector between_unit;
                    float_approach(&across, view->settings->distance_least,
                                   0.0F, DISTANCE_LEAST_EASE, 0.0F);
                    vector_normalize(&flat_unit, &flat);
                    vector_normalize(&between_unit, &between);
                    float cosine =
                        cos(vector_angle_units(&flat_unit, &between_unit) *
                            ANGLE_TO_RADIANS);
                    vector_set_length(&between, &between,
                                      0.0F == cosine
                                          ? view->settings->distance_least
                                          : across / cosine);
                    vector_add(&found, &points[1], &between);
                    if (found.y < view->eye.y + RISE_REACH &&
                        found.y > view->eye.y - RISE_REACH &&
                        !probe_segment_any_sight(&target->x, &found.x)) {
                        Vector sphere;
                        vector_copy3(&sphere, &found);
                        sphere.w = FOLLOW_CLEARANCE;
                        if (!probe_sphere_any_sight(&sphere.x)) {
                            vector_copy(&placed, &found);
                        }
                    }
                }
                goto place;
            }

        // cancel the vertical move and pull in. probe down slightly closer to
        // the target to keep FOLLOW_CLEARANCE above the floor or volume top.
        // skip that probe if the target lost sight of the proposed position
        near: {
            Vector between;
            Vector point;
            vector_copy3(&point, &placed);
            vector_subtract(&between, &placed, target);
            float length = vector_length(&between);
            if (length > NEAR_PULL_FROM) {
                if (length > view->settings->distance_most) {
                    length = view->settings->distance_most;
                }
                vector_set_length(&between, &between, length - NEAR_PULL);
                vector_add(&point, target, &between);
            }
            Vector step;
            Vector from;
            Vector to;
            Vector hit;
            Vector short_of;
            if (!blocked) {
                bool landed = false;
                step.x = point.x - target->x;
                step.y = point.y - target->y;
                step.z = point.z - target->z;
                float distance = vector_length(&step);
                if (distance > FOLLOW_CLEARANCE) {
                    vector_set_length(&step, &step,
                                      distance - FOLLOW_CLEARANCE);
                    vector_add(&from, target, &step);
                    to.x = from.x;
                    to.z = from.z;
                    to.y = from.y - FOLLOW_CLEARANCE;
                    if (probe_segment_sight(&from.x, &to.x, &hit, 0, 0, 0)) {
                        landed = true;
                        vector_subtract(&short_of, &hit, &from);
                        vector_scale(&short_of, &short_of, FOLLOW_STOP_SHORT);
                        vector_subtract(&to, &hit, &short_of);
                    }
                    if ((view->underwater != 1 &&
                         point_raise_to_volume_top(&hit, &to)) ||
                        landed) {
                        to.x = point.x;
                        to.z = point.z;
                        to.y = hit.y + FOLLOW_CLEARANCE;
                        if (!probe_segment_any_sight(&point.x, &to.x) &&
                            !probe_segment_any_sight(&target->x, &to.x)) {
                            vector_copy3(&placed, &to);
                            goto place;
                        }
                    }
                }
            }
            vector_copy3(&placed, &point);
        }

        place:
            vector_subtract(&offset, &placed, target);
        }
    }
    {
        Vector hit;
        Vector short_of;
        vector_add(&points[0], target, &offset);
        if (probe_segment_sight(&target->x, &points[0].x, &hit, 0, 0, 0)) {
            short_of.x = hit.x - target->x;
            short_of.y = hit.y - target->y;
            short_of.z = hit.z - target->z;
            vector_scale(&short_of, &short_of, FOLLOW_STOP_SHORT);
            points[0].x = hit.x - short_of.x;
            points[0].y = hit.y - short_of.y;
            points[0].z = hit.z - short_of.z;
        }
    }
}

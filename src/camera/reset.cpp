#include <math.h>
#include <string.h>
#include "character/actions.h"
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/subject.h"
#include "game/pad_control.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "motion/pose.h"

void camera_system_reset(CameraSystem *system)
{
    system->current = CAMERA_RIG_NONE;
    system->paused = 0;
    CameraSubjectView *view = &system->view;
    CameraSubject *subject = &system->subject;
    subject->unit = 0;
    subject->unit_before = 0;
    subject->replaced_unit = 0;
    subject->changed = 0;
    subject->part = 2;
    subject->replaced_part = 2;
    matrix_base_get(&view->unit_matrix);
    matrix_base_get(&view->placed);
    matrix_base_get(&view->inverse);
    for (int i = 0; i < CAMERA_SUBJECT_POINTS; i++) {
        point_set(&view->points[i], 0.0F, 0.0F, 0.0F);
    }
    memset(&view->angles, 0, sizeof(view->angles));
    memset(&view->angles_before, 0, sizeof(view->angles_before));
    view->action = ACTION_IDLE;
    view->unk_136 = 0;
    view->tipped = 0;
    view->changed = 0;
    view->turned = 0;
    view->control_action_before = PAD_CONTROL_NONE;
    view->control_action = PAD_CONTROL_NONE;
    view->underwater = 0;
    view->backward = 0;
    for (int i = 0; i < CAMERA_RIGS; i++) {
        camera_rig_reset(&system->rigs[i]);
    }
    int index = camera_rig_new();
    if (camera_rig_is_used(index)) {
        camera_system.current = index;
    }
}

void camera_rig_reset(CameraRig *rig)
{
    memset(&rig->pose, 0, sizeof(rig->pose));
    rig->pose.fov = CAMERA_FOV_DEFAULT;
    // @hack redundant: roll set to the 0 the memset gave it
    rig->pose.roll = 0.0F;
    rig->pose.eye.z = -5.0F;
    rig->goal = rig->pose;
    rig->shown = rig->pose;
    memset(&rig->change, 0, sizeof(rig->change));
    rig->used = 0;
    rig->request_pending = 0;
    rig->request_mode = CAMERA_MODE_START;
    rig->request_resumed = 0;
    memset(&rig->request, 0, sizeof(rig->request));
    memset(&rig->modes, 0, sizeof(rig->modes));
    rig->modes.target.target_slack = CAMERA_TARGET_SLACK_RESET;
    rig->script_passes = 1;
    rig->modes.script.exit = CAMERA_SCRIPT_EXIT_POSE;
    rig->modes.target.eye_slack = CAMERA_EYE_SLACK_RESET;
    // @hack redundant: shake_on set here and again by camera_rig_rates_reset
    rig->shake_on = 1;
    // @bug logic: reset leaves shake_word active and sets shake_playing to
    // CAMERA_SHAKE_STOP. the next stop request looks like a duplicate, so
    // the old shake plays to the end
    rig->shake_playing = 0;
    rig->shake_asked = 0;
    rig->shake_repeats = 0;
    rig->shake_curve = 0;
    for (int i = 0; i < CAMERA_WAVES; i++) {
        rig->waves[i].used = 0;
    }
    rig->system = &camera_system;
    rig->pose_before = rig->pose;
    rig->goal_before = rig->pose;
    rig->mode_before = CAMERA_MODE_START;
    rig->mode_steps = 0;
    CameraRig *each;
    int i;
    for (i = 0, each = camera_system.rigs; i < CAMERA_RIGS; i++, each++) {
        if (each == rig) {
            rig->index = i;
            break;
        }
    }
    rig->mode = CAMERA_MODE_START;
    rig->return_mode = CAMERA_MODE_START;
    rig->fallback_mode = CAMERA_MODE_FOLLOW;
    rig->held = 0;
    rig->starting = 1;
    rig->begin_from = CAMERA_BEGIN_SUBJECT;
    camera_rig_rates_reset(rig);
}

Angles matrix_forward_angles(const Matrix *matrix)
{
    Vector forward = {0.0F, 0.0F, 1.0F, 1.0F};
    matrix_push(matrix);
    matrix_current_transform_direction_in_place(&forward.x);
    matrix_pop(1);
    int turn = (int)(atan2(forward.x, forward.z) * RADIANS_TO_ANGLE);
    float ground_squared = vector_dot_xz(&forward, &forward);
    if (0.0F == ground_squared) {
        // @bug logic: a vertical unit vector gets an eighth turn of tilt. the
        // correct tilt is a quarter turn. camera_subject_view_update is the
        // only caller and never uses the stored tilt
        ground_squared = 1.0F;
    }
    int tilt =
        (int)(atan2(forward.y, sqrt(ground_squared)) * -RADIANS_TO_ANGLE) &
        (ANGLE_TURN - 1);
    // @hack redundant: the tilt made signed, which the mask below undoes
    if (tilt > ANGLE_HALF_TURN) {
        tilt -= ANGLE_TURN;
    }
    Angles angles;
    angles.x = tilt & (ANGLE_TURN - 1);
    angles.y = turn & (ANGLE_TURN - 1);
    return angles;
}

void camera_rig_rates_reset(CameraRig *rig)
{
    CameraPose *slack = &rig->slack;
    slack->eye.x = 0.1F;
    slack->eye.y = 0.1F;
    slack->eye.z = 0.1F;
    slack->eye.w = 1.0F;
    slack->target.x = 0.1F;
    slack->target.y = 0.1F;
    slack->target.z = 0.1F;
    slack->target.w = 1.0F;
    slack->tilt = ANGLE_TURN / 360;
    slack->turn = ANGLE_TURN / 360;
    slack->distance = 0.1F;
    slack->fov = 0.0F;
    slack->roll = 0.0F;
    CameraPose *limit = &rig->limit;
    limit->eye.x = limit->eye.y = limit->eye.z = 0.4F;
    limit->eye.w = 1.0F;
    limit->target.x = limit->target.y = limit->target.z = 0.4F;
    limit->target.w = 1.0F;
    limit->tilt = limit->turn = ANGLE_TURN / 225;
    limit->distance = 0.4F;
    limit->fov = 2 * DEGREES_TO_RADIANS;
    limit->roll = DEGREES_TO_RADIANS;
    rig->divisor.eye.x = rig->divisor.eye.y = rig->divisor.eye.z = 8.0F;
    rig->divisor.eye.w = 1.0F;
    rig->divisor.target.x = rig->divisor.target.y = rig->divisor.target.z =
        4.0F;
    rig->divisor.target.w = 1.0F;
    rig->divisor.tilt = 8;
    rig->divisor.turn = 8;
    rig->divisor.distance = 8.0F;
    rig->divisor.fov = 4.0F;
    rig->divisor.roll = 72.0F;
    rig->cut = 0;
    rig->unk_8fa = 1;
    rig->approaching = 0;
    rig->unwall = rig->unk_8fe = rig->unk_8ff = 0;
    rig->shake_on = 1;
    rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
    rig->pose_solve = CAMERA_POSE_EYE_FROM_ORBIT;
}

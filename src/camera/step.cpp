#include <math.h>
#include <stddef.h>
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#include "pack_bindings.h"
#endif
#include "character/actions.h"
#include "camera/aim.h"
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/settings.h"
#include "camera/subject.h"
#include "camera/view.h"
#include "character/move.h"
#include "character/state.h"
#include "collision/probe.h"
#include "collision/push_out.h"
#include "game/pad_control.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "map/camera_area.h"
#include "math/angle.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "motion/pose.h"
#include "render/state_cache.h"
#include "scene/scene.h"
#include "unit/part.h"
#include "unit/unit.h"
#include "camera/step/values.inc"

// a shake or a wave whose origin is farther than this from the shown eye is
// scaled by this over the distance
#define ORIGIN_FAR 9.0F
#define SHAKE_CURVE_END 0xffff

void camera_subject_view_update(CameraSystem *system);
void camera_rig_requests_update(CameraRig *rig);
void camera_rig_request_apply(CameraRig *rig);
void camera_rig_pose_approach(CameraRig *rig);
void camera_rig_shown_unwall(CameraRig *rig);
void camera_rig_shown_set(CameraRig *rig);
void camera_view_update(void);
void camera_rig_change_update(CameraRig *rig);
void camera_rig_shake_step(CameraRig *rig);
void camera_rig_waves_step(CameraRig *rig);
void camera_rig_shake_apply(CameraRig *rig);
void camera_rig_waves_apply(CameraRig *rig);

static inline void floats2_copy(float *to, const float *from)
{
    to[0] = from[0];
    to[1] = from[1];
}

// move *angle by whole turns into (-pi, pi]
static inline void radians_wrap(float *angle)
{
    float a = *angle;
    *angle = a - (float)(int)(a * (1.0F / TURN_RADIANS)) * TURN_RADIANS;
    if (*angle <= -(TURN_RADIANS / 2)) {
        *angle += TURN_RADIANS;
    }
    if (*angle > TURN_RADIANS / 2) {
        *angle -= TURN_RADIANS;
    }
}

// @hack link: relaxing __forceinline to inline changes the code of
// camera_rig_shake_step
static __forceinline void camera_rig_shake_stop(CameraRig *rig)
{
    rig->shake_playing = 0;
    rig->shake_asked = CAMERA_SHAKE_NONE;
    rig->shake_sideways = 0;
    rig->shake_word = 0;
    rig->shake_repeats = 0;
    rig->shake_curve = 0;
    rig->shake_origin[3] = 0.0F;
}

// the shake curves: a float's bits for each step, then SHAKE_CURVE_END
int camera_shake_curve_00[2] = {
#include "camera/step/camera_shake_curve_00.inc"
};

int camera_shake_curve_01[26] = {
#include "camera/step/camera_shake_curve_01.inc"
};

int camera_shake_curve_02[26] = {
#include "camera/step/camera_shake_curve_02.inc"
};

int camera_shake_curve_03[26] = {
#include "camera/step/camera_shake_curve_03.inc"
};

int camera_shake_curve_04[26] = {
#include "camera/step/camera_shake_curve_04.inc"
};

int camera_shake_curve_05[26] = {
#include "camera/step/camera_shake_curve_05.inc"
};

int camera_shake_curve_06[26] = {
#include "camera/step/camera_shake_curve_06.inc"
};

int camera_shake_curve_07[26] = {
#include "camera/step/camera_shake_curve_07.inc"
};

int camera_shake_curve_08[17] = {
#include "camera/step/camera_shake_curve_08.inc"
};

int camera_shake_curve_09[9] = {
#include "camera/step/camera_shake_curve_09.inc"
};

int camera_shake_curve_10[8] = {
#include "camera/step/camera_shake_curve_10.inc"
};

int camera_shake_curve_11[8] = {
#include "camera/step/camera_shake_curve_11.inc"
};

int camera_shake_curve_12[8] = {
#include "camera/step/camera_shake_curve_12.inc"
};

int camera_shake_curve_13[8] = {
#include "camera/step/camera_shake_curve_13.inc"
};

int camera_shake_curve_14[8] = {
#include "camera/step/camera_shake_curve_14.inc"
};

int camera_shake_curve_15[8] = {
#include "camera/step/camera_shake_curve_15.inc"
};

int camera_shake_curve_16[8] = {
#include "camera/step/camera_shake_curve_16.inc"
};

int camera_shake_curve_17[8] = {
#include "camera/step/camera_shake_curve_17.inc"
};

int camera_shake_curve_18[8] = {
#include "camera/step/camera_shake_curve_18.inc"
};

int *camera_shake_curves[19] = {
#include "camera/step/camera_shake_curves.inc"
};

int camera_shake_curve_count = CAMERA_SHAKE_CURVE_COUNT_INITIAL;

CameraSettings camera_settings_default = {
#include "camera/step/camera_settings_default.inc"
};

CameraSettings camera_settings_underwater = {
#include "camera/step/camera_settings_underwater.inc"
};

CameraSettings camera_settings_afloat = {
#include "camera/step/camera_settings_afloat.inc"
};

KeptViewMatrix kept_view_matrix;

void camera_rigs_step_paused(void)
{
    camera_subject_view_update(&camera_system);
    kept_view_matrix.kept = 0;
    camera_system.paused = world_paused != 0;
    for (int i = 0; i < CAMERA_RIGS; i++) {
        CameraRig *rig = &camera_system.rigs[i];
        if (!rig->used) {
            continue;
        }
        if (camera_system.paused == 1 && rig->held) {
            camera_rig_shown_set(rig);
        } else {
            camera_rig_requests_update(rig);
            camera_rig_request_apply(rig);
            if (!rig->held) {
                camera_rig_mode_step(rig);
                camera_rig_pose_approach(rig);
                camera_pose_solve(&rig->pose, rig->pose_solve);
                camera_rig_change_update(rig);
                camera_rig_shown_set(rig);
                camera_rig_shake_step(rig);
                camera_rig_waves_step(rig);
                camera_rig_shown_unwall(rig);
                camera_rig_shake_apply(rig);
                camera_rig_waves_apply(rig);
            }
        }
        if (rig->mode_before != rig->mode &&
            rig->mode_before != CAMERA_MODE_FIRST_PERSON &&
            rig->mode_before != CAMERA_MODE_FOE &&
            rig->mode_before != CAMERA_MODE_FOLLOW_NO_RETURN) {
            rig->return_mode = rig->mode_before;
        }
        rig->pose_before = rig->pose;
        rig->goal_before = rig->goal;
        rig->mode_before = rig->mode;
    }
    camera_rig_view_take(camera_system.current);
    camera_system.view.control_action_before =
        camera_system.view.control_action;
    camera_system.subject.unit_before = camera_system.subject.unit;
    camera_view_update();
}

void camera_rigs_step(void)
{
    camera_subject_view_update(&camera_system);
    kept_view_matrix.kept = 0;
    camera_system.paused = world_paused != 0;
    for (int i = 0; i < CAMERA_RIGS; i++) {
        CameraRig *rig = &camera_system.rigs[i];
        if (!rig->used) {
            continue;
        }
        if (camera_system.paused == 1 && rig->held) {
            camera_rig_shown_set(rig);
        } else {
            camera_rig_requests_update(rig);
            camera_rig_request_apply(rig);
            if (!rig->held) {
                if (camera_system.paused) {
                    camera_rig_shown_set(rig);
                } else {
                    camera_rig_mode_step(rig);
                    camera_rig_pose_approach(rig);
                    camera_pose_solve(&rig->pose, rig->pose_solve);
                    camera_rig_change_update(rig);
                    camera_rig_shown_set(rig);
                    camera_rig_shake_step(rig);
                    camera_rig_waves_step(rig);
                }
                camera_rig_shown_unwall(rig);
                camera_rig_shake_apply(rig);
                camera_rig_waves_apply(rig);
            }
        }
        if (rig->mode_before != rig->mode &&
            rig->mode_before != CAMERA_MODE_FIRST_PERSON &&
            rig->mode_before != CAMERA_MODE_FOE &&
            rig->mode_before != CAMERA_MODE_FOLLOW_NO_RETURN) {
            rig->return_mode = rig->mode_before;
        }
        rig->pose_before = rig->pose;
        rig->goal_before = rig->goal;
        rig->mode_before = rig->mode;
    }
    camera_rig_view_take(camera_system.current);
    camera_system.view.control_action_before =
        camera_system.view.control_action;
    camera_system.subject.unit_before = camera_system.subject.unit;
    camera_view_update();
}

// the lean from upright past which the subject is tipped, in 16-bit turns, and
// the turn in a step past which it has turned, in radians
#define SUBJECT_TIPPED (50 * ANGLE_TURN / 360)
#define SUBJECT_TURNED (5 * DEGREES_TO_RADIANS)

void camera_subject_view_update(CameraSystem *system)
{
    CameraSubjectView *view = &system->view;
    view->angles_before = view->angles;
    vector_copy(&view->point_before, &view->point);
    if (units[system->subject.unit].family == UNIT_NO_FAMILY) {
        system->subject.unit = 0;
        system->subject.replaced_unit = 0;
        system->subject.replaced_part = system->subject.part =
            unit_focus_part(0);
    }
    unsigned char subject = system->subject.unit;
    Unit *unit = &units[subject];
    if (unit->family == UNIT_CHARACTER) {
        view->action = unit_move_action(unit, unit->move);
    } else {
        view->action = ACTION_NONE;
    }
    if (unit->move_class == MOVE_CLASS_UNDERWATER) {
        view->underwater = 1;
        view->settings = &camera_settings_underwater;
    } else if (unit->move_class == MOVE_CLASS_AFLOAT) {
        view->underwater = 0;
        view->settings = &camera_settings_afloat;
    } else {
        view->underwater = 0;
        Unit *found;
        CameraSettings *settings = 0;
        if (aim_target_find(&found, view->backward)) {
#ifdef NGB_ARM64
            ModelCameraSection *section = ngb::unit_camera(&found->file->pack);
#else
            ModelCameraSection *section = (ModelCameraSection *)pack_child_at(
                &found->file->pack, UNIT_OWN_FILE_CAMERA);
#endif
            if (section && section->settings) {
                // follow is at offset zero, so a null entry yields null
                // settings
                settings =
                    &section->settings[model_camera_settings_index]->follow;
            }
        }
        if (settings) {
            view->settings = settings;
        } else {
            view->settings = &camera_settings_default;
        }
    }
    if (unit->move == unit->move_before &&
        subject == system->subject.unit_before) {
        view->changed = 0;
    } else {
        view->changed = 1;
    }
    unit_focus_point(&view->point, subject);
#ifdef NGB_ARM64
    // the port's flash step. the view leaves for where he will land
    if (ngb::flash_step) {
        ngb::flash_step->lead(&view->point, subject);
    }
#endif
    Vector eye_offset;
    vector_copy(&eye_offset, &view->settings->eye);
    Vector target_offset;
    vector_copy(&target_offset, &view->settings->target);
    vector_set(&view->ahead, 0.0F, 0.0F, 1.0F, 1.0F);
    matrix_push_base();
    {
        Matrix unit_matrix;
        matrix_copy_inline(&unit_matrix, &matrix_current);
        // @hack redundant: chosen looks up the subject's unit again and tests
        // it for null, which it never is. unit already serves here
        Unit *chosen = &units[system->subject.unit];
        if (chosen && chosen->family == UNIT_CHARACTER &&
            chosen->record < CHARACTERS) {
            matrix_copy_inline(&unit_matrix,
                               &character_states[chosen->record].body_space);
        }
        matrix_copy_inline(&view->unit_matrix, &unit_matrix);
        matrix_load_at(&unit_matrix, &view->point.x);
        matrix_copy_inline(&view->placed, &matrix_current);
        matrix_transform_point_from_to(&matrix_current, &eye_offset.x,
                                       &view->eye.x);
        matrix_transform_point_from_to(&matrix_current, &target_offset.x,
                                       &view->target.x);
        matrix_current_transform_direction_in_place(&view->ahead.x);
        matrix_invert_rigid();
        matrix_copy_inline(&view->inverse, &matrix_current);
        matrix_pop(1);
    }
    if (!unit->move_class) {
        // @hack type: a cast reads the second row of the matrix as a Vector.
        // vector_set can take the four members one by one
        Vector unit_up;
        vector_copy(&unit_up, (const Vector *)&unit->matrices[0]._21);
        Vector up;
        point_set(&up, 0.0F, 1.0F, 0.0F);
        view->tipped = vector_angle_units(&up, &unit_up) > SUBJECT_TIPPED;
    } else {
        view->tipped = 0;
    }
    view->angles = matrix_forward_angles(&unit->matrices[0]);
    // as a short, the turn goes the shorter way round
    float turn =
        (short)(view->angles_before.y - view->angles.y) * ANGLE_TO_RADIANS;
    view->turned = ABS(turn) > SUBJECT_TURNED ? 1 : 0;
    int action = PAD_CONTROL_NONE;
    if (pad_control.action_last == pad_control.action ||
        pad_control.action_last == PAD_CONTROL_NONE) {
        action = pad_control.action;
    }
    view->control_action = action;
}

// the requests a rig makes of itself: on a new control action, as a blow to the
// player ends a camera script, and as the right stick ends
// CAMERA_MODE_TARGET
void camera_rig_requests_update(CameraRig *rig)
{
    unsigned char subject = camera_system.subject.unit;
    CameraSubjectView *view = &rig->system->view;
    if (view->control_action != view->control_action_before &&
        !(view->control_action_before == PAD_CONTROL_RECENTRE &&
          view->control_action == PAD_CONTROL_NONE) &&
        rig->mode != CAMERA_MODE_SCRIPT &&
        !(rig->request_pending == 1 &&
          rig->request_mode == CAMERA_MODE_SCRIPT)) {
        // accept the pending request first. treating the requested mode as
        // already active skips the previous mode's exit
        if (rig->request_pending == 1) {
            rig->mode_before = rig->request_mode;
            camera_rig_request_apply(rig);
        }
        if (view->control_action_before == PAD_CONTROL_NONE &&
            rig->mode != CAMERA_MODE_FIRST_PERSON) {
            rig->return_mode = rig->mode;
        }
        switch (rig->system->view.control_action) {
        case PAD_CONTROL_RECENTRE:
        case PAD_CONTROL_STICK:
        case PAD_CONTROL_STICK_ALT:
        case PAD_CONTROL_KEEP_ORBIT:
        case PAD_CONTROL_MOVE:
            camera_rig_request(rig->index, 0, CAMERA_MODE_FIRST_PERSON);
            break;
        case PAD_CONTROL_FOE:
            camera_rig_request(rig->index, 0, CAMERA_MODE_FOE);
            break;
        }
    }
    // outside a scene, a script whose subject is the player ends once the
    // player is in MOVE_SUBCLASS_STRUCK
    if (!scene_is_playing() && rig->mode == CAMERA_MODE_SCRIPT && !subject) {
        if (rig->request_pending) {
            return;
        }
        if (units[0].move_subclass == MOVE_SUBCLASS_STRUCK) {
            camera_rig_resume(rig->script_exit_rig);
            camera_subject_reset();
            rig->starting = 1;
            rig->begin_from = CAMERA_BEGIN_POSE;
            if (rig->unwall) {
                vector_copy(&rig->pose.eye, &rig->shown.eye);
            }
        }
    }
    if (!rig->request_pending && rig->mode == CAMERA_MODE_TARGET &&
        player_camera_action_enabled() && camera_pad_is_allowed() &&
        (pads[player_pads[0]].held &
         (PAD_RIGHT_STICK_UP | PAD_RIGHT_STICK_DOWN | PAD_RIGHT_STICK_LEFT |
          PAD_RIGHT_STICK_RIGHT))) {
        camera_rig_request(rig->index, 0, CAMERA_MODE_FOLLOW);
        rig->modes.target.exit_cut = 0;
        rig->modes.target.exit_begin_from = CAMERA_BEGIN_POSE;
    }
}

// take up the request rig holds. one that doesn't resume starts its mode
// afresh, but for CAMERA_MODE_FOLLOW_NO_RETURN, CAMERA_MODE_FOLLOW_3,
// CAMERA_MODE_FOE and CAMERA_MODE_FOLLOW_6
void camera_rig_request_apply(CameraRig *rig)
{
    CameraTarget *target = &rig->modes.target;
    if (!rig->request_pending) {
        return;
    }
    rig->mode = rig->request_mode;
    if (!rig->request_resumed) {
        switch (rig->request_mode) {
        case CAMERA_MODE_FOLLOW:
            if (rig->mode_before == CAMERA_MODE_TARGET) {
                rig->cut = target->exit_cut;
                rig->begin_from = target->exit_begin_from;
                if (rig->begin_from == CAMERA_BEGIN_GOAL) {
                    vector_copy(&rig->goal.target, &target->kept_target);
                    vector_copy(&rig->goal.eye, &target->kept_eye);
                }
            } else if (rig->mode_before == CAMERA_MODE_SCRIPT) {
                switch (rig->modes.script.exit) {
                case CAMERA_SCRIPT_EXIT_POSE:
                    rig->begin_from = CAMERA_BEGIN_POSE;
                    break;
                case CAMERA_SCRIPT_EXIT_GOAL_CUT:
                    rig->begin_from = CAMERA_BEGIN_GOAL;
                    rig->cut = 1;
                    break;
                case CAMERA_SCRIPT_EXIT_GOAL:
                    rig->begin_from = CAMERA_BEGIN_GOAL;
                    break;
                case CAMERA_SCRIPT_EXIT_SUBJECT:
                    rig->begin_from = CAMERA_BEGIN_SUBJECT;
                    break;
                case CAMERA_SCRIPT_EXIT_SUBJECT_CUT:
                    rig->begin_from = CAMERA_BEGIN_SUBJECT;
                    rig->cut = 1;
                    break;
                case CAMERA_SCRIPT_EXIT_AIM_TARGET:
                    rig->begin_from = CAMERA_BEGIN_AIM_TARGET;
                    break;
                case CAMERA_SCRIPT_EXIT_AIM_TARGET_CUT:
                    rig->begin_from = CAMERA_BEGIN_AIM_TARGET;
                    rig->cut = 1;
                    break;
                }
            }
            rig->fallback_mode = CAMERA_MODE_FOLLOW;
            rig->starting = 1;
            break;
        case CAMERA_MODE_TARGET:
            if (rig->request.target_kind == CAMERA_TARGET_ORBIT) {
                target->orbit_distance = rig->request.orbit_distance;
                target->orbit_tilt = rig->request.orbit_tilt;
                target->orbit_turn = rig->request.orbit_turn;
            } else if (rig->request.target_kind == CAMERA_TARGET_PATH ||
                       rig->request.target_kind == CAMERA_TARGET_PATH_POINTS ||
                       rig->request.target_kind == CAMERA_TARGET_PATH_WIDTH ||
                       rig->request.target_kind == CAMERA_TARGET_PATH_CROWD) {
                target->path = rig->request.path;
                target->path_count = rig->request.path_count;
                target->path_loops = rig->request.path_loops;
            } else {
                vector_copy(&target->point, &rig->request.point);
            }
            if (rig->request.target_kind == CAMERA_TARGET_NONE ||
                rig->request.target_kind == CAMERA_TARGET_EYE_TARGET ||
                rig->request.target_kind == CAMERA_TARGET_SUBJECT_SPACE) {
                vector_copy(&target->look_at, &rig->request.look_at);
            } else if (rig->request.target_kind == CAMERA_TARGET_EYE_ORBIT ||
                       rig->request.target_kind == CAMERA_TARGET_ORBIT) {
                vector_copy(&target->look_at, &rig->system->view.target);
            } else if (rig->request.target_kind == CAMERA_TARGET_EYE_WIDTH ||
                       rig->request.target_kind == CAMERA_TARGET_PATH_WIDTH) {
                target->width = rig->request.width;
            }
            target->kind = rig->request.target_kind;
            target->cut = rig->request.cut;
            target->exit_cut = rig->request.exit_cut;
            target->unit = rig->request.unit;
            target->unk_64 = rig->request.unk_64;
            target->exit_begin_from = rig->request.exit_begin_from;
            rig->fallback_mode = CAMERA_MODE_TARGET;
            rig->starting = 1;
            break;
        case CAMERA_MODE_SCRIPT: {
            CameraRequest *request = &rig->request;
            rig->modes.script.program = request->program;
            if (request->flags & CAMERA_REQUEST_LABEL) {
                int index = request->index;
                index = index < 0 ? 0 : index;
                rig->modes.script.pc = rig->modes.script.program->labels[index];
                rig->script_label = index;
            }
            rig->starting = 1;
            break;
        }
        case CAMERA_MODE_START:
            rig->starting = 1;
            break;
        case CAMERA_MODE_FIRST_PERSON:
            rig->starting = 1;
            break;
        case CAMERA_MODE_IDLE:
            rig->starting = 1;
            break;
        }
        if (rig->mode != CAMERA_MODE_FIRST_PERSON &&
            rig->mode_before == CAMERA_MODE_FIRST_PERSON &&
            (rig->modes.first_person_entry == PAD_CONTROL_STICK ||
             rig->modes.first_person_entry == PAD_CONTROL_MOVE)) {
            pad_control_reset();
        }
    }
    rig->mode_steps = 0;
    rig->request_pending = 0;
    rig->request_mode = CAMERA_MODE_START;
    rig->request_resumed = 0;
}

void camera_rig_pose_approach(CameraRig *rig)
{
    if (!rig->approaching) {
        return;
    }
    Vector *eye = &rig->pose.eye;
    Vector *target = &rig->pose.target;
    CameraPoseOrbit *orbit = &rig->pose.orbit;
    Vector *eye_to = &rig->goal.eye;
    Vector *target_to = &rig->goal.target;
    radians_wrap(&rig->pose.roll);
    radians_wrap(&rig->goal.roll);
    if (rig->cut) {
        switch (rig->pose_solve) {
        case CAMERA_POSE_EYE_FROM_ORBIT:
            vector_copy(target, target_to);
            orbit->tilt = rig->goal.orbit.tilt;
            orbit->turn = rig->goal.orbit.turn;
            orbit->unk_08 = rig->goal.orbit.unk_08;
            orbit->distance = rig->goal.orbit.distance;
            break;
        case CAMERA_POSE_ORBIT_FROM_POINTS:
            vector_copy(eye, eye_to);
            vector_copy(target, target_to);
            break;
        case CAMERA_POSE_TARGET_FROM_ORBIT:
            vector_copy(eye, eye_to);
            orbit->tilt = rig->goal.orbit.tilt;
            orbit->turn = rig->goal.orbit.turn;
            orbit->unk_08 = rig->goal.orbit.unk_08;
            orbit->distance = rig->goal.orbit.distance;
            break;
        }
        floats2_copy(&rig->pose.fov, &rig->goal.fov);
        return;
    }
    switch (rig->pose_solve) {
    case CAMERA_POSE_EYE_FROM_ORBIT:
        float_approach(&target->x, target_to->x, rig->slack.target.x,
                       rig->divisor.target.x, rig->limit.target.x);
        float_approach(&target->y, target_to->y, rig->slack.target.y,
                       rig->divisor.target.y, rig->limit.target.y);
        float_approach(&target->z, target_to->z, rig->slack.target.z,
                       rig->divisor.target.z, rig->limit.target.z);
        angle_approach(&orbit->tilt, rig->goal.tilt, rig->slack.tilt,
                       rig->divisor.tilt, rig->limit.tilt);
        angle_approach(&orbit->turn, rig->goal.turn, rig->slack.turn,
                       rig->divisor.turn, rig->limit.turn);
        float_approach(&orbit->distance, rig->goal.distance,
                       rig->slack.distance, rig->divisor.distance,
                       rig->limit.distance);
        break;
    case CAMERA_POSE_ORBIT_FROM_POINTS:
        float_approach(&eye->x, eye_to->x, rig->slack.eye.x, rig->divisor.eye.x,
                       rig->limit.eye.x);
        float_approach(&eye->y, eye_to->y, rig->slack.eye.y, rig->divisor.eye.y,
                       rig->limit.eye.y);
        float_approach(&eye->z, eye_to->z, rig->slack.eye.z, rig->divisor.eye.z,
                       rig->limit.eye.z);
        float_approach(&target->x, target_to->x, rig->slack.target.x,
                       rig->divisor.target.x, rig->limit.target.x);
        float_approach(&target->y, target_to->y, rig->slack.target.y,
                       rig->divisor.target.y, rig->limit.target.y);
        float_approach(&target->z, target_to->z, rig->slack.target.z,
                       rig->divisor.target.z, rig->limit.target.z);
        break;
    case CAMERA_POSE_TARGET_FROM_ORBIT:
        float_approach(&eye->x, eye_to->x, rig->slack.eye.x, rig->divisor.eye.x,
                       rig->limit.eye.x);
        float_approach(&eye->y, eye_to->y, rig->slack.eye.y, rig->divisor.eye.y,
                       rig->limit.eye.y);
        float_approach(&eye->z, eye_to->z, rig->slack.eye.z, rig->divisor.eye.z,
                       rig->limit.eye.z);
        angle_approach(&orbit->tilt, rig->goal.tilt, rig->slack.tilt,
                       rig->divisor.tilt, rig->limit.tilt);
        angle_approach(&orbit->turn, rig->goal.turn, rig->slack.turn,
                       rig->divisor.turn, rig->limit.turn);
        float_approach(&orbit->distance, rig->goal.distance,
                       rig->slack.distance, rig->divisor.distance,
                       rig->limit.distance);
        break;
    }
    float_approach(&rig->pose.fov, rig->goal.fov, rig->slack.fov,
                   rig->divisor.fov, rig->limit.fov);
    float_approach(&rig->pose.roll, rig->goal.roll, rig->slack.roll,
                   rig->divisor.roll, rig->limit.roll);
}

#define UNWALL_ROUNDS 2
#define UNWALL_REACH_LEAST 0.01F

// probe along the view line, starting at the subject's projection if it lies
// between the target and eye. stop the test sphere short of any obstruction.
// only move the displayed eye when that sphere touches the stage
void camera_rig_shown_unwall(CameraRig *rig)
{
    CameraPose *shown = &rig->shown;
    CameraSubjectView *view = &rig->system->view;
    if (!rig->unwall) {
        return;
    }
    Vector target;
    vector_copy(&target, &shown->target);
    Vector eye;
    vector_copy(&eye, &shown->eye);
    Vector toward;
    vector_subtract(&toward, &eye, &target);
    Vector nearest;
    vector_distance_to_line(&nearest, &target, &eye, &view->point);
    Vector off;
    vector_subtract(&off, &nearest, &target);
    if (vector_dot_inline(&toward, &off) >= 0.0F) {
        float toward_squared = vector_dot_inline(&toward, &toward);
        float off_squared = vector_dot_inline(&off, &off);
        if (sqrt(toward_squared) > sqrt(off_squared)) {
            vector_add(&target, &off, &target);
        }
    }
    Vector contact;
    unsigned char hit =
        probe_segment_sight(&target.x, &eye.x, &contact, 0, 0, 0);
    if (hit) {
        Vector back;
        vector_subtract(&back, &contact, &target);
        vector_scale(&back, &back, FOLLOW_STOP_SHORT);
        vector_subtract(&eye, &contact, &back);
    }
    Vector centre;
    vector_copy3(&centre, &eye);
    centre.w = FOLLOW_CLEARANCE;
    Vector total;
    // @bug logic: beyond 30 units the 1% setback exceeds the sphere radius.
    // the sphere can miss the wall that stopped the probe, leaving the
    // displayed eye on the far side
    if (!sphere_push_out_rounds(&centre.x, &total, UNWALL_ROUNDS)) {
        return;
    }
    float reach = vector_offset_along(&target, &eye, &total);
    float pushed =
        hit ? FOLLOW_CLEARANCE : sqrt(vector_dot_inline(&total, &total));
    if (reach >= UNWALL_REACH_LEAST && reach > pushed) {
        Vector step;
        // @bug logic: reach uses the shortened probe segment, but toward still
        // spans the full view line. scaling it by pushed / reach moves the eye
        // too far
        vector_scale(&step, &toward, pushed / reach);
        vector_subtract(&shown->eye, &eye, &step);
    }
}

void camera_rig_shown_set(CameraRig *rig)
{
    CameraPose *from = &rig->pose;
    CameraPose *to = &rig->shown;
    vector_copy(&to->target, &from->target);
    vector_copy(&to->eye, &from->eye);
    to->tilt = from->tilt;
    to->turn = from->turn;
    to->distance = from->distance;
    to->roll = from->roll;
    to->fov = from->fov;
}

void camera_view_update(void)
{
    matrix_push_base();
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(ANGLE_TURN - camera.angle_x);
    matrix_copy_rotation(camera_matrices.rotation.m, matrix_current.m);
    matrix_pop(1);
    matrix_look_at(&camera_matrices.view, &camera.position, &camera.target,
                   camera.roll);
    view_set_cached(&camera_matrices.view);
    camera_projection_update();
}

void camera_rig_change_update(CameraRig *rig)
{
    CameraPose *pose = &rig->pose;
    CameraPose *before = &rig->pose_before;
    CameraPose *change = &rig->change;
    vector_subtract(&change->eye, &pose->eye, &before->eye);
    vector_subtract(&change->target, &pose->target, &before->target);
    change->tilt = pose->tilt - before->tilt;
    change->turn = pose->turn - before->turn;
    change->distance = pose->distance - before->distance;
    change->roll = pose->roll - before->roll;
    change->fov = pose->fov - before->fov;
}

// each band contains nine shake curves. bands alternate vertical and
// horizontal motion. the fifth and later bands loop
#define SHAKE_BAND 9
#define SHAKE_REPEATING (4 * SHAKE_BAND + 1)

// advance the current shake curve before checking for a new request
void camera_rig_shake_step(CameraRig *rig)
{
    if (rig->shake_word) {
        rig->shake_word++;
    }
    char asked = rig->shake_asked;
    // @bug logic: a request matching shake_playing stays pending. when
    // a nonlooping shake ends it clears the origin flag, so the pending
    // shake starts without an origin. looping IDs are remapped on start.
    // asking for 37 again restarts it because shake_playing holds 19
    if (asked != CAMERA_SHAKE_NONE && asked != rig->shake_playing) {
        if (asked) {
            int sideways = 1;
            if (asked >= SHAKE_REPEATING) {
                rig->shake_repeats = 1;
                rig->shake_asked = asked - 2 * SHAKE_BAND;
            } else {
                rig->shake_repeats = 0;
            }
            asked = rig->shake_asked;
            if (!((asked >= SHAKE_BAND + 1 && asked <= 2 * SHAKE_BAND) ||
                  (asked >= 3 * SHAKE_BAND + 1 && asked <= 4 * SHAKE_BAND))) {
                sideways = 0;
            }
            rig->shake_playing = asked;
            rig->shake_asked = CAMERA_SHAKE_NONE;
            rig->shake_sideways = sideways;
            int curve;
            if (asked <= SHAKE_BAND) {
                curve = asked;
            } else if (asked <= 2 * SHAKE_BAND) {
                curve = asked - SHAKE_BAND;
            } else if (asked <= 3 * SHAKE_BAND) {
                curve = asked - SHAKE_BAND;
            } else if (asked <= 4 * SHAKE_BAND) {
                curve = asked - 2 * SHAKE_BAND;
            } else {
                curve = 0;
            }
            rig->shake_curve = curve;
            rig->shake_word = camera_shake_curves[curve];
            if (!(camera_shake_curve_count > curve && curve >= 0)) {
                camera_rig_shake_stop(rig);
            }
        } else {
            camera_rig_shake_stop(rig);
        }
    }
    if (rig->shake_playing >= CAMERA_SHAKES || rig->shake_playing < 0) {
        camera_rig_shake_stop(rig);
    }
    if (rig->shake_word && *rig->shake_word == SHAKE_CURVE_END) {
        if (rig->shake_repeats) {
            rig->shake_word = camera_shake_curves[rig->shake_curve];
            return;
        }
        rig->shake_word = 0;
        rig->shake_sideways = 0;
        rig->shake_playing = 0;
        rig->shake_repeats = 0;
        rig->shake_curve = 0;
        rig->shake_origin[3] = 0.0F;
    }
}

// the waves whose cycles end in one step share a draw
void camera_rig_waves_step(CameraRig *rig)
{
    // @hack redundant: the 0.5, which nothing reads
    float factor = 0.5F;
    int chosen = 0;
    char *used =
        (char *)rig + offsetof(CameraRig, waves) + offsetof(CameraWave, used);
    for (int i = 0; i < CAMERA_WAVES; i++) {
        CameraWave *wave = (CameraWave *)(used - offsetof(CameraWave, used));
        if (!*used) {
            used += sizeof(CameraWave);
            continue;
        }
        if (++wave->steps_run > wave->steps) {
            *used = 0;
            used += sizeof(CameraWave);
            continue;
        }
        float step = 1.0F / (float)wave->period;
        step *= TURN_DEGREES;
        wave->phase += angle_from_degrees_unwrapped(step);
        if (wave->phase >= ANGLE_TURN) {
            wave->jitter_from = wave->jitter_to;
            wave->jitter = wave->jitter > 1.0F ? 1.0F : wave->jitter;
            wave->jitter = wave->jitter < 0.0F ? 0.0F : wave->jitter;
            if (0.0F == wave->jitter) {
                wave->jitter_to = 1.0F;
            } else {
                if (!chosen) {
                    factor = random_fraction();
                    chosen = 1;
                }
                wave->jitter_to = 1.0F - wave->jitter + wave->jitter * factor;
            }
            wave->phase &= ANGLE_TURN - 1;
        }
        used += sizeof(CameraWave);
    }
}

void camera_rig_shake_apply(CameraRig *rig)
{
    Vector move = {0.0F, 0.0F, 0.0F, 1.0F};
    float size = rig->shake_move ? *rig->shake_move : 0.0F;
    if (rig->shake_on && 0.0F != size) {
        if (!rig->shake_sideways) {
            move.y = size;
        } else {
            // a move across is twice as far
            float radians = angle_radians(rig->shown.turn);
            move.x = cos(radians) * size * 2.0F;
            move.z = sin(radians) * size * -2.0F;
        }
        if (0.0F != rig->shake_origin[3]) {
            Vector apart;
            apart.x = rig->shake_origin[0];
            apart.y = rig->shake_origin[1];
            apart.z = rig->shake_origin[2];
            apart.x -= rig->shown.eye.x;
            apart.y -= rig->shown.eye.y;
            apart.z -= rig->shown.eye.z;
            float length = sqrt(vector_dot_inline(&apart, &apart));
            if (length > ORIGIN_FAR) {
                vector_scale(&move, &move, ORIGIN_FAR / length);
            }
        }
    }
    float delta = move.x;
    float value = rig->shown.eye.x;
    rig->shown.eye.x = value + delta;
    rig->shown.target.x += move.x;
    rig->shown.eye.y += move.y;
    rig->shown.target.y += move.y;
    rig->shown.eye.z += move.z;
    rig->shown.target.z += move.z;
}

void camera_rig_waves_apply(CameraRig *rig)
{
    CameraPose *shown = &rig->shown;
    for (int i = 0; i < CAMERA_WAVES; i++) {
        CameraWave *wave = &rig->waves[i];
        if (!wave->used) {
            continue;
        }
        float phase = (float)wave->phase;
        float fraction = phase * (1.0F / ANGLE_TURN);
        float steps = (float)wave->steps;
        float ratio = (float)wave->steps_run / steps;
        float value =
            sin(phase * ANGLE_TO_RADIANS) *
            ((wave->scale_to - wave->scale_from) * ratio + wave->scale_from) *
            wave->amplitude;
        if (fraction > 1.0F) {
            fraction = 1.0F;
        } else if (fraction < 0.0F) {
            fraction = 0.0F;
        }
        value *= (wave->jitter_to - wave->jitter_from) * fraction +
                 wave->jitter_from;
        float factor = 1.0F;
        if (0.0F != wave->origin.w) {
            Vector apart;
            apart.x = wave->origin.x;
            apart.y = wave->origin.y;
            apart.z = wave->origin.z;
            apart.x -= shown->eye.x;
            apart.y -= shown->eye.y;
            apart.z -= shown->eye.z;
            float length = sqrt(vector_dot_inline(&apart, &apart));
            if (length > ORIGIN_FAR) {
                factor = ORIGIN_FAR / length;
            }
        }
        value *= factor;
        // @hack redundant: the test for roll and field of view, and the else
        // after it. the first two tests leave only those two waves
        float *member;
        if (i == CAMERA_WAVE_TARGET_UP || i == CAMERA_WAVE_TARGET_ACROSS) {
            member = shown->target_floats;
        } else if (i == CAMERA_WAVE_EYE_UP || i == CAMERA_WAVE_EYE_ACROSS) {
            member = shown->eye_floats;
        } else if (i == CAMERA_WAVE_ROLL || i == CAMERA_WAVE_FOV) {
            member = i == CAMERA_WAVE_ROLL ? &shown->roll : &shown->fov;
            *member += value * ANGLE_TO_RADIANS;
            continue;
        } else {
            continue;
        }
        if (i == CAMERA_WAVE_TARGET_UP || i == CAMERA_WAVE_EYE_UP) {
            member[1] += value;
        } else {
            member[0] += cos(angle_radians(shown->turn)) * value;
            member[2] -= sin(angle_radians(shown->turn)) * value;
        }
    }
}

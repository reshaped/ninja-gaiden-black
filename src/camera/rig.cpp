#include <string.h>
#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/subject.h"
#include "camera/view.h"
#include "game/world.h"
#include "math/random.h"
#include "math/vector.h"
#include "unit/part.h"
#include "unit/unit.h"

int camera_rig_request(int index, const CameraRequest *request,
                       unsigned char mode)
{
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    CameraSystem *system = &camera_system;
    CameraRig *rig = &system->rigs[index];
    rig->request_pending = 1;
    rig->request_mode = mode;
    if (0 == request) {
        memset(&rig->request, 0, sizeof(rig->request));
    } else {
        rig->request = *request;
    }
    // @hack link: writing rig->request_resumed rather than indexing
    // camera_system.rigs changes the code of camera_rig_script_step,
    // camera_rig_first_person and action_camera_follow
    camera_system.rigs[index].request_resumed = 0;
    if (CAMERA_MODE_SCRIPT != mode) {
        system->subject.changed = 0;
        system->subject.unit = 0;
        system->subject.replaced_unit = 0;
        system->subject.replaced_part = system->subject.part =
            unit_focus_part(0);
    }
    return 1;
}

int camera_rig_resume(int index)
{
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    CameraRig *rig = &camera_system.rigs[index];
    camera_rig_request(index, 0, rig->return_mode);
    rig->request_resumed = 1;
    return 1;
}

int camera_rig_view_take(int index)
{
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    CameraRig *rig = &camera_system.rigs[index];
    CameraPose *shown = &rig->shown;
    camera_rig_mode = rig->mode;
    Camera *to = &camera;
    vector_copy(&to->position, &shown->eye);
    vector_copy(&to->target, &shown->target);
    to->angle_x = shown->tilt;
    to->angle_y = shown->turn;
    to->distance = shown->distance;
    to->roll = shown->roll;
    to->view_angle = shown->fov;
    return 1;
}

int camera_rig_is_looking(int index)
{
    int looking = 0;
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    CameraRig *rig = &camera_system.rigs[index];
    if (rig->mode == CAMERA_MODE_FIRST_PERSON &&
        rig->modes.first_person_phase == FIRST_PERSON_LOOK) {
        looking = 1;
    }
    return looking;
}

int camera_subject_set(Unit *unit, unsigned char part)
{
    CameraSubject *subject = &camera_system.subject;
    unsigned char index = unit - units;
    if (unit->family == UNIT_NO_FAMILY) {
        return 0;
    }
    if (index != subject->unit) {
        subject->replaced_unit = subject->unit;
        subject->replaced_part = subject->part;
    }
    subject->changed = 1;
    subject->unit = index;
    if (part == CAMERA_SUBJECT_FOCUS_PART) {
        subject->part = unit_focus_part(index);
    } else {
        subject->part = part;
    }
    return 1;
}

int camera_subject_reset(void)
{
    CameraSubject *subject = &camera_system.subject;
    if (units[subject->replaced_unit].family == UNIT_NO_FAMILY) {
        return 0;
    }
    if (!subject->changed) {
        return 0;
    }
    subject->changed = 0;
    subject->unit = 0;
    subject->replaced_unit = 0;
    subject->replaced_part = subject->part = unit_focus_part(0);
    return 1;
}

int camera_rig_shake(int index, int shake)
{
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    if (shake >= CAMERA_SHAKES) {
        shake %= CAMERA_SHAKES;
    }
    CameraRig *rig = &camera_system.rigs[index];
    rig->shake_asked = shake;
    rig->shake_origin[3] = 0.0F;
    return 1;
}

int camera_rig_shake_at(int index, int shake, const float *origin)
{
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    if (shake >= CAMERA_SHAKES) {
        shake %= CAMERA_SHAKES;
    }
    camera_system.rigs[index].shake_asked = shake;
    if (!origin) {
        camera_system.rigs[index].shake_origin[3] = 0.0F;
    } else {
        camera_system.rigs[index].shake_origin[0] = origin[0];
        camera_system.rigs[index].shake_origin[1] = origin[1];
        camera_system.rigs[index].shake_origin[2] = origin[2];
        camera_system.rigs[index].shake_origin[3] = 1.0F;
    }
    return 1;
}

int camera_rig_waves_set(int index, const CameraWaveSettings *settings)
{
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    CameraRig *rig = &camera_system.rigs[index];
    if (settings) {
        // the waves the call sets share one draw
        float factor = 0.5F;
        int chosen = 0;
        for (int i = 0; i < CAMERA_WAVES; i++) {
            if (settings->mask & (1 << i)) {
                CameraWave *wave = &rig->waves[i];
                wave->origin.w = settings->origin.w;
                if (0.0F != settings->origin.w) {
                    wave->origin.x = settings->origin.x;
                    wave->origin.y = settings->origin.y;
                    wave->origin.z = settings->origin.z;
                }
                wave->period = settings->period;
                wave->steps = settings->steps;
                wave->amplitude = settings->amplitude;
                wave->scale_from = settings->scale_from;
                wave->scale_to = settings->scale_to;
                wave->steps_run = 0;
                wave->jitter = settings->jitter;
                if (!chosen) {
                    if (0.0F != wave->jitter) {
                        factor = random_fraction();
                    } else {
                        // @hack redundant: factor already holds 0.5
                        factor = 0.5F;
                    }
                    chosen = 1;
                }
                wave->jitter_to = 1.0F - wave->jitter + wave->jitter * factor;
                if (!wave->used) {
                    wave->phase = 0;
                    wave->jitter_from = wave->jitter_to;
                } else {
                    wave->jitter_from = 1.0F;
                }
                wave->used = 1;
            }
        }
    } else {
        for (int i = 0; i < CAMERA_WAVES; i++) {
            rig->waves[i].used = 0;
        }
    }
    return 1;
}

int camera_rig_run_request_script(int index, Unit *unit, unsigned short script)
{
    unsigned short unit_index = unit - units;
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    CameraRig *rig = &camera_system.rigs[index];
    if (unit_index == 0 && rig->mode == CAMERA_MODE_SCRIPT) {
        return 0;
    }
    camera_request_script_run(unit, rig, script);
    return 1;
}

int camera_rig_target_slack_reset(int index)
{
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    CameraRig *rig = &camera_system.rigs[index];
    rig->modes.target.target_slack = CAMERA_TARGET_SLACK_RESET;
    rig->modes.target.eye_slack = CAMERA_EYE_SLACK_RESET;
    return 1;
}

int camera_rig_target_slack_set(int index, float target, float eye)
{
    if (!camera_rig_is_used(index)) {
        return 0;
    }
    CameraRig *rig = &camera_system.rigs[index];
    rig->modes.target.target_slack = target;
    rig->modes.target.eye_slack = eye;
    return 1;
}

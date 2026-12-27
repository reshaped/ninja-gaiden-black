#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/subject.h"
#include "math/vector.h"
#include "system/task.h"

void camera_rig_start(CameraRig *rig);

void camera_system_task(void)
{
    camera_system_reset(&camera_system);
    camera_request_script.start = 0;
    camera_request_script.unit = 0;
    camera_request_script.label = REQUEST_SCRIPT_NO_LABEL;
    for (;;) {
        task_leave(1);
        camera_rigs_step();
    }
}

void camera_rig_mode_step(CameraRig *rig)
{
    switch (rig->mode) {
    case CAMERA_MODE_START:
        camera_rig_start(rig);
        break;
    case CAMERA_MODE_FIRST_PERSON:
        camera_rig_first_person(rig);
        break;
    case CAMERA_MODE_FOE:
        camera_rig_foe(rig);
        break;
    case CAMERA_MODE_FOLLOW:
    case CAMERA_MODE_FOLLOW_NO_RETURN:
    case CAMERA_MODE_FOLLOW_3:
    case CAMERA_MODE_FOLLOW_6:
        camera_rig_follow(rig);
        break;
    case CAMERA_MODE_TARGET:
        camera_rig_target(rig);
        break;
    case CAMERA_MODE_SCRIPT:
        camera_rig_script_step(rig);
        break;
    case CAMERA_MODE_IDLE:
        break;
    default:
        camera_rig_request(rig->index, 0, CAMERA_MODE_START);
        break;
    }
    camera_pose_solve(&rig->goal, rig->goal_solve);
    rig->mode_steps++;
}

void camera_rig_start(CameraRig *rig)
{
    CameraSubjectView *view = &rig->system->view;
    CameraPose *goal = &rig->goal;
    if (rig->starting) {
        rig->starting = 0;
        camera_rig_rates_reset(rig);
        rig->cut = 1;
        rig->approaching = 1;
        // @hack redundant: the solves camera_rig_rates_reset has just set
        rig->goal_solve = CAMERA_POSE_ORBIT_FROM_POINTS;
        rig->pose_solve = CAMERA_POSE_EYE_FROM_ORBIT;
        vector_copy(&goal->target, &view->target);
        vector_copy(&goal->eye, &view->eye);
    }
    camera_rig_request(rig->index, 0, CAMERA_MODE_FOLLOW);
}

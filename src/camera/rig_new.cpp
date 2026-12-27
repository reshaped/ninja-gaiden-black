#include "camera/rig.h"

// @hack link: this file builds with /Ob1, overriding the directory options, so
// camera_system_reset calls camera_rig_new out of line, as the game does
int camera_rig_new(void)
{
    CameraRig *rigs = camera_system.rigs;
    int index = CAMERA_RIG_NONE;
    for (int i = 0; i < CAMERA_RIGS; i++) {
        if (!rigs[i].used) {
            camera_rig_reset(&rigs[i]);
            rigs[i].used = 1;
            index = i;
            break;
        }
    }
    return index;
}

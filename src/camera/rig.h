// each rig eases its pose toward a goal set by its mode. the renderer sees the
// current rig's pose after shake and waves
#ifndef CAMERA_RIG_H
#define CAMERA_RIG_H

#include "camera/mode.h"
#include "camera/pose.h"
#include "camera/request.h"
#include "camera/subject.h"
#include "math/vector.h"

struct CameraSystem;

#define CAMERA_RIGS 2
#define CAMERA_RIG_NONE (-1)

// unknown modes request CAMERA_MODE_START
enum CameraMode {
    // snap to the subject view, then request CAMERA_MODE_FOLLOW
    CAMERA_MODE_START,
    CAMERA_MODE_FOLLOW,
    CAMERA_MODE_FOLLOW_NO_RETURN, // skipped when saving return_mode at step end
    CAMERA_MODE_FOLLOW_3,
    // FirstPersonPhase selects stick control from the subject's eyes or a
    // smooth return to the subject view
    CAMERA_MODE_FIRST_PERSON,
    // orbit a point between the subject and the foe selected by pad_control. a
    // bug ends the mode after one step
    CAMERA_MODE_FOE,
    CAMERA_MODE_FOLLOW_6,
    CAMERA_MODE_TARGET, // use the requested target_kind
    CAMERA_MODE_SCRIPT, // run a camera script
    CAMERA_MODE_IDLE // hold the goal
};

// starting pose for follow mode
enum CameraBegin {
    CAMERA_BEGIN_SUBJECT, // at the subject view
    CAMERA_BEGIN_GOAL, // at the goal as it stands
    CAMERA_BEGIN_POSE, // at the rig's pose
    CAMERA_BEGIN_AIM_TARGET // at the subject view, turned to the aim target
};

// horizontal shakes use twice the amplitude of vertical shakes
//
//   1 to 9     curves 1 to 9, up
//   10 to 18   curves 1 to 9, across
//   19 to 27   curves 10 to 18, up
//   28 to 36   curves 10 to 18, across
//   37 to 54   same as 19 to 36, looping
#define CAMERA_SHAKES 55 // includes CAMERA_SHAKE_STOP
#define CAMERA_SHAKE_STOP 0
#define CAMERA_SHAKE_NONE 55 // no pending request

// across runs horizontally, perpendicular to the view direction
enum CameraWaveIndex {
    CAMERA_WAVE_TARGET_UP,
    CAMERA_WAVE_TARGET_ACROSS,
    CAMERA_WAVE_EYE_UP,
    CAMERA_WAVE_EYE_ACROSS,
    CAMERA_WAVE_ROLL,
    CAMERA_WAVE_FOV,
    CAMERA_WAVES
};

// shake and wave origins use world coordinates. w = 0 disables distance
// falloff. past 9 units from the eye, scale displacement by 9 / distance

// one sine wave per CameraWaveIndex bit in mask
struct CameraWaveSettings {
    Vector origin;
    int mask;
    int period; // steps per cycle
    int steps; // duration in steps
    // in world units, or in 16-bit turns for the roll and the field of view
    float amplitude;
    // interpolate the amplitude scale between these values over the wave
    float scale_from;
    float scale_to;
    // scale each cycle by a random factor between 1 - jitter and 1
    float jitter;
};

struct CameraWave {
    Vector origin;
    int period;
    int steps;
    float amplitude;
    float scale_from;
    float scale_to;
    float jitter;
    // amplitude scales at the start and end of this cycle
    float jitter_from;
    float jitter_to;
    int phase; // fraction of a cycle in 16-bit turns
    int steps_run;
    char used;
    char pad_39[7];
};

struct CameraRig {
    CameraPose pose; // eases toward goal
    CameraPose goal; // set by the current mode
    CameraPose shown; // final pose after shake and waves
    // float_approach parameters
    CameraPose slack;
    CameraPose limit;
    CameraPose change; // pose minus pose_before, unused
    CameraPose divisor;
    float shake_origin[4]; // world position and w
    // current sample or null. each curve stores one displacement per step and
    // ends with 0xffff
    union {
        int *shake_word;
        float *shake_move;
    };
    unsigned char shake_on; // always 1
    unsigned char shake_sideways; // 1 to move across, 0 to move up
    char shake_playing; // 0 for none
    char shake_asked; // pending shake or CAMERA_SHAKE_NONE
    unsigned char shake_repeats; // loop the curve
    char shake_curve; // active curve number
    char pad_1da[6];
    CameraWave waves[CAMERA_WAVES];
    union {
        CameraModeState modes;
        // @hack type: direct aliases for fields in modes
        struct {
            char pad_360[0xa6];
            unsigned char look_met_before;
            unsigned char eye_distance_change;
            unsigned char aim_characters;
            unsigned char aim_target_found;
            unsigned char eye_held;
            unsigned char eye_hold_off;
            unsigned char swung;
            unsigned char stick_steering;
        };
    };
    CameraRequest request; // most recent request
    char request_pending; // set until the rig accepts it
    unsigned char request_mode; // a CameraMode
    char request_resumed; // set by camera_rig_resume
    char pad_843[0xd];
    CameraPose pose_before; // state at the end of the previous step
    CameraPose goal_before;
    unsigned char mode_before;
    char unk_8d1[0xf];
    CameraSystem *system;
    // rig to resume at script end, always 0
    int script_exit_rig;
    unsigned int mode_steps; // since the last accepted request
    UnitKey followed; // the unit a camera script follows
    char used;
    unsigned char index;
    unsigned char mode; // a CameraMode
    // most recent follow or target mode, restored on script interruption
    unsigned char fallback_mode;
    // the mode camera_rig_resume restores. step end saves the mode just left,
    // except CAMERA_MODE_FOLLOW_NO_RETURN, CAMERA_MODE_FIRST_PERSON and
    // CAMERA_MODE_FOE. a control action after a step with none saves any mode
    // but CAMERA_MODE_FIRST_PERSON and CAMERA_MODE_SCRIPT
    unsigned char return_mode;
    unsigned char held; // skip mode updates, never set
    unsigned char starting; // restart mode on next step
    unsigned char cut; // snap to goal
    unsigned char begin_from; // a CameraBegin
    unsigned char approaching; // 1 while the pose eases toward the goal
    unsigned char unk_8fa; // set to 0 or 1. nothing reads it
    // ease roll, fov and the input fields for the pose solver. each
    // CameraPoseSolve computes the remaining fields
    unsigned char goal_solve;
    unsigned char pose_solve;
    // @hack type: expose three adjacent fields as an array for
    // CAMERA_SCRIPT_COMMAND_SET_BYTE
    union {
        unsigned char script_bytes[3];
        struct {
            // keep the eye clear of surfaces. can miss surfaces more than 30
            // units from the target
            unsigned char unwall;
            unsigned char unk_8fe; // nothing reads it
            unsigned char unk_8ff; // nothing reads it
        };
    };
    // script runs per step, always 1
    unsigned char script_passes;
    char pad_901[3];
    int script_label; // last script start, unused
    char pad_908[8];
};

struct CameraSystem {
    CameraRig rigs[CAMERA_RIGS];
    CameraSubjectView view;
    int current; // active rig or CAMERA_RIG_NONE
    char paused; // set while paused
    CameraSubject subject;
    char pad_136b[5];
};

extern CameraSystem camera_system;

inline bool camera_rig_is_used(int index)
{
    return index >= 0 && index < CAMERA_RIGS && camera_system.rigs[index].used;
}

// reset both rigs and start rig 0 on unit 0 in CAMERA_MODE_START. system must
// be camera_system
void camera_system_reset(CameraSystem *system);
// reset and free the rig. an active shake can still play to completion
void camera_rig_reset(CameraRig *rig);
// restore initial rates and solvers. clear cut, approaching and script_bytes
void camera_rig_rates_reset(CameraRig *rig);
// reset and claim the first free rig. return its index or CAMERA_RIG_NONE
int camera_rig_new(void);

// update the subject view and both live rigs, then build camera matrices from
// the current rig. paused rigs still accept requests but freeze the pose, shake
// and waves
void camera_rigs_step(void);
// keep updating rigs while paused
void camera_rigs_step_paused(void);

// apply the rig's final pose and mode. return 0 without changes for an unused
// rig, 1 on success
int camera_rig_view_take(int index);

// true for a live rig in first person
int camera_rig_is_looking(int index);
// @hack link: __forceinline keeps this inline in object_drive_orbit_kotei
__forceinline int camera_rig_is_looking_inline(int index)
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

// the next three return 1 on success or 0 for an unused rig

// request a shake for the next step. numbers wrap at CAMERA_SHAKES. requesting
// an active shake again restarts it immediately if it loops. otherwise it
// restarts without an origin when the current shake ends
int camera_rig_shake(int index, int shake);
// optional origin in world coordinates (three floats)
int camera_rig_shake_at(int index, int shake, const float *origin);
// start waves selected by settings->mask. active waves keep their phase.
// passing null stops all six
int camera_rig_waves_set(int index, const CameraWaveSettings *settings);

#endif

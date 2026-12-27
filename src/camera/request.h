// camera_rig_request queues a mode change for the next step
#ifndef CAMERA_REQUEST_H
#define CAMERA_REQUEST_H

#include "math/vector.h"

struct CameraScriptProgram;

// map-space pairs of subject and eye positions. the eye interpolates between
// neighbouring points. on a two-point open path, subjects nearer the first
// point still get the midpoint
struct CameraPathPoint {
    Vector point; // subject
    Vector eye; // corresponding camera position
};

// target modes default to the subject's position and a 50-degree field of
// view. point and look_at use world coordinates unless specified otherwise.
// all modes read cut, exit_cut and exit_begin_from
enum CameraTargetKind {
    // freeze the goal and stop easing
    CAMERA_TARGET_NONE,
    CAMERA_TARGET_EYE, // the eye at point
    // the eye at point and the target at look_at, with no easing
    CAMERA_TARGET_EYE_TARGET,
    // keep the initial offset from the subject view's target
    CAMERA_TARGET_EYE_ORBIT,
    // tan(width / distance) sets the field of view in radians. near the
    // subject this can turn negative or exceed half a turn
    CAMERA_TARGET_EYE_WIDTH,
    // the eye at orbit_tilt, orbit_turn and orbit_distance from the subject
    CAMERA_TARGET_ORBIT,
    CAMERA_TARGET_PATH, // the eye along path, of path_count points
    CAMERA_TARGET_PATH_POINTS, // the eye along path, the target on it
    // the eye along path, and CAMERA_TARGET_EYE_WIDTH's field of view
    CAMERA_TARGET_PATH_WIDTH,
    // CAMERA_TARGET_EYE_TARGET, in the subject's space
    CAMERA_TARGET_SUBJECT_SPACE,
    CAMERA_TARGET_UNIT_SPACE, // the eye at point, in unit's space
    // aim halfway between the subject and the centre of nearby foes
    CAMERA_TARGET_CROWD,
    // the eye along path, and CAMERA_TARGET_CROWD's target
    CAMERA_TARGET_PATH_CROWD
};

// start at the requested label. otherwise resume where the last script stopped
#define CAMERA_REQUEST_LABEL 0x2

// use the subject in place of a unit index
#define CAMERA_REQUEST_SUBJECT 0x40

// script mode reads flags, index and program. target mode uses the remaining
// fields. the rig copies the request but borrows the program and path
struct CameraRequest {
    short unk_00;
    short unk_02; // 1 with CAMERA_MODE_SCRIPT. nothing reads it
    int flags;
    // @hack type: pad_08 is two ints, not char pad_08[8], because a char array
    // that long puts a stack check in camera_areas_run
    int pad_08[2];
    int index; // label index, clamped to zero
    CameraScriptProgram *program;
    int unk_18[6];
    Vector point;
    Vector look_at;
    float width;
    float orbit_distance;
    int orbit_tilt;
    int orbit_turn;
    unsigned char target_kind; // a CameraTargetKind
    unsigned char cut; // cut to the goal immediately
    unsigned char exit_cut; // cut on return to follow mode
    // CAMERA_REQUEST_SUBJECT and empty unit slots fall back to the subject
    unsigned char unit;
    unsigned char unk_64; // nothing sets it
    // starting pose for the next follow, a CameraBegin
    unsigned char exit_begin_from;
    // @hack type: pad_66 declares two padding bytes as a short rather than
    // char pad_66[2]
    short pad_66;
    CameraPathPoint *path;
    unsigned short path_count;
    // 1 for a path whose last point leads back to its first
    unsigned short path_loops;
};

// replace a pending request. modes other than CAMERA_MODE_SCRIPT restore
// unit 0 as the subject. both calls return 0 for an inactive rig

// copy the request or clear it for a null pointer
int camera_rig_request(int index, const CameraRequest *request,
                       unsigned char mode);
// resume return_mode without restarting it
int camera_rig_resume(int index);

#endif

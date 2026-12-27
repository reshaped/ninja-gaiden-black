// script mode writes the pose directly. other modes work through the goal
#ifndef CAMERA_MODE_H
#define CAMERA_MODE_H

#include "camera/request.h"
#include "camera/script.h"
#include "math/vector.h"

struct CameraRig;
struct CameraSubjectView;
struct ModelCameraSettings;
struct Unit;

// default target and eye tolerances
#define CAMERA_TARGET_SLACK_RESET 1.0F
#define CAMERA_EYE_SLACK_RESET 0.5F

#define FOLLOW_CLEARANCE 0.3F // how far a rig keeps an eye from surfaces
// fraction of the probe length to leave clear before a hit
#define FOLLOW_STOP_SHORT 0.01F

// change in horizontal distance from the goal eye to the subject.
// without an aim target, measure to held_target
#define FOLLOW_EYE_NEARER 0
#define FOLLOW_EYE_FARTHER 1
// the distance changed by less than 0.01, or the view is held
#define FOLLOW_EYE_STILL 2
// CameraModeState's look_met
#define FOLLOW_LOOK_NONE 0
#define FOLLOW_LOOK_MET 2 // a surface hid look_point from the goal's eye

// target_kind selects which fields to copy. the others retain previous values
struct CameraTarget {
    Vector point;
    // orbit modes capture the subject view target when accepting the request
    Vector look_at;
    // CAMERA_BEGIN_GOAL restores these positions on return to follow mode
    Vector kept_target;
    Vector kept_eye;
    float target_slack;
    float eye_slack;
    float width;
    float orbit_distance;
    int orbit_tilt;
    int orbit_turn;
    CameraPathPoint *path;
    unsigned short path_count;
    unsigned short path_loops;
    unsigned char kind; // a CameraTargetKind
    unsigned char cut;
    unsigned char exit_cut;
    unsigned char unit;
    unsigned char unk_64; // nothing reads it
    unsigned char exit_begin_from;
    char pad_66[10];
};

enum FirstPersonPhase {
    // move to the subject's eyes for PAD_CONTROL_STICK, otherwise to the
    // subject view. within three units, stick and move controls enter
    // FIRST_PERSON_LOOK. other actions exit the mode
    FIRST_PERSON_MOVE,
    FIRST_PERSON_HOLD, // do nothing
    FIRST_PERSON_LOOK // turn the view by the stick
};

// reset clears these fields and initializes both slacks and the script exit
struct CameraModeState {
    // follow mode turns to keep this point ahead of the subject in view
    Vector look_point;
    Vector look_hit; // hit on the side facing look_point
    Vector look_hit_normal; // the normal there, which faces look_point
    Vector look_eye_normal; // the normal where the eye's own probe met it
    // smoothed displacement. the last step contributes half
    Vector subject_move;
    // defaults to the goal target each step unless the view is held
    Vector held_target;
    Vector aim_goal; // where camera_rig_aim_follow eases the goal's target
    // first model point in world space, falling back to a part origin
    Vector aim_target_point;
    // horizontal and vertical offsets before camera_follow_eye_settle
    float ground_distance;
    float height;
    float unk_88; // nothing reads it
    char unk_8c[8];
    // relative heading in radians, wrapped to [-pi, pi]
    float turn_from_subject;
    struct Unit *aim_target; // null with none
    // camera settings from the current aim target's model
    struct ModelCameraSettings *aim_target_settings;
    float unk_a0; // nothing reads it
    unsigned char unk_a4; // set to 0. nothing reads it
    unsigned char look_met; // a FOLLOW_LOOK_ value
    unsigned char look_met_before; // look_met as the step before left it
    unsigned char eye_distance_change; // a FOLLOW_EYE_ value
    // one while aiming, otherwise the nearby foe count
    unsigned char aim_characters;
    unsigned char aim_target_found; // 1 where aim_target is set
    // retain the last stick or first-person eye position until aiming or moving
    // away
    unsigned char eye_held;
    unsigned char eye_hold_off; // 1 to ignore eye_held. nothing sets it
    // suppress repeat swing cuts during a hit reaction or parry
    unsigned char swung;
    // stick input or a held view controls the eye
    unsigned char stick_steering;
    unsigned char stick_moved; // 1 once the stick has moved a held view
    char pad_af;
    Vector foe_point; // the focus point of pad_control's foe
    int first_person_phase; // a FirstPersonPhase
    int first_person_restart; // 1 to run the phase again, from step 0
    int first_person_steps; // the steps of the phase
    // the stick's y and x, eased. PAD_CONTROL_STICK takes the right stick, and
    // any other action the left
    float look_stick[2];
    // nothing reads unk_d4 or unk_d8
    float unk_d4;
    float unk_d8;
    // the subject view's control_action as CAMERA_MODE_FIRST_PERSON began
    unsigned char first_person_entry;
    // 1 once the eye's move, in or out, met a surface
    unsigned char first_person_blocked;
    // nonzero while the look is zoomed in. a press of PAD_ACTION_CAMERA's
    // buttons (game/pads.h) turns it on or off
    unsigned char first_person_zoomed;
    char pad_df;
    CameraTarget target;
    CameraScript script;
};

// reset the system and request script, then update every rig once per step
void camera_system_task(void);
// step the current mode before applying goal_solve
void camera_rig_mode_step(struct CameraRig *rig);

// starting restarts the active mode
void camera_rig_follow(struct CameraRig *rig);
void camera_rig_first_person(struct CameraRig *rig);
// request CAMERA_MODE_START immediately. this mode lasts one step
void camera_rig_foe(struct CameraRig *rig);
void camera_rig_target(struct CameraRig *rig);

// follow mode, in execution order

// set easing rates, acquire an aim target and clear script_bytes
void camera_follow_step_set_up(struct CameraRig *rig);
// track the subject or aim point and update eye_distance_change
void camera_follow_target_track(struct CameraRig *rig);
// orbit to keep the aim target in view unless the stick controls the eye
void camera_follow_eye_settle(struct CameraRig *rig);
// check stage clearance and, without an aim target, visibility of look_point.
// skip while the stick controls the eye
void camera_follow_eye_stage_step(struct CameraRig *rig);
// cuts snap the pose to the goal and retain the view matrix. clear swung
// after the subject leaves hit reactions and parries
void camera_follow_finish(struct CameraRig *rig);

// turn toward the aim target, falling back to the foe nearest the player
void camera_follow_turn_to_aim_target(struct CameraRig *rig);
// ease toward a point between the subject and aim target, or toward nearby
// foes. return 0 if the caller still needs to place the target
unsigned char camera_rig_aim_follow(struct CameraRig *rig);
// if easing crosses a surface, keep the eye on the goal side. without stick
// steering, also correct moves that finish within 0.2 of a surface. either
// correction saves the view matrix. set slack, divisor and limit first
void camera_rig_eye_unwall(struct CameraRig *rig);
// keep the eye 0.3 above a volume, or below its surface for an underwater
// subject. clip against any intervening surface on the way from the target
void camera_rig_eye_settle(struct CameraRig *rig);

// set or reset target and eye tolerances. return 0 for an inactive rig
int camera_rig_target_slack_reset(int index);
int camera_rig_target_slack_set(int index, float target, float eye);

#endif

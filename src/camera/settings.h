// follow settings come from one of three presets or the model of the first
// eligible aim target
#ifndef CAMERA_SETTINGS_H
#define CAMERA_SETTINGS_H

#include "math/vector.h"

struct CameraScriptProgram;

struct CameraSettings {
    // subject-relative target and eye positions
    union {
        Vector target;
        float target_floats[4];
    };
    union {
        Vector eye;
        float eye_floats[4];
    };
    float distance_least; // from the target to the eye
    float distance_most;
    // maximum eye distance. while aiming, cut if the subject moves farther
    // than this from the eye
    float distance_limit;
    // back away if the subject or aim target gets closer than this
    float subject_distance_least;
    // horizontal target displacement limit, interpolated by eye distance
    float target_reach; // for an eye at distance_most
    float target_reach_near; // for an eye at distance_least
    float target_rise_most; // the most the target rises over the subject
    // maximum drop below a grounded subject
    float target_sink_most;
    // a held view ends once the subject is farther than this from the eye
    float held_distance_most;
    float unk_44;
    // the least distance from the eye to a held view's target
    float held_distance_least;
    // full eye lift at zero distance, tapering to zero at distance_least
    float eye_rise_most;
    // how far the eye keeps from the surfaces above and below it
    float stage_margin;
    float eye_divisor; // float_approach's divisor as the eye eases
    char pad_58[8];
};

// orbit the subject to keep the aim target in view. turn if both units
// cannot fit at turn_distance, or if the angle falls outside the allowed
// range
//
// angles use 16-bit turns from the view heading toward the aim target as
// seen from the subject. spread is the ground distance between the two units
struct ModelCameraSettings {
    CameraSettings follow;
    float turn_distance;
    float spread_near; // angle_near_least applies for a spread under this
    float spread_least; // the eye turns only for a spread over this
    int angle_step; // the eye's turn in a step, for an angle within limits
    int angle_most; // turn back toward this limit if exceeded
    int angle_near_least; // the least angle, for an aim target ahead
    bool aim_target; // whether a rig may aim at the unit
    // 1 where CAMERA_MODE_FIRST_PERSON turns to face the unit
    unsigned char first_person_faces;
    // allow a cut for a clearer view of the subject while aiming at this unit
    unsigned char cuts_with_aim_target;
    char pad_7b;
};

// the UNIT_OWN_FILE_CAMERA entry of a unit's file
struct ModelCameraSection {
    struct CameraScriptProgram *script_program; // null for no scripts
    // by the index camera_request_script_run takes. an entry can be null
    int **request_scripts;
    // by model_camera_settings_index. the table or an entry can be null
    ModelCameraSettings **settings;
};

#endif

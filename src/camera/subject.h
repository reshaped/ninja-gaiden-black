// both rigs share the subject view computed at the start of each step
#ifndef CAMERA_SUBJECT_H
#define CAMERA_SUBJECT_H

#include "math/matrix.h"
#include "math/vector.h"
#include "motion/pose.h"

struct CameraSettings;
struct Unit;

// the unit the rigs follow. it is unit 0, the player, until camera_subject_set
// or a request script names another. it becomes unit 0 again once the unit has
// no family, or as a rig is asked for any mode but CAMERA_MODE_SCRIPT
struct CameraSubject {
    unsigned char unit;
    char part; // a part of the unit. no rig goes by it
    unsigned char unit_before; // unit as the last step left it
    char changed; // 1 while camera_subject_reset has something to undo
    // previous unit and part. camera_subject_reset sets replaced_unit to 0
    // and replaced_part to unit_focus_part(0)
    unsigned char replaced_unit;
    char replaced_part;
};

#define CAMERA_SUBJECT_POINTS 5

// the subject as the rigs read it
struct CameraSubjectView {
    Matrix unit_matrix; // a character's body_space, or the base matrix
    Matrix placed; // unit_matrix with its origin moved to point
    Matrix inverse; // placed's inverse. nothing reads it
    union {
        Vector points[CAMERA_SUBJECT_POINTS];
        struct {
            // eye and target positions in world space from the subject settings
            Vector eye;
            Vector target;
            Vector ahead; // placed's +z. nothing reads it
            Vector point; // the subject's focus point
            Vector point_before; // point as the last step left it
        };
    };
    Angles angles; // the way the subject's own matrix faces
    Angles angles_before;
    // the settings in force: camera_settings_underwater for a subject under
    // water, camera_settings_afloat for one afloat, and otherwise those the
    // first aim target's model gives, or camera_settings_default
    CameraSettings *settings;
    // a character's unit_move_action, or ACTION_NONE for any other unit
    unsigned short action;
    // @hack type: the union adds a flags array over bytes that already
    // have names
    union {
        unsigned char flags[8];
        struct {
            unsigned char unk_136; // set to 0. nothing reads it
            // nothing reads tipped, changed or turned
            unsigned char tipped; // 1 for a lean of more than 50 degrees
            unsigned char changed; // 1 for a new subject, or a new move
            unsigned char turned; // 1 for a turn of more than 5 degrees
            unsigned char control_action_before;
            // pad_control's action. where one action follows straight on
            // another, this is PAD_CONTROL_NONE for a step. a new action puts
            // the rigs in CAMERA_MODE_FIRST_PERSON or CAMERA_MODE_FOE, unless a
            // camera script runs
            unsigned char control_action;
            unsigned char underwater; // 1 for a subject under water
            // 1 to look for an aim target from the last unit down.
            // aim_target_reverse flips it
            unsigned char backward;
        };
    };
    char pad_13e[2];
};

#define CAMERA_SUBJECT_FOCUS_PART 0xff // the part unit_focus_part gives

// make unit, one of units, the subject at part. it returns 1, or 0 with nothing
// changed for a unit of no family
int camera_subject_set(struct Unit *unit, unsigned char part);
// make unit 0 the subject again. it returns 1, or 0 with nothing changed where
// no subject has been set since the last reset, or where replaced_unit has no
// family
int camera_subject_reset(void);

#endif

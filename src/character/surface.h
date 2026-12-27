// RULE_KIND_SURFACE selects the local up axis. pass UNIT_RULE_NOW for the
// current state or UNIT_RULE_BEFORE for the previous step
#ifndef CHARACTER_SURFACE_H
#define CHARACTER_SURFACE_H

#include "math/matrix.h"

struct Unit;

// local axis that serves as up
enum Face {
    FACE_UP_X,
    FACE_UP_MINUS_X,
    FACE_UP_Y, // no turn
    FACE_UP_MINUS_Y,
    FACE_UP_Z,
    FACE_UP_MINUS_Z
};

// RULE_KIND_SURFACE.byte_a selects the rotation in moving_turn_to_surface and
// the components of motion filtered by unit_axes_take_out. first align local y
// with body_up unless the rule is SURFACE_RULE_X_TO_HOLD_ALONE

// remove motion along the named axes without rotating further
#define SURFACE_RULE_OUT_Y 0
#define SURFACE_RULE_OUT_YZ 1
#define SURFACE_RULE_OUT_XY 2
// align x with hold_target.way or its reverse, whichever is closer. remove
// motion along y and z. _ALONE also removes x
#define SURFACE_RULE_X_TO_HOLD 3
#define SURFACE_RULE_X_TO_HOLD_ALONE 4
// point x along hold_target.way and remove motion along y
#define SURFACE_RULE_X_ALONG_HOLD 5
// point z up or down while keeping it perpendicular to heading_up. remove
// motion along y
#define SURFACE_RULE_Z_TO_UP 6
#define SURFACE_RULE_Z_TO_DOWN 7
// align the specified axis with heading_up and remove motion along it
#define SURFACE_RULE_UP_MINUS_Z 8
#define SURFACE_RULE_UP_MINUS_X 9
#define SURFACE_RULE_UP_Z 10
#define SURFACE_RULE_UP_X 11
// remove motion along the diagonal between y and the specified axis
#define SURFACE_RULE_OUT_Y_MINUS_Z 12
#define SURFACE_RULE_OUT_Y_MINUS_X 13
#define SURFACE_RULE_OUT_Y_PLUS_Z 14
#define SURFACE_RULE_OUT_Y_PLUS_X 15
// point z opposite away_direction and remove motion along x and z
#define SURFACE_RULE_Z_FROM_AWAY 16
// point z along the unit's direction and keep all motion
#define SURFACE_RULE_Z_TO_DIRECTION 17

// write the surface rule and turn divisor (zero disables turning). either
// output may be null. return 0 without writing if no rule applies.
// MOVE_SUBCLASS_NO_MOVE and MOVE_SUBCLASS_HUNG always use SURFACE_RULE_OUT_Y
// with a divisor of 1
int unit_surface_rule(Unit *unit, unsigned char *surface, float *steps,
                      int which);
// up axis for this rule, default FACE_UP_Y
int unit_surface_face(int which, Unit *unit);

// matrices must be 16-byte aligned

// rotate the unit matrix to its surface orientation. outside MOVE_CLASS_GROUND
// and MOVE_CLASS_KEPT_ON_REST use FACE_UP_Y. ignore non-characters
void unit_surface_matrix(Unit *unit, Matrix *to, int which);
// write the current surface matrix's y axis as three floats. requires a
// character
void unit_surface_up(Unit *unit, float *up);
// rotate the source matrix to face, turning its translation the opposite way
// around the origin. in-place rotation is valid. null selects matrix_base
void matrix_turn_to_face(Matrix *to, const Matrix *from, int face);
// rotation between the two specified faces
void matrix_face_to_face(Matrix *turn, int from_face, int to_face);

#endif

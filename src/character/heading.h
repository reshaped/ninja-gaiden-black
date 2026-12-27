// headings measure yaw in math/angle.h units. unless stated otherwise, they use
// the character's heading_space
#ifndef CHARACTER_HEADING_H
#define CHARACTER_HEADING_H

#include "math/matrix.h"
#include "math/vector.h"

extern Vector world_up; // (0, 1, 0, 0)

// how matrix_view_heading relates stick input to the camera
enum ViewMode {
    VIEW_MODE_ACROSS, // level the camera's x axis in the matrix
    VIEW_MODE_SCREEN, // project the matrix's x axis onto the screen
    VIEW_MODE_TILTED // tilt the camera's z axis with the matrix
};

// add this offset to a stick angle to get its heading in matrix. return zero
// during MAP_STATE_STARTED
int matrix_view_heading(const Matrix *matrix, int mode);
// controller stick heading in matrix, or 0 at rest or without a controller
int current_stick_heading(const Matrix *matrix, int mode);
// simulated stick heading in matrix, or 0 at rest. GESTURE_PUSH counts as
// deflected here and in current_stick_direction
int current_stand_in_heading(const Matrix *matrix);
// write the stick direction in world space. a pad gives a unit vector, a
// stand-in any length. at rest use the z axis of heading_space. holding the
// camera action steers non-player characters in the screen plane
void current_stick_direction(Vector *way);

// measure facing in heading_space aligned with the snapshot's heading_up
int current_direction_heading(void);
int current_smoothed_travel_heading(void);
// last travel heading in upright body space. if other is non-null, also write
// the signed heading of last_across crossed with world_up
int current_upright_headings(int *other);

// update direction from heading. none of these setters changes the matrix
void current_heading_set(int heading);
// set facing and compute a signed heading. direction may have any length. the
// flat variant first projects onto the body's horizontal plane
void current_direction_set(const Vector *direction);
void current_direction_set_flat(const Vector *direction);

// return 1/16 of the signed steering angle, or 0 with input disabled. use the
// stick heading through 60 degrees of tilt and 0 past 120. between these limits
// steer downhill. on probed ground, a stand-in or full push steers uphill
// within 45 degrees of the rise and sideways otherwise. crossing the signed
// half-turn boundary can steer downhill instead
int current_surface_stick_heading(void);
// turn the travel heading toward heading_limit, then the other upright heading
// toward the result. each turn stays within 90 degrees of surroundings.heading.
// starting outside that range can reverse the turn
int current_upright_heading_held(void);
// heading along the hold target minus a quarter turn
int current_hold_way_heading(void);
// headings to ledges[1] and brinks[1] in last step's unit space
int current_ledge_heading(void);
int current_brink_heading(void);
// the heading opposite to the state's away_direction
int current_away_direction_heading(void);
// headings to the aim point and the first CHAR_KOTEI, or 0 if absent
int current_aim_heading(void);
int current_kotei_heading(void);

#endif

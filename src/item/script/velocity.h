#ifndef ITEM_SCRIPT_VELOCITY_H
#define ITEM_SCRIPT_VELOCITY_H
#include "item/script/script.h"
#include "math/matrix.h"
#include "math/vector.h"

// ITEM_COMMAND_SET_TARGET, ITEM_COMMAND_SET_VELOCITY and
// ITEM_COMMAND_ADD_VELOCITY
struct ItemVectorCommand {
    unsigned short code;
    // use 1 for local coordinates, 0 for world. ITEM_COMMAND_ADD_VELOCITY
    // always uses world coordinates
    unsigned short local;
    float vector[3];
};

// ItemHeadCommand.mode
enum ItemHeadMode {
    ITEM_HEAD_TURN_AND_MOVE,
    ITEM_HEAD_SNAP, // go to the target at once
    ITEM_HEAD_TURN_AND_SNAP,
    // snap 0.01 past the first hit, or to the target on a miss
    ITEM_HEAD_TURN_AND_SNAP_TO_HIT,
    ITEM_HEAD_MOVE
};

// ITEM_COMMAND_HEAD_FOR_TARGET
struct ItemHeadCommand {
    unsigned short code;
    unsigned short mode; // an ItemHeadMode
    float speed; // ignored when snapping
};

#define ITEM_ARC_RISE 1 // only this mode adds an arc

// interpolate height from near_height at the origin to far_height at distance.
// continue the slope beyond that distance
struct ItemArcCommand {
    unsigned short code;
    unsigned short mode;
    float distance;
    float far_height;
    float near_height;
};

#define ITEM_LAUNCH_UNTURNED 4 // preserve the current orientation

// ItemLaunchCommand.toward
enum ItemLaunchToward {
    ITEM_LAUNCH_ALONG_VELOCITY, // direction of the last step
    ITEM_LAUNCH_TOWARD_TARGET
};

// launch velocity, acceleration and limit share the direction in toward
struct ItemLaunchCommand {
    unsigned short code;
    // face the launch direction unless set to ITEM_LAUNCH_UNTURNED
    unsigned short turn;
    unsigned short toward; // an ItemLaunchToward
    char pad_6[2];
    float speed; // negative uses the last step length
    float acceleration; // 0 or less for none
    float limit; // nonpositive uses the last step length
};

// ITEM_COMMAND_SET_LIMIT
struct ItemLimitCommand {
    unsigned short code;
    char pad_2[2];
    float limit[3];
    float acceleration[3];
};

// ITEM_COMMAND_RAMP_LIMIT
struct ItemLimitRampCommand {
    unsigned short code;
    char pad_2[2];
    float target[3]; // where each component of the limit stops
};

// apply the spread to this direction
enum ItemSpreadMode {
    ITEM_SPREAD_ALONG, // the velocity
    ITEM_SPREAD_AWAY, // its reverse
    // face backward and always rotate in the negative x direction
    ITEM_SPREAD_AWAY_X_NEGATED
};

// apply random rotations about y then x. from and to bound the magnitude of
// each turn in degrees
struct ItemSpreadCommand {
    unsigned short code;
    unsigned short mode; // an ItemSpreadMode
    float from;
    float to;
    unsigned short steps; // the velocity's length is ItemState.speed / steps
    char pad_e[2];
};

// interpolate height between near and far. clamp to the nearer endpoint outside
// that interval
struct ItemRiseByDistanceCommand {
    unsigned short code;
    char pad_2[2];
    float near;
    float far;
    float near_height;
    float far_height;
};

// take targets 0 and 1 from the owner's aim pattern. request ITEM_MOVE_GONE if
// either is unavailable
void item_command_targets_from_owner(struct ItemBareCommand **at);
// set target and target_next to the unit's origin
void item_command_targets_at_origin(struct ItemBareCommand **at);
// move toward the target or snap to it, optionally turning to face it. clear
// acceleration and limit in either case
void item_command_head_for_target(struct ItemHeadCommand **at);
// normalize direction in place and align the matrix's z axis with it. a zero
// vector becomes (0, 0, 1)
void matrix_rotation_toward(Matrix *to, Vector *direction);
// clear snap and set velocity to cover the gap between targets in value steps.
// zero counts as one
void item_command_step_between_targets(struct ItemValueCommand **at);
// add enough upward velocity to reach the given height halfway to the target.
// ITEM_COMMAND_DECELERATE_Y subtracts the resulting acceleration each step
void item_command_arc(struct ItemArcCommand **at);
// clear snap and set velocity. a zero local vector becomes local +z
void item_command_set_velocity(struct ItemVectorCommand **at);
// clear snap and set velocity, acceleration and limit. record speed before
// clamping velocity
void item_command_launch(struct ItemLaunchCommand **at);
// add a world-space vector to velocity
void item_command_add_velocity(struct ItemVectorCommand **at);
void item_command_set_limit(struct ItemLimitCommand **at);
// apply acceleration, then clamp velocity
void item_command_accelerate(struct ItemBareCommand **at);
// increase the limit by acceleration up to the target, then add it to velocity
void item_command_ramp_limit(struct ItemLimitRampCommand **at);
// apply the random spread and aim 50 units ahead in the new direction. redirect
// velocity and clear snap
void item_command_spread(struct ItemSpreadCommand **at);
// like item_command_arc, but ITEM_COMMAND_RAMP_LIMIT adds the limit each step
// to slow the rise. requires nonzero speed
void item_command_rise_by_distance(struct ItemRiseByDistanceCommand **at);
// rotate the target around the origin by a random angle below value hundredths
// of a degree. value must be nonzero
void item_command_scatter_target(struct ItemValueCommand **at);

#endif

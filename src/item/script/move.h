#ifndef ITEM_SCRIPT_MOVE_H
#define ITEM_SCRIPT_MOVE_H
#include "item/script/script.h"

// ItemSteerCommand.kind selects the item's target. offsets start at points[0]
// in the selected unit's local axes. that unit must exist
//
// _TIMED modes adjust speed and turn each step using the time left to reach the
// target. after the deadline the unsigned step count wraps, usually leaving
// speed at speed_least. other modes cap the turn at steer_limits[0] per step
enum ItemSteerKind {
    // the point its owner aims at. if the owner aims at nothing as the steering
    // starts, it is the point ahead of the owner
    ITEM_STEER_AIM,
    ITEM_STEER_TARGET, // its target as it stands
    ITEM_STEER_AIM_TIMED,
    ITEM_STEER_OWNER_TIMED, // offset from its owner
    ITEM_STEER_OWNER_TIMED_SHARP, // the same, with more of the turn at once
    ITEM_STEER_OWNER_TIMED_SNAP, // the same, with all of the turn at once
    ITEM_STEER_NEXT_TARGET, // ItemState.target_next
    ITEM_STEER_FIRST_OWNER, // offset from its first owner
    ITEM_STEER_PLAYER, // offset from the player
    ITEM_STEER_PLAYER_TIMED
};

// ItemSteerCommand.axes: which angles of a step are held to a limit. by a
// shipped bug, a held angle is also made positive, so the unit only ever turns
// one way about that axis
enum ItemSteerHold {
    ITEM_STEER_HOLD_NONE,
    ITEM_STEER_HOLD_TILT, // about its own x, to steer_limits[1]
    ITEM_STEER_HOLD_TURN, // about its own y, to steer_limits[2]
    ITEM_STEER_HOLD_BOTH
};

// ITEM_COMMAND_STEER_START. ItemState.steer keeps it for item_command_steer. a
// _TIMED kind makes each of steer_limits 360. it ignores limits, rates, maxima,
// speed_step and speed_most
struct ItemSteerCommand {
    unsigned short code;
    unsigned char kind; // an ItemSteerKind
    unsigned char axes; // an ItemSteerHold
    float limits[3]; // ItemState.steer_limits at the start
    float rates[3]; // what each step adds to steer_limits
    float maxima[3]; // the most steer_limits reach
    float speed; // ItemState.speed at the start, or below 0 to keep it
    float speed_step; // what each step adds to the speed
    float speed_most;
    float speed_least;
    unsigned short steps;
    char pad_3a[2];
    float offset[3];
};

// ItemOrbitCommand.mode, two flags
#define ITEM_ORBIT_SWING 1 // start up to 29 degrees off, about z and x
#define ITEM_ORBIT_RANDOM_SIGNS 0x8000 // turn either way about each axis
// ItemOrbitCommand.about: the unit it goes round
#define ITEM_ORBIT_FIRST_OWNER 0
#define ITEM_ORBIT_TARGET 1
// ItemOrbitCommand.point for that unit's position
#define ITEM_ORBIT_POSITION 0xffff
#define ITEM_ORBIT_AIM_POSITION 0xff // the same, in ItemState.orbit_aim

// ITEM_COMMAND_ORBIT_START
struct ItemOrbitCommand {
    unsigned short code;
    unsigned short mode;
    unsigned short about;
    unsigned short point; // in Unit.points, or ITEM_ORBIT_POSITION
    float degrees[2]; // the turn a step, about x and y
    float speed; // what each step adds to the distance
    float limit; // the distance it grows to
};

// ItemMoveCommand.mode
enum ItemMoveMode { ITEM_MOVE_BY_VELOCITY = 0, ITEM_MOVE_ON_ORBIT = 2 };

// ITEM_COMMAND_MOVE
struct ItemMoveCommand {
    unsigned short code;
    unsigned char mode; // an ItemMoveMode
    unsigned char face; // 1 to point the unit along its velocity
};

// ITEM_COMMAND_FACE_NEXT_POINT
struct ItemFaceNextPointCommand {
    unsigned short code;
    unsigned char skip; // nonzero to do nothing
    char pad_3;
};

// ITEM_COMMAND_CHASE_OWNER_POINT
struct ItemChaseCommand {
    unsigned short code;
    char pad_2[2];
    unsigned short lost_move; // asked for while the owner aims at nothing
    char pad_6[2];
};

// ItemApproachHeightCommand.mode
enum ItemApproachMode {
    ITEM_APPROACH_BY_LENGTH,
    ITEM_APPROACH_BY_SHARE // step is a share of the height to go
};

// ITEM_COMMAND_APPROACH_HEIGHT
struct ItemApproachHeightCommand {
    unsigned short code;
    unsigned short mode; // an ItemApproachMode
    float step;
};

// ITEM_COMMAND_PLACE updates only the axes selected by set_x, set_y and set_z
struct ItemPlaceCommand {
    unsigned short code;
    unsigned short set_x;
    unsigned short set_y;
    unsigned short set_z;
    char pad_8[8];
    float x;
    float y;
    float z;
    char pad_1c[12];
};

#define ITEM_BOUNCE_NO_MOVE 0xffff // an ItemBounceCommand.move of none

// ITEM_COMMAND_BOUNCE. it goes by the length of the unit's last step
struct ItemBounceCommand {
    unsigned short code;
    // a short last step's bounce swings at random, by less than this
    unsigned short random_degrees;
    // the new velocity is this many times the last step's length
    float speed_scale;
    // steps shorter than this can bounce at random. values at or below 0.01
    // disable the short-step test
    float short_step;
    float still_step; // a last step this long or less ends the bouncing
    unsigned short move; // asked for at the end, or ITEM_BOUNCE_NO_MOVE
    char pad_12[2];
};

// start steering by the command, and clear snap. the unit's target and velocity
// start straight ahead
void item_command_steer_start(struct ItemSteerCommand **at);
// steer the unit for the step, and move it on by its new velocity
void item_command_steer(struct ItemBareCommand **at);
// start ITEM_MOVE_ON_ORBIT at the item's current position. the chosen centre
// must refer to an existing unit
void item_command_orbit_start(struct ItemOrbitCommand **at);
// add velocity or snap to the target in ITEM_MOVE_BY_VELOCITY.
// ITEM_MOVE_ON_ORBIT rotates the orbit and adds speed to the radius until it
// reaches the limit. negative speed jumps to the limit from below. larger radii
// never shrink
void item_command_move(struct ItemMoveCommand **at);
// advance next_point by velocity or snap it to the target. turn toward the new
// point without moving the item
void item_command_face_next_point(struct ItemFaceNextPointCommand **at);
// steer velocity toward the owner's aim point at ItemState.speed. the item's
// own rotation angles further turn the model. without an aim point, request
// lost_move and continue at the current velocity
void item_command_chase_owner_point(struct ItemChaseCommand **at);
// move the unit's height a step toward its target's
void item_command_approach_height(struct ItemApproachHeightCommand **at);
// put the unit, with its origin and next point, at the command's place
void item_command_place(struct ItemPlaceCommand **at);
// use the first stage contact point or, failing that, the first unit contact
// point. with no contact, do nothing. on a hit, rewind the item two steps
//
// if the last step was at most still_step long, keep the velocity and request
// the end move if set. otherwise reflect the path to the hit point off the
// surface. the new speed is the last step's length times speed_scale
void item_command_bounce(struct ItemBounceCommand **at);
// item_command_place at the nearest point of a VOLUME_ITEM_SCRIPT, if any
void item_command_move_to_volume(struct ItemValueCommand **at);

#endif

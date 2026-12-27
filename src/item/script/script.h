// each move has a script in the item file. ItemState saves the cursor between
// steps.
//
// each item_command_ handler runs on the current item unit and advances *at
// past the command. handlers returning int use 1 to continue and 0 to end this
// step.
//
// item_unit_request accepts one move at a time. the next request must wait
// until the unit starts the pending move
#ifndef ITEM_SCRIPT_SCRIPT_H
#define ITEM_SCRIPT_SCRIPT_H
#include <stdlib.h>
#include "math/angle.h"
#include "math/vector.h"

struct UnitContacts;

enum ItemCommandCode {
    ITEM_COMMAND_PLACE_ON_OWNER,
    ITEM_COMMAND_ORIENT,
    ITEM_COMMAND_CHOOSE_TARGET,
    ITEM_COMMAND_SET_TARGET,
    ITEM_COMMAND_TARGETS_FROM_OWNER,
    ITEM_COMMAND_TARGETS_AT_ORIGIN,
    ITEM_COMMAND_STEER_START,
    ITEM_COMMAND_HEAD_FOR_TARGET,
    ITEM_COMMAND_STEP_BETWEEN_TARGETS,
    ITEM_COMMAND_ARC,
    ITEM_COMMAND_ORBIT_START,
    ITEM_COMMAND_SET_VELOCITY,
    ITEM_COMMAND_LAUNCH,
    ITEM_COMMAND_ADD_VELOCITY,
    ITEM_COMMAND_SET_LIMIT,
    ITEM_COMMAND_ACCELERATE,
    ITEM_COMMAND_TURN,
    ITEM_COMMAND_SPIN,
    ITEM_COMMAND_APPLY_TURN_RATES,
    ITEM_COMMAND_REVERSE_TURN_RATES,
    ITEM_COMMAND_ORIENT_PART,
    ITEM_COMMAND_TURN_PART,
    ITEM_COMMAND_FADE,
    ITEM_COMMAND_MOVE,
    ITEM_COMMAND_FACE_NEXT_POINT,
    ITEM_COMMAND_CHASE_OWNER_POINT,
    ITEM_COMMAND_STEER,
    ITEM_COMMAND_APPROACH_HEIGHT,
    ITEM_COMMAND_RAMP_LIMIT,
    ITEM_COMMAND_DECELERATE_Y, // subtract acceleration.y from velocity.y
    ITEM_COMMAND_TARGET_CONTACT,
    ITEM_COMMAND_ATTACH_NEAREST,
    ITEM_COMMAND_TARGET_CONTACT_UNIT,
    ITEM_COMMAND_TEST_DISTANCE,
    ITEM_COMMAND_TEST_STEPS,
    ITEM_COMMAND_TEST_OWNER_TOUCH,
    ITEM_COMMAND_DEFLECT,
    ITEM_COMMAND_WAIT, // resume after value steps
    ITEM_COMMAND_LOOP_START,
    ITEM_COMMAND_LOOP_END,
    ITEM_COMMAND_LOOP_BREAK,
    ITEM_COMMAND_SKIP_BLOCK,
    ITEM_COMMAND_IF,
    ITEM_COMMAND_SET_SHOWN, // set Unit.shown to value
    ITEM_COMMAND_GIVE_ITEM,
    ITEM_COMMAND_SOUND,
    ITEM_COMMAND_ARRIVE,
    ITEM_COMMAND_SET_ANY_SIDE, // set ItemState.any_side to value
    ITEM_COMMAND_MAKE_ITEM,
    ITEM_COMMAND_KEEP_POINT,
    // install item_unit_place_before_camera as the placement hook
    ITEM_COMMAND_PLACE_BEFORE_CAMERA,
    ITEM_COMMAND_LIST_HITS,
    ITEM_COMMAND_SET_DAMAGE,
    ITEM_COMMAND_SET_SIDE,
    ITEM_COMMAND_REQUEST_HUNG,
    ITEM_COMMAND_ATTACH_TO_OWNER,
    ITEM_COMMAND_PARTS,
    ITEM_COMMAND_LET_GO_OBJECT,
    ITEM_COMMAND_TEST_CARRIER_MOVE,
    ITEM_COMMAND_PLACE,
    ITEM_COMMAND_DETACH_TO_ROOT_OFFSET,
    ITEM_COMMAND_SPAWN,
    ITEM_COMMAND_SPREAD,
    ITEM_COMMAND_SET_MOVE_SUBCLASS, // set Unit.move_subclass to value
    ITEM_COMMAND_SPIN_FIRST_PART,
    ITEM_COMMAND_SET_PART_SPIN,
    ITEM_COMMAND_AFTERIMAGE,
    ITEM_COMMAND_BOUNCE,
    ITEM_COMMAND_UNCARRY,
    ITEM_COMMAND_SPIN_PART,
    ITEM_COMMAND_SHAKE_CAMERA,
    ITEM_COMMAND_END, // higher codes also end the script
    ITEM_COMMAND_RANDOM,
    ITEM_COMMAND_RUMBLE,
    ITEM_COMMAND_RISE_BY_DISTANCE,
    ITEM_COMMAND_ARRIVE_WITH_SOUND,
    ITEM_COMMAND_EFFECT,
    ITEM_COMMAND_FACE_VELOCITY,
    ITEM_COMMAND_FADE_ON_RYU,
    ITEM_COMMAND_MOVE_TO_VOLUME,
    ITEM_COMMAND_TEST_OFF_VOLUME,
    ITEM_COMMAND_SET_PUSH_RULE, // set ItemState.push_rule to value
    ITEM_COMMAND_SCATTER_TARGET,
    ITEM_COMMAND_COUNT_FOR_OWNER,
    ITEM_COMMAND_ACTOR,
    ITEM_COMMANDS
};

// choose a random whole angle from 0 to 359 degrees
#define ITEM_DEGREES_RANDOM 1000.0F

// command without operands
struct ItemBareCommand {
    unsigned short code;
    char pad_2[2];
};

// one operand word interpreted by the command
struct ItemValueCommand {
    unsigned short code;
    unsigned short value;
};
#define ITEM_COMMAND_VALUE 1 // index of the operand word

// reference frame for item_target_ahead
enum ItemAheadSpace {
    ITEM_AHEAD_OWNER, // owner or the item itself when ownerless
    ITEM_AHEAD_OWNER_RAISED, // one unit above the owner
    ITEM_AHEAD_ORIGIN, // item origin and origin_turn
    // apply a random yaw of up to 0.286 degrees to the origin frame
    ITEM_AHEAD_ORIGIN_RANDOM,
    // owner point raised by the item's height above its owner
    ITEM_AHEAD_OWNER_LEVEL
};

// resume the current script. on move entry start at the first command or
// request ITEM_MOVE_GONE if the move has no script
void item_script_run(void);
// stop the script and clear its loop and wait state
void item_script_end(void);

// resolve ITEM_DEGREES_RANDOM or return the given angle
inline float degrees_or_random(const float *degrees)
{
    return ITEM_DEGREES_RANDOM == *degrees ? (float)(rand() % 360) : *degrees;
}

// subtract 360 once if *angle is at least 360 degrees. then add 360 repeatedly
// while it is below -360
inline void degrees_wrap(float *angle)
{
    for (;;) {
        if (*angle >= TURN_DEGREES) {
            *angle -= TURN_DEGREES;
        }
        if (*angle < -TURN_DEGREES) {
            *angle += TURN_DEGREES;
        } else {
            break;
        }
    }
}

// normalize the direction from b to a. coincident points give (0, 0, 1)
void direction_between(Vector *to, const Vector *a, const Vector *b);
inline void direction_between_inline(Vector *to, const Vector *a,
                                     const Vector *b)
{
    vector_subtract(to, a, b);
    to->w = 1.0F;
    if (to->x == 0.0F && to->y == 0.0F && to->z == 0.0F) {
        vector_set(to, 0.0F, 0.0F, 1.0F, 1.0F);
    }
    vector_normalize(to, to);
}
// put *point 10 units ahead of the item and scale *direction to
// ItemState.speed. preserve both w components
void item_unit_ahead(Vector *direction, Vector *point);
// set the target along the selected frame's z axis. ITEM_FILE_AIM gives the
// distance, defaulting to 100
void item_target_ahead(int space);
void item_unit_sound_start(int sound); // play sound from the unit
// place the unit slightly below and in front of the camera, facing in the same
// direction
void item_unit_place_before_camera(int index);

// use a contact point index for surface targets and a pair index for characters
// and items. point contacts must pass item_may_meet_surface. pairs require
// opposing sides. item pairs must also pass item_units_may_pair
int item_contact_is_target(struct UnitContacts *contacts, int index, int kind);
// compare the candidate at index against the nearest unit found so far. measure
// from the item's position two steps ago. return 1 and update *point and
// *distance for a new closest match
//
// start a search with *last_key different from key. the first candidate always
// wins and sets *last_key to key
int item_nearest_offer(Vector *point, float *distance, int *last_key, int index,
                       int key);
#define ITEM_SEARCH_FAR 1000.0F // a target must be nearer than this
// find the nearest target among kinds enabled in wanted. measure from the
// item's position two steps ago. return the target kind or -1 on a miss
//
// write the target unit to *out. for stage points and misses, write the nearest
// character or UNITS. exclude characters when the nearest character carries the
// nearest item and that item belongs to ITEM_CATEGORY_PAIRING
int item_target_nearest(const unsigned short *wanted, int *out);
// check whether the player's action counts as a tallied parry
int player_move_is_tallied_parry(void);

#endif

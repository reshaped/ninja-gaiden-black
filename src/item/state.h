// Unit.record selects the move, owner, carrier attachment and script state for
// this item
#ifndef ITEM_STATE_H
#define ITEM_STATE_H
#include "item/current.h"
#include "item/info.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "unit/unit.h"

struct ItemSteerCommand;

// ItemState.phase
enum ItemPhase {
    ITEM_PHASE_RUNNING, // the unit runs its move
    ITEM_PHASE_PLACED, // a hand brought it out. its script runs once
    // the unit takes the move it asked for, or its return move. its parts lose
    // the turns its motion gave them
    ITEM_PHASE_SETTLING
};

// target kind determines which contacts item_contact_is_target tests
enum ItemTargetKind {
    ITEM_TARGET_CHARACTER, // it touched a character of another side
    ITEM_TARGET_UNIT_POINT, // it struck a unit's surface
    ITEM_TARGET_ITEM, // it touched an item unit of another side
    ITEM_TARGET_STAGE_POINT // it struck the stage
};
#define ITEM_TARGET_KINDS 4

// surface sentinel for targets reached without a surface hit
#define ITEM_TARGET_SURFACE_UNIT 8

// loop indefinitely or stop at the end of this pass
#define ITEM_LOOP_FOREVER 0xffff
#define ITEM_LOOP_LEAVE 0xfffe

#define ITEM_HITS 32

// local part transform set by spin and orientation commands
struct ItemPartPose {
    Vector position; // w is 1
    struct Matrix matrix;
    char unk_50[16];
};

// a reused record keeps the previous item's origin, targets, next_point, limit,
// acceleration, velocity, orbit, rotations, speed, steering, snap, part spin,
// random, hang_carrier and hang_part until overwritten
struct ItemState {
    struct Matrix carrier_matrix; // world transform of the carrier's part
    struct Matrix pose; // item relative to the carrier's part
    struct ItemPartPose parts[UNIT_PARTS];
    int steps; // age. active motion counts twice per step
    unsigned int move_steps; // same counter since move entry
    unsigned short next_move; // taken while move_requested is set
    // move requested on settling or when the owner or carrier takes the item
    // back
    unsigned short return_move;
    unsigned char category; // its item's Item.category
    unsigned char in_use;
    unsigned char move_requested;
    unsigned char owner; // a unit, or UNIT_NONE
    // an item created with an owner or in an attached move ignores
    // item_unit_hang_placed. a move without attachment clears this flag and
    // releases the carrier
    unsigned char owner_carries;
    unsigned char part_count; // the parts the state poses
    // zero-based sequence number in the owner's hand. an ownerless item counts
    // from the hand that item_unit_make finds past units
    char serial;
    unsigned char any_side; // set to let a carrier of any side take it back
    unsigned char phase; // an ItemPhase
    unsigned char first_owner; // the owner it was made with
    // last effect started by character_hand_start_effect. when effect_word is
    // 1, taking the item back restarts the effect with word 0
    unsigned short effect_word;
    unsigned short effect;
    unsigned short effect_value;
    // the nearest character carrier's move, or MOVE_NONE until there is one
    unsigned short character_move;
    char pad_c9e[2];
    Vector origin; // where the unit was placed
    // the turn at origin, from which the aim's limits are measured
    struct Matrix origin_turn;
    Vector target; // where the unit heads
    Vector target_next; // the target after it
    // item_command_keep_point always saves matrix_base here
    struct Matrix kept_matrix;
    // last destination of item_command_move. item_command_face_next_point
    // advances this point while the item stays in place
    Vector next_point;
    // per-axis velocity bounds. nonnegative values are maxima, negative ones
    // minima. item_command_ramp_limit adds this vector to velocity and
    // item_command_keep_point reuses it for a position
    Vector limit;
    Vector acceleration; // added to the velocity, or to a ramp's limit
    Vector velocity; // displacement per step
    // local z points from the orbit centre to the item
    struct Matrix orbit_turn;
    unsigned short *script; // next command or null at the end
    unsigned short *loop_start;
    unsigned short wait; // steps before resuming
    unsigned short loop_count; // passes left, or an ITEM_LOOP_ value
    struct {
        float degrees[2]; // degrees per step around local x and y
        float distance; // orbit radius
        // maximum radius. negative speed jumps to this radius from below. a
        // larger radius never shrinks
        float limit;
    } orbit;
    float degrees_x;
    float degrees_y;
    float degrees_z;
    // radians per step for item_command_apply_turn_rates
    float turn_rate_x;
    float turn_rate_y;
    float speed; // distance per step along velocity or radially outward
    const struct ItemSteerCommand *steer; // what item_command_steer reads
    // maximum degrees per step toward the target, around local x and around
    // local y
    float steer_limits[3];
    unsigned short steer_steps; // counted from the last start of steering
    // the first steering step aimed ahead for lack of a target
    unsigned char steer_ahead;
    // unit to orbit and point index on that unit, or ITEM_ORBIT_AIM_POSITION
    unsigned char orbit_aim[2];
    unsigned char snap; // set to move to the target at once
    char pad_e1a[2];
    unsigned char target_kind; // an ItemTargetKind
    // sound commands select by surface kind or ITEM_TARGET_SURFACE_UNIT
    unsigned char target_surface;
    unsigned char target_index; // a unit, or a stage's ContactPoint
    unsigned char hit_count;
    unsigned char hits[ITEM_HITS]; // the characters hit, or UNITS
    // spin in degrees around y, x and z. each step applies part_degrees then
    // adds part_rates. positive rates stop at part_degrees_most and negative
    // rates at part_degrees_least
    float part_degrees[3];
    float part_rates[3];
    float part_degrees_most;
    float part_degrees_least;
    unsigned char random; // item_command_random's last draw
    unsigned char bounces; // bounce count
    // an ItemPushRule. a new move sets it to ITEM_PUSHED_IF_LISTED
    unsigned char push_rule;
    char pad_e63[13];
    // item_unit_rehang restores the following fields after
    // item_unit_hang_placed or for ITEM_CARRIER_ANY
    unsigned char hang_kept;
    unsigned char hang_carrier;
    unsigned char hang_part; // or ITEM_CARRIER_PART_NONE
    char pad_e73;
    float hang_position[3]; // in the space of the carrier's part
    float hang_degrees[3];
    char pad_e8c[4];
};

extern struct ItemState item_states[ITEM_RECORDS];

#ifdef __cplusplus
// make unit, an item unit, current. the caller sets item_current_index
inline void item_unit_make_current(Unit *unit)
{
    item_current_unit = unit;
    unsigned char record = unit->record;
    item_current_record = record;
    item_current_info = &item_infos[record];
    item_current_state = &item_states[record];
}
#endif

#endif

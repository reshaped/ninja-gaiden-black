#ifndef ITEM_SCRIPT_FLOW_H
#define ITEM_SCRIPT_FLOW_H
#include "item/script/script.h"

// ItemStepTestCommand.compare
enum ItemStepCompare {
    ITEM_STEPS_FEWER, // move_steps < count
    ITEM_STEPS_REACHED // move_steps >= count
};

// ITEM_COMMAND_TEST_STEPS
struct ItemStepTestCommand {
    unsigned short code;
    unsigned short compare; // an ItemStepCompare
    unsigned short count; // zero always requests the move
    unsigned short move;
};

// ITEM_COMMAND_TEST_OWNER_TOUCH
struct ItemOwnerTouchTestCommand {
    unsigned short code;
    unsigned short untouched; // require contact for 0, no contact for 1
    unsigned short move;
    char pad_6[2];
};

// ITEM_COMMAND_TEST_CARRIER_MOVE
struct ItemCarrierMoveTestCommand {
    unsigned short code;
    unsigned short carrier_move;
    unsigned short move;
    char pad_6[2];
};

// ITEM_COMMAND_ARRIVE_WITH_SOUND
struct ItemArriveSoundCommand {
    unsigned short code;
    unsigned short move;
    unsigned short quiet; // nonzero to play nothing
    char pad_6[2];
    int sound;
};

// ITEM_COMMAND_LOOP_END
struct ItemLoopEndCommand {
    unsigned short code;
    unsigned short counted; // 1 decrements loop_count
};

enum ItemLoopBreakMode {
    ITEM_BREAK_NOW,
    ITEM_BREAK_FAR, // at least distance from the target
    ITEM_BREAK_NEAR, // at most distance from the target
    ITEM_BREAK_CONTACTS // contact with any selected target kind
};

// for ITEM_BREAK_CONTACTS, each nonzero field selects a target kind
struct ItemLoopBreakCommand {
    unsigned short code;
    unsigned short mode; // an ItemLoopBreakMode
    union {
        short distance; // in hundredths
        unsigned short stage_points;
    };
    unsigned short characters;
    unsigned short unit_points;
    unsigned short items;
};

// ItemDistanceTestCommand.compare
enum ItemDistanceCompare {
    ITEM_DISTANCE_NEARER, // closer to the origin than length
    ITEM_DISTANCE_FARTHER
};

// ITEM_COMMAND_TEST_DISTANCE
struct ItemDistanceTestCommand {
    unsigned short code;
    unsigned short compare; // an ItemDistanceCompare
    float length;
    unsigned short move;
    char pad_a[2];
};

// ITEM_COMMAND_SKIP_BLOCK's value
enum ItemBlockMark {
    ITEM_BLOCK_END,
    ITEM_BLOCK_SKIP // resume after the next ITEM_BLOCK_END
};

// ITEM_COMMAND_IF
struct ItemIfCommand {
    unsigned short code;
    unsigned short kind; // an ItemTestKind
    unsigned short mode; // an ItemTestMode, or the kind's own
    unsigned short first; // first operand
    unsigned short second;
    unsigned short third;
};

enum ItemTestMode { ITEM_IF_FALSE, ITEM_IF_TRUE };

// ITEM_TEST_SERIAL's modes. any other passes for an even serial
enum ItemSerialMode {
    ITEM_SERIAL_IS, // serial is first
    ITEM_SERIAL_IS_NOT,
    ITEM_SERIAL_ODD
};

// the test selects how to interpret the three operands in ItemIfCommand
enum ItemTestKind {
    // always pass. also ends a skipped block
    ITEM_TEST_ALWAYS,
    ITEM_TEST_NEVER, // fails in any mode
    // compare carrier family with first and kind with second. a missing carrier
    // fails both modes
    ITEM_TEST_CARRIER,
    // require an item carrier of category first. ITEM_IF_FALSE also accepts
    // that category, as well as non-item carriers. a missing carrier fails both
    // modes
    ITEM_TEST_CARRIER_CATEGORY,
    ITEM_TEST_MOVE, // current move equals first
    ITEM_TEST_SERIAL, // compare serial using ItemSerialMode
    ITEM_TEST_STEER_AIMED, // steering has an aim point
    ITEM_TEST_TOUCHING, // target is a stage or unit point
    // require a character as the nearest target. first enables points on units
    // and the stage, second enables characters and third enables items
    ITEM_TEST_NEAREST_CHARACTER,
    ITEM_TEST_HITS, // hit_count >= first
    ITEM_TEST_MOVE_SUBCLASS, // its move_subclass is set
    ITEM_TEST_CARRIER_IN_HOLD, // its carrier is a character in a hold
    // on multiples of first, pass half the time. zero counts as one. ignore
    // mode
    ITEM_TEST_RANDOM_STEP,
    // the original owner must have item ID 'first' in a slot
    ITEM_TEST_OWNER_CARRIES,
    ITEM_TEST_RANDOM, // last random result equals first
    // require point contact and a step of 0.02 or less. ignore mode
    ITEM_TEST_TOUCHING_STILL,
    ITEM_TEST_DIFFICULTY, // the difficulty is first
    ITEM_TEST_PLAYER_NEAR, // distance limit is second in hundredths
    // require a bounce before checking distance in either mode
    ITEM_TEST_BOUNCED_PLAYER_NEAR,
    ITEM_TEST_IN_VOLUME, // it is in VOLUME_WATER or VOLUME_SPLASH
    ITEM_TEST_STRUCK_BY_ITEM, // hit by the item ID in first
    // hit by an item in category first
    ITEM_TEST_STRUCK_BY_CATEGORY,
    // compare moves as in ITEM_TEST_MOVE, but reject modes other than
    // ITEM_IF_TRUE and ITEM_IF_FALSE
    ITEM_TEST_MOVE_TWO_MODES,
    // require a dry item and a target other than CHAR_HYUDO, CHAR_HYU_R or
    // CHAR_HYU_L. a stage target mistakenly uses the contact point index as a
    // unit index. ignore mode
    ITEM_TEST_DRY_AND_TARGET_NOT_HYUDO,
    // true requires a character as the nearest target, zero hits and permission
    // to attach. false passes whenever the search does not select a character
    ITEM_TEST_TARGET_CHARACTER,
    // require move 0x10 on the first bow in the original owner's slots
    ITEM_TEST_OWNER_BOW_IN_MOVE_10,
    // require a character target, a CHAR_RYU carrier and a tallied player parry
    ITEM_TEST_PLAYER_PARRIES,
    ITEM_TEST_DIFFICULTY_AT_LEAST // difficulty >= first
};

// passing a test requests the move in the command

int item_command_test_distance(struct ItemDistanceTestCommand **at);
int item_command_test_steps(struct ItemStepTestCommand **at);
// check whether the owner's strike touches a character in MOVE_SUBCLASS_STRUCK
int item_command_test_owner_touch(struct ItemOwnerTouchTestCommand **at);
void item_command_test_carrier_move(struct ItemCarrierMoveTestCommand **at);
// request move value at least 0.01 away from the nearest VOLUME_ITEM_SCRIPT.
// fail if none exists
void item_command_test_off_volume(struct ItemValueCommand **at);

// if the previous step ended within ItemState.speed of the target, snap to it,
// request the move, end the script and return 0
int item_command_arrive(struct ItemValueCommand **at);
int item_command_arrive_with_sound(struct ItemArriveSoundCommand **at);

// repeat value times or ITEM_LOOP_FOREVER. a nested loop replaces the outer
// loop
void item_command_loop_start(struct ItemValueCommand **at);
void item_command_loop_end(struct ItemLoopEndCommand **at);
// finish this pass before leaving the loop if the break condition holds
void item_command_loop_break(struct ItemLoopBreakCommand **at);

void item_command_skip_block(unsigned short **at);
// on failure resume after the next ITEM_TEST_ALWAYS
void item_command_if(struct ItemIfCommand **at);
// draw a random number below value (at most 0xff). zero yields zero
void item_command_random(struct ItemValueCommand **at);

#endif

// in UNIT_STRIKES each move starts at the first matching entry other than
// STRIKE_JOINED. STRIKE_END closes that strike and MOVE_NONE ends the table
#ifndef CHARACTER_STRIKE_H
#define CHARACTER_STRIKE_H

#define STRIKE_END 0
// fallback move when the strike finds no target
#define STRIKE_CHAIN 1
// STRIKE_JOINED entries follow the initial strike before any tests. each
// completed chain advances one stage
#define STRIKE_JOINED 2
// first target test
#define STRIKE_TESTS 3

// the first successful test selects the move.
//
// directions allow 45 degrees on either side of a body axis measured from the
// MOVE_CLASS_ALOFT origin. x and z tests ignore height. HALF checks only the
// side of the unit. NEAR accepts horizontal distances up to the test's reach.
// FAR requires more than half the strike's reach
#define STRIKE_TEST_ANY STRIKE_TESTS
#define STRIKE_TEST_PLUS_Z 4
#define STRIKE_TEST_MINUS_Z 5
#define STRIKE_TEST_NEAR_PLUS_X 6
#define STRIKE_TEST_NEAR_MINUS_X 7
#define STRIKE_TEST_PLUS_Y 8
#define STRIKE_TEST_MINUS_Y 9
#define STRIKE_TEST_NEAR 10
#define STRIKE_TEST_FAR 11
// these three tests require a character and use its previous move class
#define STRIKE_TEST_NEAR_KEPT_ON_REST 12 // in MOVE_CLASS_KEPT_ON_REST
// on the ground with no health, TRAIT_WAIT_FOR_HIT and no TRAIT_NO_DEFEAT
#define STRIKE_TEST_NEAR_NO_HEALTH 13
// grounded with TRAIT_WAIT_FOR_HIT and a wall behind it. skip a target
// in ACTION_SKIP_WALL_TEST or MOVE_SUBCLASS_STRUCK
#define STRIKE_TEST_NEAR_WALLED 15
#define STRIKE_TEST_FAR_PLUS_Z 16
#define STRIKE_TEST_FAR_MINUS_Z 17
#define STRIKE_TEST_FAR_PLUS_X 18
#define STRIKE_TEST_FAR_MINUS_X 19
#define STRIKE_TEST_HALF_PLUS_Z 20
#define STRIKE_TEST_HALF_MINUS_Z 21
#define STRIKE_TEST_HALF_PLUS_X 22
#define STRIKE_TEST_HALF_MINUS_X 23
#define STRIKE_TEST_FAR_HALF_PLUS_Z 24
#define STRIKE_TEST_FAR_HALF_MINUS_Z 25
#define STRIKE_TEST_FAR_HALF_PLUS_X 26
#define STRIKE_TEST_FAR_HALF_MINUS_X 27
// ground class with a slope of at most 60 degrees last step
#define STRIKE_TEST_LEVEL_HALF_PLUS_X 28
#define STRIKE_TEST_LEVEL_HALF_MINUS_X 29
// use the specified angle instead of 45 degrees
#define STRIKE_TEST_ANGLE_PLUS_Z 30
#define STRIKE_TEST_ANGLE_MINUS_Z 31
#define STRIKE_TEST_ANGLE_PLUS_X 32
#define STRIKE_TEST_ANGLE_MINUS_X 33
#define STRIKE_TEST_ANGLE_PLUS_Y 34
#define STRIKE_TEST_ANGLE_MINUS_Y 35

// keep the existing target and skip the search
#define STRIKE_TOUCH_KEPT 0x80
#define STRIKE_TOUCH_KIND 0x7f

enum StrikeKind {
    STRIKE_KIND_RYU_OVERRIDE = 1,
    STRIKE_KIND_SYURI_MARK = 0x18,
    STRIKE_KIND_ARIO_NO_EFFECT_FAST = 0x5e,
    STRIKE_KIND_UFO = 0x61,
    STRIKE_KIND_ARIO_NO_EFFECT_DELAYED = 0x67,
    STRIKE_KIND_STRUCK_AHEAD = 0x96,
    STRIKE_KIND_NONE = 0x97,
};

// projectile names follow the player's item table. ordinals count strikes
// within an item class. ITEM_SYURI starts with STRIKE_KIND_SYURI_MARK
//
// @hack type: adding these to StrikeKind changes the generated code for
// trail_blade_ribbon_queue
#define STRIKE_KIND_SYURI_SECOND 0x19
#define STRIKE_KIND_SYURI_THIRD 0x1a
#define STRIKE_KIND_SYURI_FOURTH 0x1b
#define STRIKE_KIND_FU_SYURI_FIRST 0x1d
#define STRIKE_KIND_FU_SYURI_SECOND 0x1e
#define STRIKE_KIND_SPARK_00 0x21
#define STRIKE_KIND_TM_TOGEA 0x2c
#define STRIKE_KIND_CV_MAG 0x2d
#define STRIKE_KIND_HYOGA_1 0x42
#define STRIKE_KIND_BEAM_01 0x60
#define STRIKE_KIND_BEAM_02 0x6c

struct Strike {
    char pad_0[2];
    unsigned char kind; // STRIKE_ record type
    char pad_3;
    unsigned short angle; // for a STRIKE_TEST_ANGLE_
    // attacking move, or the next move for STRIKE_CHAIN and tests
    unsigned short move;
    unsigned char strike_kind;
    // targeting mode. STRIKE_TOUCH_KEPT applies it to the existing target. a
    // successful test changes the mode only when it starts a different move
    unsigned char touch;
    char pad_a[2];
    // maximum range. zero means unlimited except in NEAR tests, where zero is
    // literal
    float reach;
    // for forward targets, angular tolerance in eighths of a turn. otherwise
    // the distance penalty per half turn away from the stick heading, as a
    // fraction of reach
    float spread;
    // multiplier for damage from the held item
    float scale;
};

// look up the character's strike or its carrier's in STATE_NOW or STATE_BEFORE.
// advance one STRIKE_JOINED stage per completed chain and stop at the last
// stage.
//
// count is the one-based stage number. goes_on becomes zero when more chains
// have ended than there are joined stages. both outputs are optional.
//
// return null without writing for a missing strike or a STATE_BEFORE query with
// a hit pending last step
Strike *unit_strike(unsigned short index, int *goes_on, int *count,
                    int previous);
// previous strike kind or STRIKE_KIND_NONE
int unit_strike_kind(unsigned short index);
// unit_strike's *goes_on for STATE_NOW, or 0 for no strike
int unit_strike_goes_on(unsigned short index);

#endif

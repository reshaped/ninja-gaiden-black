// decision program state and history for one character
#ifndef CHARACTER_DECISION_BLOCK_H
#define CHARACTER_DECISION_BLOCK_H

#include "ai/decision.h"
#include "ai/staged_program.h"
#include "character/snapshot.h"
#include "math/vector.h"

#define MOVE_COUNTS 8
#define RECENT_MOVES 16

struct RecentMove {
    unsigned short move;
    unsigned short steps; // steps until the next move starts
};

struct DecisionBlock {
    unsigned char mode; // always DECISION_MODE_RUN
    char started; // 1 once the program has run
    // set after the first run since DECISION_VARIABLE_GROUP changed
    unsigned char settled;
    // a foe must run without DECISION_COMMAND_LEVEL_WAIT before it can signal
    // the start of the level
    unsigned char level_ready;
    // current area in the group's route graph, or ROUTE_NONE
    unsigned char area;
    // set when aim clears, reset at program end. unread
    unsigned char aim_reset;
    // set by DECISION_COMMAND_RAISE for one step. group_any_raised reads it
    unsigned char raised;
    char pad_7;
    const unsigned char *latch; // command latched last step
    unsigned short variables[DECISION_VARIABLES];
    unsigned short target; // DECISION_CODE_TARGET, always player 0
    unsigned short other; // unit index for DECISION_CODE_OTHER
    char pad_2a[6];
    // next waypoint from DECISION_COMMAND_ROUTE_TOWARD. use the destination
    // itself if group_route_toward finds no route
    Vector route_point;
    // last position inside a route area. if the unit starts outside all areas,
    // use formation point 0 or fall back to start_point
    Vector area_point;
    DecisionSite sites[DECISION_SITES];
    DecisionValue values[DECISION_VALUES];
    StagedProgram staged;
    CharacterSnapshot snapshot;
    RecentMove recent_moves[RECENT_MOVES]; // newest first

    // last hit on this unit that counted toward the attacker's streak
    unsigned short struck_streak; // includes this hit
    unsigned short struck_owner; // attacker's unit index
    unsigned short struck_move;
    unsigned short struck_item_class;
    unsigned short unk_528; // cleared but never read
    char pad_52a[2];
    // highest KEYED_STRUCK_RATE for hits at zero health. scales the money drop
    float struck_rate;

    Vector start_point; // position at last restart
    Vector last_point; // position one step ago
    // last direction in MOVE_CLASS_GROUND or MOVE_CLASS_KEPT_ON_REST. unread
    Vector last_direction;
    Vector ground_normal; // last support normal while able to act
    Vector rest_normal; // most recent support normal
    Vector rest_point; // last point of support
    // sampled when looking for support outside MOVE_CLASS_GROUND and
    // MOVE_CLASS_KEPT_ON_REST
    Vector last_travel; // smoothed_travel
    Vector last_across; // x axis of body space
    Vector wall_normal; // last wall the column touched
    // highest point since leaving the ground or MOVE_CLASS_KEPT_ON_REST
    Vector highest_point;
    // fallback position for unit_drop_to_rest. the unit could act here and
    // touched neither a wall nor a ceiling
    Vector standing_point;
    // root_offset at the start of the motion. the surface rule selects axes
    // from the change since then
    Vector rule_offset;
    // RULE_KIND_MOVE_COUNT selects a counter to increment on move start. each
    // saturates at 0xff
    unsigned char move_counts[MOVE_COUNTS];
    // charge bonus for Ryu's next qualifying hit (streak.cpp)
    unsigned char streak_bonus;
    char pad_5f9[7];
};

#endif

// character_states[unit->record] persists between steps. angles use
// math/angle.h units. step counters saturate at 0xffff unless noted
#ifndef CHARACTER_STATE_H
#define CHARACTER_STATE_H

struct CharacterState;

#ifdef __cplusplus
#include "ai/aim.h"
#include "character/blow.h"
#include "character/decision_block.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/touch.h"
#include "input/pad.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "unit/unit.h"

// a chain runs while this character or a hanging dependent holds a striking
// item
struct ChainCounts {
    // transitions into UNIT_MOTION_HELD
    unsigned char turns;
    unsigned char started;
    unsigned char ended;
    unsigned char chained; // chain in progress
    // last attacker or the carrier of its item. resets to UNITS at chain end
    unsigned char last_attacker;
    unsigned char contacts; // CONTACT_SELF count
};

#define EDGE_HISTORY 3 // steps, newest first

// nearest qualifying ledge or brink (collision/column_rest.h)
struct EdgeHistoryEntry {
    // the column can rest on this ledge or cross this brink
    unsigned char found;
    // the nearest edge pushes back within 1/16 turn. brinks count only when
    // blocked. independent of found
    unsigned char pushes_back;
    // clear path over a brink that pushes back within 1/8 turn. excludes face
    // groups 1, 2, 0x1e and 0x1f
    unsigned char clear_above;
    // set with clear_above when the far face is in GROUP_BRINK_BEYOND
    unsigned char brink_group_beyond;
    char pad_4[0xc];
    // column coordinates. for a ledge on the far side of a brink, measure y
    // relative to the brink
    Vector point;
};

// attacker found by current_hit_by_find, directly or through a carried item
struct HitBy {
    unsigned char found;
    // struck part encoded by LINKED_PART, or UNIT_WHOLE
    unsigned char part;
    unsigned short index; // UNITS for none
    Unit *unit;
};

// maximum probe distance and result for a miss or skipped probe.
// TRAIT_HEADROOM_SHORT limits the overhead probe to 2.0 world units
#define PROBE_NOTHING 5.0F

// stage probes store surface words from collision/mesh.h or zero
struct Surroundings {
    unsigned char found; // on a supporting surface
    // TRAIT_GROUND_FROM_REST requires both upright headings to pass. for each,
    // the angular distances to heading and heading_limit must total at most
    // 7/16 turn
    unsigned char heading_in_range;
    // ground fields initialized for a resting TRAIT_GROUND_FROM_REST unit
    unsigned char ground_probed;
    // contact on a GROUP_KIND_PASSED_OVER face
    unsigned char on_passed_over;
    // supporting object and part. UNIT_NONE and UNIT_WHOLE for the stage
    unsigned char rest_unit;
    unsigned char rest_part;
    unsigned short rest_face;
    // surface below with at most 60 degrees of tilt
    unsigned short level_ground_face;
    unsigned short ground_face; // surface below at any tilt
    unsigned short ahead_face;
    char pad_e[2];
    int tilt; // angle between normal and vertical
    // uphill heading in body space aligned with the surface
    int heading;
    // input heading in the same space for TRAIT_GROUND_FROM_REST
    int heading_limit;
    // height above each face, or PROBE_NOTHING. TRAIT_GROUND_PROBE enables the
    // probes. a resting TRAIT_GROUND_FROM_REST unit assumes zero height on
    // level ground and when moving from level to steep support. otherwise start
    // one unit along the support normal
    float level_ground_height;
    float ground_height;
    float ahead_distance; // distance to the surface ahead
    // overhead clearance for airborne pushes, stick thrusts and holds.
    // PROBE_NOTHING otherwise
    float headroom;
    float unk_2c; // always zero, unread
    Vector normal; // support normal
    // normal of the edge that lifts the unit highest, or the support normal
    Vector rest_normal;
    Vector rest_point;
    Vector level_ground_normal;
    Vector ground_normal;
    Vector ahead_normal; // straight up if clear
};

enum CharacterDefeat {
    DEFEAT_NONE,
    DEFEAT_BEGUN, // UNIT_ROUTINE_DEFEAT_EFFECT has started
    DEFEAT_TIMED, // fading until defeat_deadline
    DEFEAT_OVER // drop items if still out of health
};

// thresholds for defeat_ready_steps and defeat_aloft_entries
#define DEFEAT_READY_STEPS 75
#define DEFEAT_ALOFT_LIMIT 3

// dealt flags record the target's reaction. ACTION_SILENT_PARRY sets none
#define DEALT_TOOK 0x1 // hit without a parry
// parried, except by ACTION_SILENT_PARRY
#define DEALT_PARRIED 0x2
#define DEALT_MOVE 0x4 // DEALT_TOOK triggered a move

// classify contact normals by angle from vertical. up through 60 degrees, down
// past 120 degrees, level in between. level normals also flag the nearest body
// axis
#define NORMAL_UP 0x20
#define NORMAL_DOWN 0x10
#define NORMAL_LEVEL 0x40
#define NORMAL_MINUS_Z 0x1
#define NORMAL_PLUS_Z 0x2
#define NORMAL_MINUS_X 0x4
#define NORMAL_PLUS_X 0x8
#define CONTACT_NORMAL_HISTORY 3 // steps

// decision or staged program supplies input through stand_in
#define PAD_STAND_IN PAD_PORTS

// RULE_KIND_STANCE_AND_OFFSET byte_a selects a stance before the hit.
// a strike can cancel a guard unless the rule forces it
#define STANCE_RULE_DEFAULT 0
#define STANCE_RULE_USE_11 1
#define STANCE_RULE_TENFOLD 2
#define STANCE_RULE_GUARD 3
#define STANCE_RULE_BEFORE_CHAIN 4
#define STANCE_RULE_CHAIN_OPEN 5
#define STANCE_RULE_CHAIN_CONTINUE 6
#define STANCE_RULE_USE_GUARD_FALLBACK 7
// use the opening stance while the strike can continue
#define STANCE_RULE_OUTSIDE_CHAIN_GAP 8
#define STANCE_RULE_FIRST_THEN_CHAIN 9 // open, then continue
#define STANCE_RULE_POST_CHAIN_GUARD 10 // guard window after the chain ends
#define STANCE_RULE_GUARD_IF_HELD 11
#define STANCE_RULE_GUARD_OR_FALLBACK 12
#define STANCE_RULE_FORCE_GUARD 13 // ignore the guard break flag
// ignore HIT_LEVEL_BREAKS_CHAIN_CONTINUE
#define STANCE_RULE_FORCE_CHAIN_CONTINUE 14
// Ryu uses this during ACTION_ADVANCE_GUARD_INPUT and the parry that follows
#define STANCE_RULE_BY_COMPONENT 15

// byte_b selects the offsets to apply to the position
#define POSITION_NO_OFFSET 0
// apply axes_offset and drop_offset to the unit position (unit/place.h)
#define POSITION_APPLY_OFFSETS 1

// CHAR_S_KOT takes precedence when both are in play
#define KOTEI_PLACED 1 // CHAR_KOTEI alone
#define KOTEI_S_KOT_PLACED 2 // CHAR_S_KOT

#define STREAK_MOST 999 // hit limit
#define STREAK_STEPS 100 // steps to land another damaging hit

struct CharacterState {
    unsigned char pad; // controller port or PAD_STAND_IN
    bool enabled; // false disables input
    // zero disables input queries
    unsigned char input_on;
    unsigned char kotei; // KOTEI_ or 0
    // KOTEI_PLACED replaces ACTION_IDLE with ACTION_PLACED
    unsigned char action;
    // current action until a motion event or rule selects the next one
    unsigned char action_next;
    // RULE_KIND_STANCE_AND_OFFSET supplies both bytes. a missing rule leaves
    // them at zero
    unsigned char blow_stance_rule;
    unsigned char position_mode;
    unsigned char view_mode; // ViewMode for stick heading
    unsigned char move_restart; // restart the current move
    // move_continued marks a transition to the successor. move_started marks an
    // explicit move request
    unsigned char move_continued;
    unsigned char move_started;
    // a rule snapped the unit to a part. skip that part's motion this step
    unsigned char part_shifted;
    unsigned char move_timed; // 1 while move_timed_steps counts
    // the strike continues into another chain
    unsigned char strike_continued;
    unsigned char program_mark; // tested by character programs
    unsigned char move_repeats; // consecutive restarts
    unsigned char unk_11; // always zero, unread
    // part driving movement, or MOVE_PART_NONE
    unsigned char move_part;
    // first RULE_KIND_PART for probes and reactions, default zero
    unsigned char rule_part;
    unsigned short previous_move;
    // RULE_KIND_MOVE from a hit reaction, or MOVE_NONE. available to transition
    // programs
    unsigned short rule_move;
    // CONTACT_SELF can apply hold damage deferred by the last hit reaction
    float loss_carried;
    char pad_1c[4];
    Vector rule_part_point; // local position of rule_part
    Vector smoothed_travel; // smoothed displacement per step
    Vector body_up; // target up vector for the body
    Vector heading_up; // up vector of heading_space
    // POSITION_APPLY_OFFSETS adds both offsets to the local position.
    // axes_offset negates the components of root_offset - rule_offset
    // selected by the surface rule
    Vector axes_offset;
    // y records the downward push from an overhang, less any subsequent
    // downward motion
    Vector drop_offset;
    // unit matrix rotated by RULE_KIND_BODY_TURN
    Matrix body_space;
    Matrix body_space_inverse;
    // body space aligned with heading_up for measuring headings
    Matrix heading_space;
    Matrix heading_space_inverse;
    // STRIKE_KIND_STRUCK_AHEAD redirects targeting to struck_from
    // until struck_ahead_steps expires
    unsigned char struck_ahead;
    unsigned char unk_181; // always zero, unread
    unsigned short struck_ahead_steps; // remaining duration
    char pad_184[0xc];
    Vector struck_from; // the striker's position
    Matrix struck_from_matrix; // the striker's matrices[0]
    unsigned short move_steps; // the steps since the move's motion started
    unsigned short class_steps; // since the move class changed
    unsigned short action_steps; // since action changed
    // steps in UNIT_MOTION_HELD. wraps from 0xffff to 0
    unsigned short motion_held_steps;
    unsigned short blow_steps; // since the unit last took a blow
    // consecutive steps in which defeat can advance. DEFEAT_READY_STEPS
    // triggers defeat
    unsigned short defeat_ready_steps;
    unsigned short defeat_steps; // since the defeat began
    // earliest action_steps for a transition to end the action, or 0
    unsigned short rule_action_steps;
    unsigned short enabled_steps;
    unsigned short menu_done_steps; // since the last menu closed
    unsigned short move_timed_steps;
    // steps since start_move. part motion takes effect after step 1
    unsigned short start_steps;
    // each counter runs only while its condition holds
    unsigned short chain_open_steps; // a chain is under way
    unsigned short chain_closed_steps; // chains have started, and all ended
    // like chain_open_steps but survives motion changes
    unsigned short chain_open_steps_kept;
    unsigned short chain_idle_steps; // no chain is under way
    ChainCounts chain;
    // ACTION_COUNT_DOWN_AIM sets this on finding a zero countdown.
    // DECISION_COMMAND_ACTION_COUNTDOWN_END also sets it. starting a move
    // clears it
    unsigned char action_countdown_over;
    char pad_207;
    // remaining ACTION_COUNT_DOWN_AIM moves. ACTION_START_AIM initializes this
    // from aim.period
    unsigned short action_countdown;
    unsigned short unk_20a; // always zero, unread
    unsigned char defeat; // a CharacterDefeat
    char pad_20d;
    // times the unit entered MOVE_CLASS_ALOFT at zero health while defeat was
    // delayed. at DEFEAT_ALOFT_LIMIT, begin defeat as soon as possible
    unsigned short defeat_aloft_entries;
    unsigned short defeat_deadline; // end of DEFEAT_TIMED in defeat_steps
    char pad_212[0xe];
    // hang_carry moved the unit last step
    unsigned char hang_carried;
    char pad_221[0xf];
    // attachment point on the carrier's part at the last update
    Vector hang_point;
    Matrix hang_matrix;
    Matrix hang_carry;
    Surroundings surroundings;
    unsigned char wall_met; // column touched a wall
    unsigned char wall_unit; // the wall's object, or UNIT_NONE for the stage
    char pad_352[0xe];
    Vector wall_normal; // straight up if wall_met is clear
    HoldTarget hold_target;
    unsigned char unused_transition; // reset to zero and tested by a transition
    char pad_3a1[0xf];
    // only character_state_reset writes snap_point, away_direction and
    // toward_point
    Vector snap_point; // destination for ACTION_SNAP_TO_POINT
    Vector unk_3c0; // nothing reads it
    // SURFACE_RULE_Z_FROM_AWAY points the z axis opposite this vector
    Vector away_direction;
    unsigned char water_below;
    unsigned char water_below_copy;
    // deep water at the airborne probe 4.5 units below
    unsigned char water_far_below;
    // STICK_QUARTER_ last sampled by current_axes_stick
    unsigned char stick_quarter;
    // depth below the surface along water_up
    float water_distance;
    char pad_3e8[8];
    Vector water_up; // water surface up vector
    // only certain slope and jump actions set this transition flag.
    // ACTION_CARRY_JUMP inherits it from the previous move
    unsigned char slope_or_jump;
    unsigned char toward_point_set; // nothing sets it to 1
    unsigned char unk_402; // always zero, unread
    char pad_403;
    // air turns and angled jumps carry this count into the next move
    unsigned short carried_moves;
    // each angled jump saves its heading and starting stick angle.
    // PAD_STAND_IN has no stick angle (move_begin.cpp)
    unsigned short angled_jump_moves;
    int carried_heading;
    int carried_stick_angle;
    // the character can face or jump toward this point if toward_point_set
    Vector toward_point;
    Vector unk_420; // nothing reads it
    unsigned char contact_normals[CONTACT_NORMAL_HISTORY]; // NORMAL_ flags
    char pad_433[0xd];
    EdgeHistoryEntry ledges[EDGE_HISTORY];
    EdgeHistoryEntry brinks[EDGE_HISTORY];
    unsigned char partner_set; // 1 once partner names a unit
    char pad_501;
    // the unit this one last hung from, held, was held by, or was struck by
    unsigned short partner;
    char pad_504[0xc];
    Touch touch;
    Aim aim;
    // face_point sets the turn target and goal sets the destination. a decision
    // program that supplies no replacement clears the corresponding _set flag
    // unless _kept is set
    unsigned char face_point_set;
    unsigned char face_point_kept;
    char pad_572[2];
    // radians per step toward face_point in ACTION_HANG_TURN
    float face_turn_speed;
    char pad_578[8];
    Vector face_point;
    unsigned char goal_set;
    unsigned char goal_kept;
    char pad_592[2];
    int heading; // facing in heading_space
    char pad_598[8];
    Vector goal;
    Vector direction; // unit facing vector
    Vector pull; // last velocity toward goal
    Vector velocity;
    // previous step's action displacement excluding surface pull
    Vector action_travel;
    // DEALT_ flags since the last explicit move start or release by a partner
    unsigned char dealt;
    // reaction and target of the last hit. move_started resets these to
    // ACTION_NONE and null but preserves dealt_index
    unsigned char dealt_action;
    unsigned char dealt_index;
    char pad_5f3;
    Unit *dealt_unit;
    HitBy hit_by;
    Contact contact;
    // streaks count damaging hits before the timer expires
    unsigned char streak_on;
    char pad_60d;
    unsigned short streak; // capped at STREAK_MOST
    unsigned short streak_steps; // time left to land another hit
    unsigned short streak_index; // the unit struck last
    Unit *streak_unit;
    MoveItems items; // items in hand order
    char pad_632[0xe];
    Blow blow;
    Hold hold;
    Hang hang;
    LinkedUnits linked;
    StickView stick;
    char pad_798[8];
    PadStandIn stand_in;
    DecisionBlock decision;
};

extern CharacterState character_states[CHARACTERS];

// return the character for a unit index, or null if it lacks a character record
//
// @hack link: replacing __forceinline with inline changes the code in
// unit_item_answer, unit_sense and other callers

// requires 0 <= index < UNITS
__forceinline Unit *character_at(int index)
{
    if (units[index].family != UNIT_CHARACTER ||
        units[index].record >= CHARACTERS) {
        return 0;
    }
    return &units[index];
}

__forceinline Unit *character_in_range(unsigned short index)
{
    if (index < UNITS) {
        return character_at(index);
    }
    return 0;
}

// @hack spelling: early returns instead of character_in_range in
// unit_restart_at and current_links_and_tallies_update
__forceinline Unit *character_in_range_early(unsigned short index)
{
    if (index >= UNITS) {
        return 0;
    }
    if (units[index].family != UNIT_CHARACTER ||
        units[index].record >= CHARACTERS) {
        return 0;
    }
    return &units[index];
}

// character_in_range for an index that may be negative
//
// @hack spelling: duplicate the character_at checks instead of calling it
__forceinline Unit *character_in_range_signed(int index)
{
    if (index < 0 || index >= UNITS) {
        return 0;
    }
    if (units[index].family != UNIT_CHARACTER ||
        units[index].record >= CHARACTERS) {
        return 0;
    }
    return &units[index];
}

// increment without wrapping past 0xffff
inline void count_step(unsigned short *count)
{
    if (*count < 0xffff) {
        ++*count;
    }
}

inline void chain_counts_reset(ChainCounts *counts)
{
    counts->turns = 0;
    counts->started = 0;
    counts->ended = 0;
    counts->chained = 0;
    counts->last_attacker = UNITS;
    counts->contacts = 0;
}

#endif

#endif

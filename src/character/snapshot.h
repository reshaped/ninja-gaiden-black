// state from the previous step
#ifndef CHARACTER_SNAPSHOT_H
#define CHARACTER_SNAPSHOT_H

#include "character/input.h"
#include "math/matrix.h"
#include "math/vector.h"

// histories run newest first
#define SNAPSHOT_HISTORY 2

// unit_sense takes the snapshot at step start unless noted. unit_ fields come
// from Unit. other names follow CharacterState, with chain_ended standing for
// chain.ended
struct CharacterSnapshot {
    unsigned char action;
    unsigned char action_next;
    unsigned char blow_stance_rule;
    unsigned char position_mode;
    unsigned char blow_pending;
    unsigned char unit_held_end_state;
    unsigned char dealt;
    unsigned char dealt_index;
    unsigned char unit_motion_request; // saved at step end
    unsigned char move_repeats;
    unsigned char move_part;
    unsigned char surroundings_found;
    unsigned char hold_target_kept; // saved at step end
    unsigned char hold_state;
    // add one to the chapter tally next step unless a move cancels the count
    unsigned char pad_drop_to_count;
    unsigned char unit_motion_state; // saved by current_chain_counts_update
    unsigned char chain_started;
    unsigned char chain_ended;
    unsigned char chain_chained;
    unsigned char chain_contacts;
    unsigned short move_steps;
    unsigned short class_steps;
    int surface_tilt; // surroundings.tilt
    char pad_1c[4];
    Vector action_travel;
    Vector smoothed_travel;
    Vector rule_part_point;
    Vector heading_up;
    Vector rest_point; // surroundings.rest_point
    Vector ground_normal; // decision.ground_normal
    Vector hold_target_point; // saved at step end
    Vector unit_point; // positions[0]
    Matrix unit_matrix; // matrices[0]
    StickView stick;
    unsigned char goal_set[SNAPSHOT_HISTORY];
    // current_actions_keep records these before choosing a move
    unsigned char previous_action[SNAPSHOT_HISTORY];
    unsigned char previous_action_next[SNAPSHOT_HISTORY];
    unsigned short previous_class_steps[SNAPSHOT_HISTORY];
    char pad_f6[0xa];
};

#endif

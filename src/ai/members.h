#ifndef AI_MEMBERS_H
#define AI_MEMBERS_H

#include "character/state.h"
#include "unit/unit.h"

// null if index doesn't name a character with a state
inline DecisionBlock *decision_block_of(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    return &character_states[unit->record].decision;
}

// setters return 1 on success or 0 if the character has no decision block

// set DECISION_VARIABLE_GROUP and clear settled
int decision_group_variable_set(unsigned short index, unsigned char value);
// use code as the formation's base point and clear its offset
int decision_formation_reset(unsigned short index, unsigned char code);
// set the formation offset in the given DECISION_SPACE_
int decision_formation_set(unsigned short index, const float *offset,
                           unsigned char space);
// facing uses the same operations with DECISION_SPACE_BASE
int decision_face_reset(unsigned short index, unsigned char code);
int decision_face_set(unsigned short index, const float *offset);

// level_ready, or 0 if there is no decision block
int decision_level_ready_of(unsigned short index);

#endif

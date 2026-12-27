// current character during a gameplay pass
#ifndef CHARACTER_CURRENT_H
#define CHARACTER_CURRENT_H

#ifdef __cplusplus
#include "character/state.h"
#include "unit/unit.h"
#endif

struct CharacterInfo;
struct CharacterState;
struct Unit;

#ifdef __cplusplus
extern "C" {
#endif
// a failed lookup clears current_unit and leaves the other three globals
// unchanged
extern struct Unit *current_unit;
extern unsigned short current_index;
extern struct CharacterInfo *current_info;
extern struct CharacterState *current_state;
#ifdef __cplusplus
}

// transition_choose sets this to the controller port or PAD_STAND_IN before
// running input tests
extern short current_pad;

// set and return current_unit, or null for an invalid character. the caller
// sets current_index, current_info and current_state
//
// @hack spelling: repeat the checks instead of calling character_in_range
inline Unit *current_unit_set(unsigned short index)
{
    if (index >= UNITS || units[index].family != UNIT_CHARACTER ||
        units[index].record >= CHARACTERS) {
        current_unit = 0;
        return 0;
    }
    current_unit = &units[index];
    return &units[index];
}
#endif

#endif

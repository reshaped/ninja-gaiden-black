// hanging units, units with TRAIT_NO_REST and ACTION_INACTIVE keep the previous
// step's surroundings
#ifndef CHARACTER_SURROUNDINGS_H
#define CHARACTER_SURROUNDINGS_H

// refresh the current unit's spaces, move parts, surroundings and hold target.
// clear direction and items
void current_step_begin(void);
// for a skipped action step, refresh spaces and move parts, clear direction and
// items and center the stick
void current_step_reset(void);
// derive move_part, rule_part and rule_part_point from the move and its rules
void current_move_parts_set(void);
// for MOVE_CLASS_GROUND and MOVE_CLASS_KEPT_ON_REST, try unit_column_rest if
// support is missing and record any contact in surroundings
void current_rest_find(void);

// TRAIT_WATER_PROBE records water within 1.0 unit below the character. require
// at least 2.5 units of depth unless underwater last step. airborne units also
// set water_far_below for deep water within 4.5 units. reset stick_quarter to
// STICK_QUARTER_REST
void current_water_below_find(void);

#endif

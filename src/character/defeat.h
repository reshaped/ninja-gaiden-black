// defeat ends with item drops at DEFEAT_OVER. queries return zero for invalid
// characters
#ifndef CHARACTER_DEFEAT_H
#define CHARACTER_DEFEAT_H

struct Unit;

#define DEFEAT_EFFECT_VARIANT 0 // selected by unit kind
#define DEFEAT_EFFECT_STEPS 80

// clear health and enter every remaining stage at once. this drops the items
// but only starts the defeat effect and the fade, which end in later steps
void unit_defeat_finish(unsigned short index);
// a character can be removed after DEFEAT_OVER once its routines finish or
// defeat_steps reaches 600. spending 600 steps in an action that empties health
// also permits removal
int unit_is_spent(unsigned short index);
// true once defeat starts
int unit_in_defeat(Unit *unit);
// true only in DEFEAT_NONE
int unit_undefeated(Unit *unit);
// enter DEFEAT_TIMED with a deadline this many steps away. leave timed or
// completed defeats alone. return the state for a valid character, otherwise
// the supplied unit pointer
void *unit_defeat_end_in(Unit *unit, int steps);
// require zero health and either MOVE_CLASS_KEPT_ON_REST, a health-clearing
// action or a hold. ignore holds during the two HOLD_EXEMPT_SLOT moves
int unit_held_still(Unit *unit);

#endif

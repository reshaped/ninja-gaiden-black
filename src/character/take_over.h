// RULE_KIND_HUNG_MOVE and RULE_KIND_RELEASED_MOVE can let a character inherit
// its carrier's movement
#ifndef CHARACTER_TAKE_OVER_H
#define CHARACTER_TAKE_OVER_H

struct Unit;

// enter move in MOVE_SUBCLASS_HUNG. copy class, motion, action and counters
// from the source character instead of looking them up by move
void current_take_over(Unit *from, unsigned short move);
// equip the items from the source character's hand
void current_items_take_from(Unit *unit);

#endif

#ifndef CONTACT_PUSH_H
#define CONTACT_PUSH_H

struct Unit;

#define WEIGHT_FIXED 0xffff // immovable

// separate overlapping push marks and record the contact on both units.
// carriers and their passengers ignore each other. a push stays horizontal
// unless both units have to move vertically to keep one afloat
void contact_push_pass(void);
// each unit's share of the push equals its neighbour's weight divided by their
// combined weight. zero weight takes the full push. fixed units and units
// without files stay put. a higher-index movable unit may still overlap a fixed
// neighbour
unsigned short unit_weight(Unit *unit);

#endif

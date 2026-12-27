// ahead means the z axis of heading_space rotated by heading about y
#ifndef CHARACTER_TARGETS_H
#define CHARACTER_TARGETS_H

// write a unit vector toward the nearest enemy within range and spread.
// skip neutral, defeated and inactive units. turning increases the distance
// penalty up to double for an enemy behind you. return 0 without writing
// if none qualifies
int current_target_ahead(float *way, int heading, float range, int spread);
// find the nearest object with RULE_NEAREST_AHEAD within horizontal range and
// angular spread. write three floats from the unit to the object. return 0
// without writing if none qualifies
int current_nearest_object_ahead(float *offset, int heading, float range,
                                 int spread);
// whether this step pairs the current unit with index (contact/contact.h)
int current_paired_with(unsigned short index);
// test whether the character at index targets this unit or one hanging from it.
// return 0 if this unit is itself hanging
int unit_touch_reaches_current(unsigned short index);

#endif

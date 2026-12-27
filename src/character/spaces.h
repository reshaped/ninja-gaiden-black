// body_space includes the rotation from body turn rules. heading_space is the
// frame for measuring headings
#ifndef CHARACTER_SPACES_H
#define CHARACTER_SPACES_H

struct Unit;

// build body_space from the unit matrix. align its y axis with heading_up to
// obtain heading_space. ignore non-characters
void unit_spaces_update(Unit *unit);

#endif

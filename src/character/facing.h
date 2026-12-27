#ifndef CHARACTER_FACING_H
#define CHARACTER_FACING_H

// derive body_up, heading_up, view_mode and both spaces after probing the
// surroundings
void current_axes_set(void);
// update facing after computing the stick and both spaces. a holder can
// override facing and set the goal. a hit that launches the unit uses an
// undefined direction if blow_level_direction fails
void current_face_by_action(void);
// on a motion request, track the strike target, aim at the player, keep the aim
// or clear it, depending on the action. without one, an action that tracks a
// strike target still moves the aim to it
void current_aim_start(void);

// select the character and update its look target. candidates include nearby
// characters, visible items or objects and the player. an invalid index only
// clears current_unit
void unit_look_target_choose(unsigned short index);

#endif

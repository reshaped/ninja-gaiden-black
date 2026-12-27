#ifndef CHARACTER_RESET_H
#define CHARACTER_RESET_H

struct Aim;
struct Blow;
struct Hold;
struct PadStandIn;
struct Surroundings;

// reset the character and its pad at the unit's current position
void unit_state_restart(unsigned short index);
// remove this unit from all other characters' partner, strike target and hold
// references
void unit_states_forget(unsigned short index);
// reset all points to the origin until unit_state_restart sets the actual
// position. record 0 uses a controller, others a stand-in
void character_state_reset(unsigned short record);
// reset to the inactive state. unit indices become UNITS, except rest_unit,
// which becomes UNIT_NONE
void surroundings_reset(Surroundings *surroundings);
void aim_reset(Aim *aim);
void blow_reset(Blow *blow);
void hold_reset(Hold *hold);
void pad_stand_in_reset(PadStandIn *stand_in);

#endif

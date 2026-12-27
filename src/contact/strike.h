// test attack shapes against hitboxes once per step
#ifndef CONTACT_STRIKE_H
#define CONTACT_STRIKE_H

// count down invulnerability before testing hits. ignore allies and strikes
// blocked by the stage or another object
//
// invulnerable characters still record strikes and pairs. only vulnerable
// characters record the first new hit in struck_by[0]
void contact_strike_pass(void);

// keep the longer of the current and requested invulnerability timers
void player_invulnerable_steps_raise(unsigned int steps);
// check the active character's invulnerable flag and timer. this check ignores
// player_control
bool character_info_is_invulnerable(unsigned char index);

#endif

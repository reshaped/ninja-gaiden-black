// the hit zones: parts 0 to 2 of an object, each with a count of hits that
// strikes wear down. a zone is spent at 0 hits or fewer, and which zones are
// spent decides the object's move. one set of zones serves every object
#ifndef OBJECT_HIT_ZONES_H
#define OBJECT_HIT_ZONES_H

struct ContactStrike;
struct Unit;

#define HIT_ZONES 3

// transition_on_hit and hit_zones_step accept the same item moves
#define OBJECT_EX_SYURI_HIT_MOVE 5
#define OBJECT_CATEGORY_18_HIT_MOVE 12

// move 1 refills all zones. keep the current move if the player is outside the
// box or there is no new strike. otherwise subtract hits from the struck zone
// and return the move for the resulting set of spent zones
//
// spent zones still take damage. below -128 the hit count wraps back to a
// positive value and the zone is active again
unsigned char hit_zones_step(int index);
// return the first qualifying new strike or null. a strike is new if its slot
// was empty or named a different striker two steps ago. require an item
// accepted by TRANSITION_HIT_STRIKE, unattached or attached to the player. the
// player's own carrier does not affect this test
ContactStrike *object_new_strike(Unit *unit);
// whether the player stands in the hit zones' box, which lies at a fixed place
// in the unit's space
int player_in_object_box(Unit *unit);

#endif

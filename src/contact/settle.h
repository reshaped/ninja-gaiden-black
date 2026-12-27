// separate units from stage geometry and objects, then place characters on the
// ground
#ifndef CONTACT_SETTLE_H
#define CONTACT_SETTLE_H
#include "collision/query.h"
#include "math/vector.h"
#include "unit/unit.h"

// unchecked. the twelfth mark writes past the trail
#define MARK_TRAIL_MARKS 8
#define MARK_TRAIL_PLACES 2

// sphere sweeps start at a saved position to catch obstacles between steps
struct MarkTrail {
    // the game indexes this as [age][mark]. age 0 is newest. the older sample
    // aliases the newest sample two marks ahead
    Vector places[MARK_TRAIL_MARKS][MARK_TRAIL_PLACES];
    unsigned char marks; // previous run length
    unsigned char counts[MARK_TRAIL_MARKS]; // samples per mark
    char pad_109[3];
};
extern MarkTrail mark_trails[UNITS];
// clear after teleporting a unit to avoid sweeping from its old position
inline void mark_trail_clear(unsigned char index)
{
    unsigned char *counts = mark_trails[index].counts;
    for (int i = 0; i < MARK_TRAIL_MARKS; i++) {
        counts[i] = 0;
    }
}

// scratch space shared with collision/push_out.h. the next sphere probe
// overwrites these hits. a push scales the normal by penetration depth
extern Vector touch_points[QUERY_HITS];
extern Vector touch_normals[QUERY_HITS];
extern float touch_depths[QUERY_HITS];
extern unsigned short touch_surfaces[QUERY_HITS];

// record a point per contact and a pair per object. only spheres and segments
// work here. a capsule or box ends the run early
//
// attached objects and items excluded by item_unit_is_pushed_out still stop at
// obstacles during a sweep. sweeps can even hit objects attached to the moving
// unit
//
// carried units share displacement with their carrier. if a character carries a
// non-item and both have marks, the unit with the lower index can receive its
// own push twice. the pass ends with a ground check of every character, settled
// or not
void contact_settle_pass(void);
// only characters with a settle list qualify. for characters that can act,
// unit_column_rest places them on the supporting face. record the face, a
// contact point and an object pair if applicable. otherwise probe from 1 above
// to 5 below without moving the character
//
// stage_met and unit_met flag the surfaces found. both stay clear in
// MOVE_CLASS_ALOFT or when the character hangs from its carrier
void unit_place_at_rest(unsigned char index);
// update active character parts in world coordinates. changes the current
// matrix
void unit_part_points_update(Unit *unit);

#endif

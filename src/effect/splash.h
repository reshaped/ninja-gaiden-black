// units in water: the splashes, rings and drops they make as they go in and
// out, wade and swim
#ifndef EFFECT_SPLASH_H
#define EFFECT_SPLASH_H

struct Unit;

// the character kinds that unit_water_points has a list for, from 0 up
#define WATER_POINT_KINDS 0x53

// by character kind, the indices in Unit.points of its water points, those that
// touch water. -1 ends a list. a kind with none makes no splashes
extern short *unit_water_points[WATER_POINT_KINDS];

// a character's water record tracks the last volume and the cooldown for each
// point. ground splashes and rings wait for the cooldown. unit_splashes_step
// and unit_wake_ripples both decrement it, halving the wait when both run every
// step
//
// characters without a record and kinds at or above WATER_POINT_KINDS are
// skipped

// record each water point's volume so a submerged point won't trigger an entry
// splash. unit_splashes_step probes 0.05 units below each point, so a point
// just above the surface can still splash
void unit_water_points_sync(Unit *unit);
// splash when a water point crosses between VOLUME_PLAIN and VOLUME_WATER or
// moves near the ground in VOLUME_WATER or VOLUME_SPLASH. faster entries make
// bigger splashes. play at most one sound per call
void unit_splashes_step(Unit *unit);
// start a ring over each water point of unit near the top of VOLUME_WATER, the
// larger the faster unit moves. it starts none while a volume other than a
// VOLUME_PLAIN lies 1 above unit's position
void unit_wake_ripples(Unit *unit);

// splash, with a ring and a sound, if unit's last move took its position into
// VOLUME_WATER or VOLUME_SPLASH from outside both
void unit_water_entry_emit(Unit *unit);

// for visible units within 30 of the camera, request EFFECT_UNIT_IN_WATER for
// undefeated characters with water points and EFFECT_WATER_ENTRY for shuriken
// or arrows in flight. skip requests while a scene plays with scene_clock at 0
void units_near_camera_splash(void);

#endif

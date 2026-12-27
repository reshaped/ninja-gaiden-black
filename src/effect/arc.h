// arcs: jagged bands drawn round a unit, each for at most a second, and the 15
// sources that start them
#ifndef EFFECT_ARC_H
#define EFFECT_ARC_H

#include "math/vector.h"

struct Unit;

// a source that ends turns the emissive colour of its unit's lit materials
// black. arc_source_set, arc_sources_step and unit_marks_scatter can leave the
// current matrix changed

// free every arc and source. it returns 1
int arcs_reset(void);
// on == 1 starts a source for this unit and kind or updates its strength and
// duration. a new source needs one of 15 slots. time counts steps, with -1 for
// no limit. higher strength starts arcs more often. use 1 to 9, or 10 for
// EFFECT_LIT_ARCS only. other kinds can divide by zero at 10.
//
// EFFECT_LIT_ARCS and EFFECT_SHOCK_ARCS follow the bodies of CHAR_RYU and
// CHAR_UNAGI only. EFFECT_LIT_ARCS also flickers a light for 600 steps.
// EFFECT_UNAGI_ARCS surrounds any unit. EFFECT_ITEM_ARCS spans a box in the
// unit's CONTACT_LIST_STRIKE marks if one exists.
//
// other values of on end the source without reading strength
void arc_source_set(int kind, Unit *unit, unsigned char on, short *strength,
                    int time);
// step the sources unless world_paused is 1. each ends with its time or unit
void arc_sources_step(void);
// queue the arc bands and subtract a frame of life unless world_paused is set.
// mark each unit in unit_used_by_effects. on units other than CHAR_RYU or
// CHAR_UNAGI, EFFECT_LIT_ARCS and EFFECT_SHOCK_ARCS skip both drawing and
// ageing. only arcs_reset frees them. leave BLEND_MODE_ALPHA set and return 1
int arcs_queue(void);
// write count random world points and return 1. the second and ninth
// CONTACT_LIST_STRIKE marks form opposite corners of a rectangle in unit space,
// level with the ninth mark. when paused or with fewer than nine marks, return
// 0 without writing points
int unit_marks_scatter(Unit *unit, Vector *points, int count);

#endif

// ground contact, step height and nearby edges for a character's collision
// column
#ifndef COLLISION_COLUMN_REST_H
#define COLLISION_COLUMN_REST_H
#include "math/matrix.h"
#include "math/vector.h"

struct Unit;

struct ColumnRest {
    Vector position; // world space
    // world normal, sometimes averaged across two supporting faces
    Vector normal;
    unsigned short surface; // a surface word (collision/mesh.h)
    unsigned char part; // object part or UNIT_WHOLE for stages
};

// unit_column_rest and column_rest_turned return PROBE_STAGE,
// PROBE_OBJECT(index) or 0 for no support. see collision/probe.h.
//
// ignore GROUP_KIND_PASSED_OVER for support and height tests. a slope steeper
// than a sixth of a turn also gets skipped when the unit stands on gentler
// ground in MOVE_CLASS_GROUND or MOVE_CLASS_KEPT_ON_REST.
//
// a ledge is a reachable edge beside the column. a brink is where the ground
// beneath it ends. RULE_KIND_LEDGE_REACH and RULE_KIND_BRINK_REACH set the
// search distances. a missing rule disables that search

// all outputs are optional and invalid on failure. subtract unit_state_offset
// after applying step lift and edge pushes. a successful unit_ground_fit_point
// replaces the position for CHAR_TANK
//
// unless the subclass is MOVE_SUBCLASS_NO_MOVE or MOVE_SUBCLASS_HUNG, nearby
// edges push the unit away. ledges[0] records the nearest ledge if it supports
// the unit, and brinks[0] the nearest brink if nothing blocks it. a farther
// edge never stands in. calls from contact_task can raise drop_offset.
//
// return 0 immediately for a null unit, a unit without character state or
// ACTION_INACTIVE
int unit_column_rest(Unit *unit, unsigned char *part, Vector *position,
                     Vector *normal, unsigned short *surface);
// align the column with direction and search within 1.25 of point. rest
// includes the lift onto a nearby step. normal comes from the step edge if
// present, otherwise from rest. all pointers are required. a zero return leaves
// rest and normal untouched
int column_rest_turned(ColumnRest *rest, Vector *normal, Unit *unit,
                       const float *point, const Vector *direction);
// for each local point, find the highest upward face within length above or
// below it. only test faces within radius of the matrix origin. each hit sets
// met[i] to 1 and heights[i] to the signed rise (negative below). misses leave
// both untouched. return the hit count. matrix must be aligned.
//
// the probes use the unit of the last column_rest_turned, or of the last
// unit_column_rest or unit_column_edges_keep that got past its early returns.
// call one of them first
int points_ground_heights(const Matrix *matrix, unsigned char *met,
                          float *heights, const Vector *points, int count,
                          float length, float radius);
// record nearby edges even without ground contact. only applies to units with
// TRAIT_LEDGES in MOVE_CLASS_AFLOAT, excluding MOVE_SUBCLASS_NO_MOVE and
// MOVE_SUBCLASS_HUNG
void unit_column_edges_keep(Unit *unit);

#endif

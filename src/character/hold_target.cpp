#include <math.h>
#include "character/current.h"
#include "character/hold.h"
#include "character/move_rules.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/move.h"
#include "collision/edge.h"
#include "collision/probe.h"
#include "collision/query.h"
#include "contact/contact.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "object/object.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

int current_object_near(unsigned short *index, float *point, float *way,
                        int *kept, int object_class);
int current_edge_choose(Vector *point, Vector *way, int *kept, int *first,
                        int *mode, unsigned short *target_unit);
int edge_nearest(unsigned char kind, Vector *point, Vector *way,
                 const Vector *from, int mode);

// edge hits from the search sphere
unsigned char edge_other_kinds[QUERY_HITS]; // opposite face group
Vector edge_other_normals[QUERY_HITS]; // opposite face normal
Vector edge_normals[QUERY_HITS]; // normal of the requested face
Vector edge_points[QUERY_HITS]; // point closest to the center

unsigned char objects_met[QUERY_HITS]; // object hits from current_object_near

static inline void hold_target_clear(HoldTarget *target)
{
    target->found = 0;
    target->kept = 0;
    target->first = 0;
    target->unit = UNIT_NONE;
    target->part = UNIT_WHOLE;
    target->kind = OBJECT_CLASS_NONE;
    target->mode = 0;
    vector_set(&target->point, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&target->way, 0.0F, 1.0F, 0.0F, 0.0F);
}

void current_hold_target_choose(void)
{
    int kept = 0;
    int first = 0;
    unsigned short index = UNIT_NONE;
    int target_kind = OBJECT_CLASS_NONE;
    int mode = 0;
    int found = 0;
    Vector point;
    Vector way;
    unsigned short kind = current_unit->kind;
    if (kind != CHAR_RYU && kind != CHAR_E_RYU) {
        return;
    }
    if (current_object_near(&index, &point.x, &way.x, &kept,
                            OBJECT_CLASS_POLE)) {
        target_kind = OBJECT_CLASS_POLE;
        // @hack redundant: both pole and wire branches repeat the initial zero
        // assignments to first and mode
        first = 0;
        mode = 0;
        found = 1;
    } else if (current_object_near(&index, &point.x, &way.x, &kept,
                                   OBJECT_CLASS_WIRE)) {
        target_kind = OBJECT_CLASS_WIRE;
        first = 0;
        mode = 0;
        found = 1;
    } else if (current_edge_choose(&point, &way, &kept, &first, &mode,
                                   &index)) {
        target_kind = HOLD_TARGET_EDGE;
        found = 1;
    }
    CharacterState *state = current_state;
    hold_target_clear(&state->hold_target);
    state->hold_target.found = found;
    state->hold_target.kept = kept;
    state->hold_target.first = first;
    if (found) {
        state->hold_target.unit = index;
        // @hack redundant: the range check also excludes UNIT_NONE
        if (state->hold_target.unit != UNIT_NONE &&
            state->hold_target.unit < UNITS) {
            state->hold_target.part =
                object_part_nearest(state->hold_target.unit, &point);
        }
        state->hold_target.kind = target_kind;
        state->hold_target.mode = mode;
        vector_copy3(&state->hold_target.point, &point);
        vector_copy3(&state->hold_target.way, &way);
    }
}

// return 1 for contact with the requested object class. on a miss, *index still
// receives the last contact index or zero
int current_paired_object(unsigned short *index, int object_class)
{
    int found = 0;
    unsigned short other = 0;
    unsigned char side = unit_side(current_index);
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (!current_unit->contacts[0].pairs[i].used) {
            continue;
        }
        other = current_unit->contacts[0].pairs[i].other;
        if (units[other].family != UNIT_OBJECT && unit_side(other) == side) {
            continue;
        }
        if (object_class == unit_object_class(other)) {
            found = 1;
            break;
        }
    }
    *index = other;
    return found;
}

// search radius while in MOVE_CLASS_HOLD_TARGET
#define OBJECT_SPHERE_RADIUS 0.35F

// prefer an object in contact. MOVE_CLASS_HOLD_TARGET also checks the first
// nearby object, then falls back to the previous target and sets *kept. on
// success write the object's x axis and its closest point. leave point and way
// unchanged on failure
int current_object_near(unsigned short *index, float *point, float *way,
                        int *kept, int object_class)
{
    int target_kept = 0;
    int found = current_paired_object(index, object_class);
    Vector axis;
    if (!found && current_unit->move_class == MOVE_CLASS_HOLD_TARGET) {
        axis.x = current_unit->position[0];
        axis.y = current_unit->position[1];
        axis.z = current_unit->position[2];
        axis.w = OBJECT_SPHERE_RADIUS;
        if (probe_sphere_objects_both_sides(current_unit, UNITS, &axis.x,
                                            objects_met, 0, 0, 0, 0) &&
            object_class == unit_object_class(objects_met[0])) {
            *index = objects_met[0];
            found = 1;
        }
    }
    if (!found && current_unit->move_class == MOVE_CLASS_HOLD_TARGET) {
        CharacterState *state = current_state;
        if (state->hold_target.found &&
            object_class == unit_object_class(state->hold_target.unit)) {
            // @hack redundant: use current_state instead of state to set *index
            *index = current_state->hold_target.unit;
            found = 1;
            target_kept = 1;
        }
    }
    if (found) {
        Unit *other = &units[*index];
        Vector apart;
        apart.x = current_unit->position[0] - other->position[0];
        apart.y = current_unit->position[1] - other->position[1];
        apart.z = current_unit->position[2] - other->position[2];
        floats3_copy(&axis.x, &other->matrices[0]._11);
        vector_normalize(&axis, &axis);
        floats3_copy(way, &axis.x);
        float along = vector_dot_inline(&axis, &apart);
        vector_scale(&axis, &axis, along);
        floats3_add(point, other->position, &axis.x);
    }
    *kept = target_kept;
    return found;
}

// offset the search sphere forward on the ground, and forward and up in the
// air. steep slopes use a larger radius and forward offset
#define EDGE_SPHERE_RADIUS 0.4F
#define EDGE_SPHERE_STEEP_RADIUS 0.6F
#define EDGE_SPHERE_AHEAD 0.5F
#define EDGE_SPHERE_STEEP_AHEAD 1.0F
#define EDGE_SPHERE_ABOVE 0.5F
// slide the retained hold point away from the center along the edge each step
#define KEPT_EDGE_SHIFT 0.01F

// choose the nearer edge. group 2 wins ties and sets *first. fall back to the
// previous edge with *kept set. edges use UNIT_NONE. on a miss write world up
// to *way and clear the remaining outputs
int current_edge_choose(Vector *point, Vector *way, int *kept, int *first,
                        int *mode, unsigned short *target_unit)
{
    Unit *unit = current_unit;
    int found = 0;
    int edge_kept = 0;
    int edge_first = 0;
    int edge_mode = HOLD_EDGE_ALONG_X;
    unsigned short kept_unit = UNIT_NONE;
    int selected;
    Vector sphere;
    Vector points[2];
    Vector ways[2];
    switch (unit->move_class) {
    case MOVE_CLASS_GROUND:
        if (current_state->surroundings.tilt <= ANGLE_TURN / 6) {
            point_set(&sphere, 0.0F, 0.0F, EDGE_SPHERE_AHEAD);
            unit_class_point(&sphere.x, unit, &sphere.x, MOVE_CLASS_GROUND);
            sphere.w = EDGE_SPHERE_RADIUS;
            edge_mode = HOLD_EDGE_AGAINST_X;
        } else {
            point_set(&sphere, 0.0F, 0.0F, EDGE_SPHERE_STEEP_AHEAD);
            unit_class_point(&sphere.x, unit, &sphere.x, MOVE_CLASS_GROUND);
            sphere.w = EDGE_SPHERE_STEEP_RADIUS;
        }
        break;
    case MOVE_CLASS_ALOFT:
        point_set(&sphere, 0.0F, EDGE_SPHERE_ABOVE, EDGE_SPHERE_AHEAD);
        unit_class_point(&sphere.x, unit, &sphere.x, MOVE_CLASS_ALOFT);
        sphere.w = EDGE_SPHERE_RADIUS;
        break;
    default:
        unit_class_point(&sphere.x, unit, 0, MOVE_CLASS_HOLD_TARGET);
        sphere.w = EDGE_SPHERE_RADIUS;
        break;
    }
    int met[2];
    met[0] = edge_nearest(2, &points[0], &ways[0], &sphere, edge_mode);
    met[1] = edge_nearest(1, &points[1], &ways[1], &sphere, edge_mode);
    if (met[0] && met[1]) {
        float distances[2];
        for (int i = 0; i < 2; i++) {
            distances[i] = vector_distance_inline(&points[i], &sphere);
        }
        // @hack spelling: set edge_first before selected for two hits. the
        // single-hit branch reverses the order
        if (distances[0] <= distances[1]) {
            edge_first = 1;
            selected = 0;
        } else {
            selected = 1;
        }
        found = 1;
    } else if (met[0]) {
        selected = 0;
        edge_first = 1;
        found = 1;
    } else if (met[1]) {
        selected = 1;
        found = 1;
    } else if (unit->move_class_before == MOVE_CLASS_HOLD_TARGET &&
               current_state->hold_target.found &&
               current_state->hold_target.kind == HOLD_TARGET_EDGE) {
        selected = 0;
        Vector moved;
        vector_subtract(&moved, &sphere,
                        &current_state->decision.snapshot.hold_target_point);
        float side = -vector_dot(&moved, &current_state->hold_target.way);
        float shift;
        if (0.0F == side) {
            shift = 0.0F;
        } else if (side > 0.0F) {
            shift = KEPT_EDGE_SHIFT;
        } else {
            shift = -KEPT_EDGE_SHIFT;
        }
        vector_scale(&moved, &current_state->hold_target.way, shift);
        vector_add(&moved, &current_state->decision.snapshot.hold_target_point,
                   &moved);
        vector_copy3(&points[0], &moved);
        vector_copy3(&ways[0], &current_state->hold_target.way);
        edge_mode = current_state->hold_target.mode;
        kept_unit = current_state->hold_target.unit;
        found = 1;
        edge_kept = 1;
    }
    if (found) {
        // keep the last hold point when reacquiring an edge after a step
        // without contact
        if (!edge_kept && current_state->decision.snapshot.hold_target_kept) {
            vector_copy3(&points[selected],
                         &current_state->decision.snapshot.hold_target_point);
        }
        vector_copy3(point, &points[selected]);
        vector_normalize(way, &ways[selected]);
        *kept = edge_kept;
        *first = edge_first;
        *mode = edge_mode;
        // stage edges have no unit, so the subtraction never runs
        *target_unit = kept_unit == UNIT_NONE ? UNIT_NONE : kept_unit - 1;
    } else {
        vector_set(point, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(way, 0.0F, 1.0F, 0.0F, 0.0F);
        *kept = 0;
        *first = 0;
        *mode = 0;
        *target_unit = UNIT_NONE;
    }
    return found;
}

// reject nearly parallel or opposite face normals
#define MIN_EDGE_SINE_SQUARED 0.0001F
// maximum deviation from horizontal and the selected body axis
#define EDGE_ANGLE_LIMIT (ANGLE_TURN / 8)

// find the closest edge joining the requested face group to one of the eight
// groups below. reject slopes over 45 degrees. also check the direction
// against the body's +x axis for HOLD_EDGE_ALONG_X or -x for
// HOLD_EDGE_AGAINST_X, allowing 45 degrees either way
//
// write the nearest point and unnormalized edge direction. both outputs are
// optional and unchanged on failure
int edge_nearest(unsigned char kind, Vector *point, Vector *way,
                 const Vector *from, int mode)
{
    int found = 0;
    float nearest_square = 0.0F;
    Vector nearest_point;
    Vector nearest_way;
    int count = probe_sphere_edges(
        from, kind, edge_points, 0, EDGE_OTHER_SIDE_OTHER_KIND, 0, 0,
        edge_normals, 0, edge_other_kinds, edge_other_normals, 0);
    for (int i = 0; i < count; i++) {
        unsigned char other_kind = edge_other_kinds[i];
        if (other_kind != 5 && other_kind != 9 && other_kind != 0xd &&
            other_kind != 0x15 && other_kind != 0x10 && other_kind != 0x11 &&
            other_kind != 0x12 && other_kind != 0x16) {
            continue;
        }
        Vector edge_way;
        vector_cross(&edge_way, &edge_other_normals[i], &edge_normals[i]);
        if (vector_length_squared(&edge_way) <= MIN_EDGE_SINE_SQUARED) {
            continue;
        }
        int tilt = (int)(atan2(length_xz(edge_way.x, edge_way.z), edge_way.y) *
                         RADIANS_TO_ANGLE);
        if (tilt < ANGLE_TURN / 4 - EDGE_ANGLE_LIMIT ||
            tilt > ANGLE_TURN / 4 + EDGE_ANGLE_LIMIT) {
            continue;
        }
        int angle = vector_angle_units(
            (const Vector *)&current_state->body_space._11, &edge_way);
        switch (mode) {
        case HOLD_EDGE_ALONG_X:
            if (angle > EDGE_ANGLE_LIMIT) {
                continue;
            }
            break;
        case HOLD_EDGE_AGAINST_X:
            if (ANGLE_HALF_TURN - angle > EDGE_ANGLE_LIMIT) {
                continue;
            }
        }
        Vector offset;
        offset.x = edge_points[i].x - from->x;
        offset.y = edge_points[i].y - from->y;
        offset.z = edge_points[i].z - from->z;
        float square = vector_dot_inline(&offset, &offset);
        if (!found || square < nearest_square) {
            nearest_square = square;
            vector_copy3(&nearest_point, &edge_points[i]);
            vector_copy3(&nearest_way, &edge_way);
            found = 1;
        }
    }
    if (found) {
        if (point) {
            vector_copy3(point, &nearest_point);
        }
        if (way) {
            vector_copy3(way, &nearest_way);
        }
    }
    return found;
}

// find the ground under an upright column, lift it onto low steps and push it
// away from ledges and drop-offs

#include <math.h>
#include <string.h>
#include "character/actions.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/ground_fit.h"
#include "character/heading.h"
#include "character/passes.h"
#include "character/query.h"
#include "character/rule.h"
#include "character/state.h"
#include "character/move.h"
#include "character/surface.h"
#include "collision/column_rest.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "collision/query.h"
#include "contact/contact.h"
#include "contact/task.h"
#include "math/angle.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "system/task.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// reserve QUERY_HITS faces each for stages and objects
#define GATHERED_FACES (2 * QUERY_HITS)
// a face's open edges, bit k for the edge from corner k to the next
#define FACE_EDGES_ALL 7
#define EDGE_PUSHES (3 * GATHERED_FACES) // one for each edge

// steepest slope that counts as ground
#define GROUND_LEAN (ANGLE_TURN / 6)

// radius and half-height of the resting column
#define REST_COLUMN_SIZE 0.55F

// probe beyond an edge with an upright column and above it with a horizontal
// one. the far side of each is REST_COLUMN_SIZE from the edge
#define EDGE_COLUMN_RADIUS 0.2F
#define EDGE_COLUMN_STEP (REST_COLUMN_SIZE - EDGE_COLUMN_RADIUS)
// how far above a brink the column beyond it reaches
#define BRINK_COLUMN_TOP 1.1F

#define GATHER_RADIUS 1.25F
// wider search for units with TRAIT_LEDGES
#define GATHER_RADIUS_WIDE 2.25F

// match the corner matrix returned by the triangle probe
struct GatheredFace {
    Vector corners[3];
    Vector pad_30; // the probe's fourth row, unread
};

// nearest edge and combined push from every edge in range
struct ColumnEdge {
    Vector push; // world space
    Vector push_in_space; // local space
    // closest point on the edge to the column axis, in local space
    Vector point;
    int surface; // surface word of the adjacent face
    char pad_34[0xc];
};

// results of the probes above and beyond a brink
struct ColumnEdgeMeeting {
    int blocked; // obstacle above the brink
    int met_brink_group; // only the far face belongs to GROUP_BRINK_BEYOND
    // exactly one face belongs to a ledge group and the far one is above the
    // brink
    int crossed_ledge_group;
    float met_height; // height of the far face above the brink
};

GatheredFace gathered_faces_saved[GATHERED_FACES];

unsigned short gathered_surfaces[GATHERED_FACES];

HeldPoint held_point;

// transform local face coordinates into world space
Matrix gathered_space;

Vector world_up;

Matrix gathered_space_saved;

GatheredFace gathered_faces[GATHERED_FACES];

Vector gathered_normals[GATHERED_FACES]; // world space

// an object's part, or UNIT_WHOLE for a stage's face
unsigned char gathered_parts[GATHERED_FACES];

// PROBE_STAGE, or PROBE_OBJECT of the object's index
unsigned char gathered_owners[GATHERED_FACES];

int gathered_face_count;

Vector others_marks[OTHERS_MARKS];

unsigned char gathered_open_edges[GATHERED_FACES]; // FACE_EDGES_ALL's bits

CharacterState character_states[CHARACTERS];

unsigned char gathered_in_use[GATHERED_FACES];

int edge_push_count;

// unit_state_offset for gather_unit, or zero
Vector gather_offset;

int gathered_tilts[GATHERED_FACES]; // tilt from world up

// only faces marked here have valid column_meets_triangle results in the other
// column_face_ arrays
unsigned char column_face_met[GATHERED_FACES];

Unit *gather_unit;

float column_face_distances[GATHERED_FACES];

// local push vectors for all edges in range
Vector edge_pushes[EDGE_PUSHES];

int rest_face; // last face found by column_rest_find, unused

float column_face_depths[GATHERED_FACES];

Vector column_face_directions[GATHERED_FACES];

void edge_histories_mark(Vector *total, const Vector *direction);
void faces_gather_for_class(unsigned char move_class);
void faces_gather_sized(int widen, const Matrix *matrix);
void faces_gather_around(const Matrix *matrix, float radius);
void faces_gather(const float *sphere);
void faces_close_shared_edges(void);
int column_rest_find_recentred(ColumnRest *rest);
int column_rest_find(ColumnRest *rest, Vector *offset);
int column_resting_face(int *face_out, float *lift_out, float *normal_out);
int column_rests_along(const Vector *point, const float *direction);
int column_step_lift(Vector *lift, Vector *normal);
int column_ledge_nearest(ColumnEdge *edge, int *rests, float reach);
int column_rests_ahead(ColumnEdge *edge);
int column_brink_nearest(ColumnEdge *edge, ColumnEdgeMeeting *meeting,
                         float reach);
void segment_point_at_height(Vector *to, const Vector *a, const Vector *b,
                             float y);
float segment_nearest_to_axis(float *out, const float *start, const float *end);
int edge_pushes_combine(float *out, float *out_in_space,
                        const Vector *direction);

// angle from up, 0 to ANGLE_HALF_TURN
static inline int direction_tilt(const float *direction)
{
    return (int)(atan2(length_xz(direction[0], direction[2]), direction[1]) *
                 RADIANS_TO_ANGLE);
}

// horizontal angle from -z, 0 to ANGLE_HALF_TURN
static inline int push_turn_from_back(const Vector *push)
{
    int heading = (int)(atan2(push->x, push->z) * -RADIANS_TO_ANGLE);
    int turn = (short)(-ANGLE_HALF_TURN - heading);
    return ABS(turn);
}

static inline void edge_history_mark(EdgeHistoryEntry *history,
                                     const Vector *point)
{
    history->found = 1;
    floats3_copy(&history->point.x, &point->x);
}

static inline UnitRule *column_rule(int kind)
{
    return unit_rule(gather_unit, UNIT_RULE_KEY(kind, UNIT_RULE_NOW));
}

static inline int face_group_kind(int face)
{
    return gathered_surfaces[face] & SURFACE_GROUP_KIND;
}

// the two pairs of NO_CLEAR groups leave clear_above unset
// @hack type: an enum here changes results_rank_draw in the placeholder build
#define GROUP_NO_CLEAR_1 1
#define GROUP_NO_CLEAR_2 2
#define GROUP_LEDGE_1D 0x1d
#define GROUP_LEDGE_NO_CLEAR_1E 0x1e
#define GROUP_LEDGE_NO_CLEAR_1F 0x1f
#define GROUP_NO_REST_AHEAD 0x20

// @hack link: ordinary inline leaves a call in column_brink_nearest
static __forceinline int face_in_ledge_group(int face)
{
    return face_group_kind(face) == GROUP_LEDGE_1D ||
           face_group_kind(face) == GROUP_LEDGE_NO_CLEAR_1E ||
           face_group_kind(face) == GROUP_LEDGE_NO_CLEAR_1F;
}

// movement of 0.01 or less counts as stationary
#define MOVED_LEAST_SQUARED 0.0001F

int unit_column_rest(Unit *unit, unsigned char *part, Vector *position,
                     Vector *normal, unsigned short *surface)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->action == ACTION_INACTIVE) {
        return 0;
    }
    // compensate for any drop along the unit's local y axis while touching an
    // overhang
    if (unit->move_class != MOVE_CLASS_ALOFT &&
        unit->move_class != MOVE_CLASS_UNDERWATER &&
        state->position_mode == POSITION_APPLY_OFFSETS &&
        task_current == CONTACT_TASK) {
        Vector moved;
        vector_subtract(&moved, &unit->positions[0],
                        &state->decision.last_point);
        if (!(MOVED_LEAST_SQUARED >= vector_length_squared(&moved))) {
            matrix_push(&unit->matrices[0]);
            matrix_invert_rigid();
            matrix_current_transform_direction_in_place(&moved.x);
            matrix_pop(1);
            if (moved.y < 0.0F) {
                for (int i = 0; i < CONTACT_POINTS; i++) {
                    if (!unit->contacts[0].points[i].used) {
                        continue;
                    }
                    int tilt =
                        (int)(atan2(length_xz(
                                        unit->contacts[0].points[i].normal.x,
                                        unit->contacts[0].points[i].normal.z),
                                    unit->contacts[0].points[i].normal.y) *
                              RADIANS_TO_ANGLE);
                    // @hack redundant: tilt is already nonnegative
                    if (ABS(tilt) > ANGLE_TURN / 3) {
                        state->drop_offset.y -= moved.y;
                        break;
                    }
                }
            }
        }
    }
    gather_unit = unit;
    faces_gather_for_class(0);
    if (!gathered_face_count) {
        return 0;
    }
    ColumnRest rest;
    int found = column_rest_find_recentred(&rest);
    if (found) {
        Vector lift;
        if (column_step_lift(&lift, 0)) {
            vector_add(&rest.position, &rest.position, &lift);
        }
        if (unit->move_subclass != MOVE_SUBCLASS_NO_MOVE &&
            unit->move_subclass != MOVE_SUBCLASS_HUNG) {
            edge_histories_mark(&lift, &rest.normal);
            vector_add(&rest.position, &rest.position, &lift);
        }
    }
    // @bug uninitialized: a failed search still copies the unset fields of rest
    // to the outputs. unit_ground_fit_point can still supply a position for
    // CHAR_TANK
    {
        Vector fit;
        if (unit->kind == CHAR_TANK && unit_ground_fit_point(unit, &fit.x)) {
            vector_copy(&rest.position, &fit);
        } else {
            vector_subtract(&rest.position, &rest.position, &gather_offset);
        }
    }
    if (position) {
        vector_copy(position, &rest.position);
    }
    if (normal) {
        vector_copy(normal, &rest.normal);
    }
    if (surface) {
        *surface = rest.surface;
    }
    if (part) {
        *part = rest.part;
    }
    return found;
}

void unit_column_edges_keep(Unit *unit)
{
    if (unit->move_class == MOVE_CLASS_AFLOAT &&
        unit_has_trait(unit, TRAIT_LEDGES) &&
        unit->move_subclass != MOVE_SUBCLASS_NO_MOVE &&
        unit->move_subclass != MOVE_SUBCLASS_HUNG) {
        gather_unit = unit;
        faces_gather_for_class(unit->move_class);
        if (gathered_face_count) {
            edge_histories_mark(0, &world_up);
        }
    }
}

// record the nearest ledge in ledges[0] if it supports the column, and the
// nearest brink in brinks[0] if nothing blocks it. a farther edge never stands
// in. RULE_KIND_LEDGE_REACH and RULE_KIND_BRINK_REACH set the search distances.
// the brink search rotates the faces so direction points up and leaves them
// rotated. total receives the combined push in world space unless null
void edge_histories_mark(Vector *total, const Vector *direction)
{
    CharacterState *state = &character_states[gather_unit->record];
    if (total) {
        vector_set(total, 0.0F, 0.0F, 0.0F, 0.0F);
    }
    ColumnEdge edge;
    float reach;
    UnitRule *rule = column_rule(RULE_KIND_LEDGE_REACH);
    if (rule) {
        reach = rule->float_a;
        if (reach > 0.0F) {
            int rests;
            if (column_ledge_nearest(&edge, &rests, reach)) {
                if (rests) {
                    edge_history_mark(&state->ledges[0], &edge.point);
                }
                if (push_turn_from_back(&edge.push_in_space) <
                    ANGLE_TURN / 16) {
                    state->ledges[0].pushes_back = 1;
                }
                if (total) {
                    vector_add(total, total, &edge.push);
                }
            }
        }
    }
    rule = column_rule(RULE_KIND_BRINK_REACH);
    if (!rule) {
        return;
    }
    reach = rule->float_a;
    if (reach <= 0.0F) {
        return;
    }
    Matrix turn;
    {
        Vector axis;
        float angle;
        axis_rotation_to_direction(&axis, &angle, direction, AXIS_Y,
                                   &gathered_space, 0);
        matrix_base_get(&turn);
        matrix_rotate_axis_radians_to(&turn, &turn, &axis, angle);
    }
    matrix_push(&turn);
    matrix_invert_rigid();
    for (int i = 0; i < gathered_face_count; i++) {
        matrix_apply_points(gathered_faces[i].corners,
                            gathered_faces[i].corners, 3);
    }
    matrix_stack_pop();
    matrix_product(&gathered_space, &turn, &gathered_space);
    ColumnEdgeMeeting meeting;
    if (!column_brink_nearest(&edge, &meeting, reach)) {
        return;
    }
    if (!meeting.blocked) {
        edge_history_mark(&state->brinks[0], &edge.point);
    }
    int turn_from_back = push_turn_from_back(&edge.push_in_space);
    if (turn_from_back < ANGLE_TURN / 16 && meeting.blocked) {
        state->brinks[0].pushes_back = 1;
    }
    if (turn_from_back < ANGLE_TURN / 8) {
        if (!meeting.blocked) {
            int kind = edge.surface & SURFACE_GROUP_KIND;
            if (kind != GROUP_NO_CLEAR_1 && kind != GROUP_LEDGE_NO_CLEAR_1E &&
                kind != GROUP_NO_CLEAR_2 && kind != GROUP_LEDGE_NO_CLEAR_1F) {
                state->brinks[0].clear_above = 1;
                if (meeting.met_brink_group) {
                    state->brinks[0].brink_group_beyond = 1;
                }
            }
        }
        // the face beyond the brink makes it a ledge
        //
        // @bug arithmetic: met_height is relative to the brink, but point.y is
        // relative to the column. the stored height omits the brink's vertical
        // offset
        if (meeting.crossed_ledge_group) {
            edge_history_mark(&state->ledges[0], &edge.point);
            state->ledges[0].point.y = meeting.met_height;
        }
    }
    if (total) {
        vector_add(total, total, &edge.push);
    }
}

// gather faces at the unit position plus gather_offset. use unit_surface_matrix
// for orientation and adjust by the requested move class offset minus the
// current one
void faces_gather_for_class(unsigned char move_class)
{
    Unit *unit = gather_unit;
    __declspec(align(16)) Matrix space;
    unit_surface_matrix(unit, &space, UNIT_RULE_NOW);
    Vector at;
    floats3_copy(&at.x, unit->position);
    Vector offset;
    // @hack type: widen both move classes to unsigned shorts
    unsigned short wanted = move_class;
    unsigned short own = unit->move_class;
    if (wanted == own) {
        vector_set_xyz(&offset, 0.0F, 0.0F, 0.0F);
    } else {
        Vector there;
        UnitRule *rule =
            unit_rule_for_class(unit, RULE_KIND_CLASS_OFFSET, wanted);
        if (rule) {
            vector_set_xyz(&there, rule->float_a, rule->float_b, rule->float_c);
        } else {
            vector_set_xyz(&there, 0.0F, 0.0F, 0.0F);
        }
        Vector here;
        rule = unit_rule_for_class(unit, RULE_KIND_CLASS_OFFSET, own);
        if (rule) {
            vector_set_xyz(&here, rule->float_a, rule->float_b, rule->float_c);
        } else {
            vector_set_xyz(&here, 0.0F, 0.0F, 0.0F);
        }
        vector_subtract(&offset, &there, &here);
    }
    // this copy of unit_state_offset clears gather_offset when no offset
    // applies
    if (unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        CharacterState *state = &character_states[unit->record];
        const int &position_mode = state->position_mode;
        if (position_mode == POSITION_APPLY_OFFSETS) {
            Vector sum;
            const Vector *const &second = &state->drop_offset;
            vector_set_xyz(&sum, state->axes_offset.x + second->x,
                           state->axes_offset.y + state->drop_offset.y,
                           state->axes_offset.z + state->drop_offset.z);
            point_transform(&gather_offset.x, &sum.x, &unit->matrices[0]);
            vector_add(&at, &at, &gather_offset);
        } else {
            vector_set(&gather_offset, 0.0F, 0.0F, 0.0F, 0.0F);
        }
    } else {
        vector_set(&gather_offset, 0.0F, 0.0F, 0.0F, 0.0F);
    }
    matrix_stack_push();
    matrix_load(&space);
    floats3_copy(&matrix_current.m[12], &at.x);
    // @hack spelling: unlike matrix_translate_inline, accumulate y products
    // first
    const Vector *by = &offset;
    float *m = matrix_current.m;
    m[12] = m[4] * by->y + m[8] * by->z + m[0] * by->x + m[12];
    m[13] = m[5] * by->y + m[9] * by->z + m[1] * by->x + m[13];
    m[14] = m[6] * by->y + m[10] * by->z + m[2] * by->x + m[14];
    matrix_current_get(&space);
    matrix_pop(1);
    faces_gather_sized(1, &space);
}

// use GATHER_RADIUS_WIDE only when widen is set and the unit allows it
void faces_gather_sized(int widen, const Matrix *matrix)
{
    float radius = GATHER_RADIUS;
    if (widen) {
        Unit *unit = gather_unit;
        if (unit_has_trait(unit, TRAIT_LEDGES)) {
            CharacterState *state = &character_states[unit->record];
            if (!ACTION_COLUMN_ALONG_HEADING_UP(state->action)) {
                radius = GATHER_RADIUS_WIDE;
            }
        }
    }
    faces_gather_around(matrix, radius);
}

// gather faces within radius of the matrix origin and convert to local space
void faces_gather_around(const Matrix *matrix, float radius)
{
    gathered_face_count = 0;
    matrix_copy(&gathered_space, matrix);
    Vector sphere;
    vector_set(&sphere, matrix->m[12], matrix->m[13], matrix->m[14], radius);
    faces_gather(&sphere.x);
    int count = gathered_face_count;
    if (!count) {
        return;
    }
    for (int i = 0; i < count; i++) {
        gathered_in_use[i] = 0;
        gathered_open_edges[i] = 0;
        if (face_group_kind(i) != GROUP_KIND_PASSED_OVER) {
            gathered_in_use[i] = 1;
            gathered_open_edges[i] = FACE_EDGES_ALL;
        }
    }
    for (int i = 0; i < count; i++) {
        triangle_normal(&gathered_normals[i], gathered_faces[i].corners);
        gathered_tilts[i] = direction_tilt(&gathered_normals[i].x);
    }
    faces_close_shared_edges();
    matrix_push(&gathered_space);
    matrix_invert_rigid();
    for (int i = 0; i < count; i++) {
        matrix_apply_points(gathered_faces[i].corners,
                            gathered_faces[i].corners, 3);
    }
    matrix_stack_pop();
}

// append intersecting faces in world space, stage faces first
void faces_gather(const float *sphere)
{
    int stage_count = 0;
    const float **argument = &sphere;
    const float *point;
    if (*argument) {
        point = *argument;
    } else {
        point = 0;
    }
    int start = gathered_face_count;
    stage_count = probe_sphere_stage_triangles(
        gather_unit, point, 0, 0, 0, &gathered_surfaces[start],
        (Matrix *)&gathered_faces[start]);
    int end = start + stage_count;
    if (start < end) {
        for (int i = start; i < end; i++) {
            gathered_owners[i] = PROBE_STAGE;
            gathered_parts[i] = UNIT_WHOLE;
        }
    } else if (!stage_count) {
        point = sphere;
    }
    int object_count;
    // @hack redundant: the object probe runs exactly once
    for (int pass = 0; pass < 1; ++pass) {
        object_count = probe_sphere_objects_triangles(
            gather_unit, UNITS, point, &gathered_owners[end],
            &gathered_parts[end], 0, 0, 0, &gathered_surfaces[end],
            (Matrix *)&gathered_faces[end]);
    }
    int last = end + object_count;
    for (int i = end; i < last; i++) {
        gathered_owners[i] = PROBE_OBJECT(gathered_owners[i]);
    }
    gathered_face_count = last;
}

#define CORNERS_SAME(a, b) ((a).x == (b).x && (a).y == (b).y && (a).z == (b).z)

// when standing on ground, ignore faces too steep to stand on. close shared
// edges between ground faces and between steep faces whose normals differ by at
// most a sixth of a turn
void faces_close_shared_edges(void)
{
    if (gather_unit->move_class == MOVE_CLASS_GROUND ||
        gather_unit->move_class == MOVE_CLASS_KEPT_ON_REST) {
        CharacterState *state = &character_states[gather_unit->record];
        if ((int)(atan2(length_xz(state->decision.ground_normal.x,
                                  state->decision.ground_normal.z),
                        state->decision.ground_normal.y) *
                  RADIANS_TO_ANGLE) <= GROUND_LEAN) {
            for (int i = 0; i < gathered_face_count; i++) {
                if (gathered_in_use[i] && gathered_tilts[i] > GROUND_LEAN) {
                    gathered_in_use[i] = 0;
                }
            }
        }
    }
    for (int a = 0; a < gathered_face_count; a++) {
        if (!gathered_in_use[a]) {
            continue;
        }
        for (int b = 0; b < a; b++) {
            if (!gathered_in_use[b]) {
#ifdef NGB_ARM64
                continue;
#else
                goto next;
#endif
            }
            int ground_a = gathered_tilts[a] <= GROUND_LEAN;
            int ground_b = gathered_tilts[b] <= GROUND_LEAN;
            if (!(ground_a && ground_b)) {
                if (ground_a || ground_b) {
                    goto next;
                }
                if (vector_angle_units(&gathered_normals[a],
                                       &gathered_normals[b]) > ANGLE_TURN / 6) {
                    goto next;
                }
            }
            // shared edges run in opposite directions on adjacent faces
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) {
                    if (CORNERS_SAME(gathered_faces[a].corners[i],
                                     gathered_faces[b].corners[j]) &&
                        CORNERS_SAME(gathered_faces[a].corners[(i + 1) % 3],
                                     gathered_faces[b].corners[(j + 2) % 3])) {
                        gathered_open_edges[a] &= ~(1 << i);
                        gathered_open_edges[b] &= ~(1 << (j + 2) % 3);
                        goto next;
                    }
                }
            }
        next:;
        }
    }
}

// move the local origin to the resting point
int column_rest_find_recentred(ColumnRest *rest)
{
    Vector offset;
    int found = column_rest_find(rest, &offset);
    if (!found) {
        return 0;
    }
    for (int i = 0; i < gathered_face_count; i++) {
        GatheredFace *face = &gathered_faces[i];
        face->corners[0].x -= offset.x;
        face->corners[0].y -= offset.y;
        face->corners[0].z -= offset.z;
        face->corners[1].x -= offset.x;
        face->corners[1].y -= offset.y;
        face->corners[1].z -= offset.z;
        face->corners[2].x -= offset.x;
        face->corners[2].y -= offset.y;
        face->corners[2].z -= offset.z;
    }
    matrix_push(&gathered_space);
    matrix_translate(&offset.x);
    matrix_current_get(&gathered_space);
    matrix_stack_pop();
    return found;
}

// the column must also rest when aligned with the face normal. return the face
// owner and write the local lift to offset. on failure return 0 and leave the
// outputs unchanged
int column_rest_find(ColumnRest *rest, Vector *offset)
{
    int owner = 0;
    int face;
    Vector lift;
    Vector normal;
    if (column_resting_face(&face, &lift.x, &normal.x) &&
        column_rests_along(&lift, &normal.x)) {
        ColumnRest found;
        rest_face = face;
        matrix_push(&gathered_space);
        matrix_transform_point(&matrix_current, &found.position.x, &lift.x);
        matrix_pop(1);
        vector_copy(&found.normal, &normal);
        found.surface = gathered_surfaces[face];
        found.part = gathered_parts[face];
        owner = gathered_owners[face];
        if (owner) {
            *rest = found;
            vector_copy(offset, &lift);
        }
    }
    return owner;
}

// a face crossing the axis takes priority over side contact
#define HOLDS_NONE 0
#define HOLDS_AXIS 1
#define HOLDS_SIDE 2

// minimum rise above the supporting plane for a corner to affect the normal
#define CORNER_RISE_LEAST 0.01F

// maximum angle between the face normal and column axis
#define HOLDING_LEAN (ANGLE_TURN * 2 / 9)

// choose the highest face under the axis, falling back to a pair of side
// contacts. return 1 on success or 0 for no support. optional outputs give the
// face index, lift along local y (four floats) and world normal (three floats)
int column_resting_face(int *face_out, float *lift_out, float *normal_out)
{
    Vector direction;
    Vector normal;
    Vector up;
    float best_depth = 0.0F;
    float best_distance = 0.0F;
    int best = 0;
    int result = 0;
    int best_holds = HOLDS_NONE;
    int i;
    Vector *n;
    up.x = 0.0F;
    up.y = 1.0F;
    up.z = 0.0F;
    up.w = 0.0F;
    if (gathered_face_count <= 0) {
        goto done;
    }
    for (i = 0; i < gathered_face_count; i++) {
        column_face_met[i] = 0;
        if (gathered_in_use[i]) {
            triangle_normal(&normal, gathered_faces[i].corners);
            // @hack spelling: the tilt calculations here and below square z
            // before x. the alternative puts x first
            if ((int)(atan2(sqrt(normal.z * normal.z + normal.x * normal.x),
                            normal.y) *
                      RADIANS_TO_ANGLE) <= HOLDING_LEAN) {
                float column[3];
                column[0] = REST_COLUMN_SIZE;
                column[1] = -REST_COLUMN_SIZE;
                column[2] = REST_COLUMN_SIZE;
                float depth;
                float distance;
                if (column_meets_triangle(
                        &normal.x, &depth, &distance, &direction.x, column,
                        gathered_faces[i].corners, gathered_open_edges[i])) {
                    column_face_met[i] = 1;
                    column_face_depths[i] = depth;
                    column_face_distances[i] = distance;
                    vector_copy3(&column_face_directions[i], &direction);
                    int holds = distance <= 0.0F ? HOLDS_AXIS : HOLDS_SIDE;
                    if (best_holds != HOLDS_NONE) {
                        if (!(best_holds == HOLDS_SIDE
                                  ? holds == HOLDS_AXIS ||
                                        (holds == best_holds &&
                                         best_distance > distance)
                                  : best_holds == HOLDS_AXIS &&
                                        holds == best_holds)) {
                            continue;
                        }
                        if (best_holds == HOLDS_AXIS && !(best_depth > depth)) {
                            best_holds = holds;
                            continue;
                        }
                    }
                    best_holds = holds;
                    best_depth = depth;
                    best_distance = distance;
                    best = i;
                }
            }
        }
    }
    if (best_holds != HOLDS_NONE) {
        n = &gathered_normals[best];
        up.x = n->x;
        up.y = n->y;
        up.z = n->z;
    }
    // side contacts must be close enough to the axis and at least an eighth of
    // a turn apart around it. the lower face supports the column
    if (best_holds == HOLDS_SIDE) {
        int found = 0;
        int second = 0;
        for (i = 0; i < gathered_face_count; i++) {
            if (gathered_in_use[i] && column_face_met[i] && best != i) {
                if (column_face_distances[best] + column_face_distances[i] <=
                    REST_COLUMN_SIZE) {
                    if (!found ||
                        column_face_depths[i] > column_face_depths[second]) {
                        Vector *other = &column_face_directions[i];
                        float z = column_face_directions[best].z;
                        float x = column_face_directions[best].x;
                        float cosine =
                            (other->z * column_face_directions[best].z +
                             other->x * column_face_directions[best].x) /
                            (length_xz(other->x, other->z) *
                             sqrt(z * z + x * x));
                        if (!(cosine >= 1.0F)) {
                            if (cosine <= -1.0F ||
                                (int)(acos(cosine) * RADIANS_TO_ANGLE) >=
                                    ANGLE_TURN / 8) {
                                second = i;
                                found = 1;
                            }
                        }
                    }
                }
            }
        }
        if (!found) {
            return 0;
        }
        if (column_face_depths[second] > column_face_depths[best]) {
            n = &gathered_normals[second];
            vector_add(&up, &up, n);
            vector_normalize(&up, &up);
            best = second;
        }
    } else if (best_holds == HOLDS_AXIS) {
        // average the supporting normal with the normal of the face whose
        // corner rises highest above the supporting plane
        float most = 0.0F;
        int found = 0;
        int other = 0;
        triangle_normal(&direction, gathered_faces[best].corners);
        for (i = 0; i < gathered_face_count; i++) {
            if (gathered_in_use[i] && column_face_met[i] && best != i) {
                for (int j = 0; j < 3; j++) {
                    vector_subtract(&normal, &gathered_faces[i].corners[j],
                                    &gathered_faces[best].corners[0]);
                    float dot = vector_dot_inline(&direction, &normal);
                    if (dot > CORNER_RISE_LEAST) {
                        if (!found || dot > most) {
                            most = dot;
                            other = i;
                            found = 1;
                        }
                    }
                }
            }
        }
        if (found) {
            n = &gathered_normals[other];
            vector_add(&up, &up, n);
            vector_normalize(&up, &up);
        }
    }
    if (best_holds != HOLDS_NONE) {
        result = 1;
        if (face_out) {
            *face_out = best;
        }
        if (lift_out) {
            float lift = REST_COLUMN_SIZE - column_face_depths[best];
            lift_out[0] = 0.0F;
            lift_out[1] = lift;
            lift_out[2] = 0.0F;
            lift_out[3] = 0.0F;
        }
        if (normal_out) {
            normal_out[0] = up.x;
            normal_out[1] = up.y;
            normal_out[2] = up.z;
        }
    } else {
        result = 0;
    }
done:
    return result;
}

// test support beside point along a line through gather_unit. point is local
// and direction is in world space. move class 0 and MOVE_CLASS_KEPT_ON_REST
// pass without a test
int column_rests_along(const Vector *point, const float *direction)
{
    if (!gathered_face_count) {
        return 0;
    }
    if (gather_unit->move_class == MOVE_CLASS_GROUND ||
        gather_unit->move_class == MOVE_CLASS_KEPT_ON_REST) {
        return 1;
    }
    matrix_copy(&gathered_space_saved, &gathered_space);
    memcpy(gathered_faces_saved, gathered_faces, sizeof(gathered_faces));
    // local coordinates for direction, unit position and offset to point
    Vector line[3];
    matrix_push(&gathered_space);
    matrix_invert_rigid();
    matrix_current_transform_direction(&line[0].x, direction);
    matrix_current_transform_point(&line[1].x, gather_unit->position);
    matrix_pop(1);
    vector_subtract(&line[2], point, &line[1]);
    Vector foot;
    vector_scale(&foot, &line[0], vector_dot_inline(&line[0], &line[2]));
    foot.x += line[1].x;
    foot.y += line[1].y;
    foot.z += line[1].z;
    __declspec(align(16)) Matrix turned;
    matrix_base_get(&turned);
    matrix_rotate_y_to_direction(&turned, &turned, &line[0]);
    matrix_stack_push();
    matrix_load_at(&turned, &foot.x);
    matrix_invert_rigid();
    for (int i = 0; i < gathered_face_count; i++) {
        matrix_apply_points(gathered_faces[i].corners,
                            gathered_faces[i].corners, 3);
    }
    matrix_pop(1);
    int rests = column_resting_face(0, 0, 0);
    matrix_copy(&gathered_space, &gathered_space_saved);
    memcpy(gathered_faces, gathered_faces_saved, sizeof(gathered_faces));
    return rests;
}

// find the highest lift from an open edge near the foot of the column. the edge
// must face the axis, with some part above the foot and no higher than the top
// of the column. return true on success. lift (world space) and normal are
// optional
int column_step_lift(Vector *lift, Vector *normal)
{
    int result = 0;
    float most = 0.0F;
    if (!gathered_face_count) {
        return 0;
    }
    int lean = (int)(atan2(sqrt(gathered_space.m[6] * gathered_space.m[6] +
                                gathered_space.m[4] * gathered_space.m[4]),
                           gathered_space.m[5]) *
                     RADIANS_TO_ANGLE);
    // maximum step distance and lift lost per unit of distance from the axis
    float reach;
    float rise;
    if (lean <= GROUND_LEAN) {
        reach = 0.5F;
        rise = 0.5F;
    } else {
        reach = 2.0F;
        rise = 0.25F;
    }
    Vector lifting;
    for (int i = 0; i < gathered_face_count; i++) {
        int found = 0;
        float least = reach;
        if (!gathered_in_use[i]) {
            continue;
        }
        Vector at;
        for (int k = 0; k < 3; k++) {
            if (!(gathered_open_edges[i] & 1 << k)) {
                continue;
            }
            Vector ends[2];
            vector_copy3(&ends[0], &gathered_faces[i].corners[k]);
            vector_copy3(&ends[1], &gathered_faces[i].corners[(k + 1) % 3]);
            if (ends[0].y <= 0.0F && ends[1].y <= 0.0F) {
                continue;
            }
            if (ends[0].y > REST_COLUMN_SIZE && ends[1].y > REST_COLUMN_SIZE) {
                continue;
            }
            // viewed from above, an edge with reversed winding puts the axis
            // outside the triangle on that side
            if (ends[0].z * ends[1].x - ends[0].x * ends[1].z > 0.0F) {
                continue;
            }
            if (ends[0].y < 0.0F) {
                segment_point_at_height(&ends[0], &ends[0], &ends[1], 0.0F);
            } else if (ends[0].y > REST_COLUMN_SIZE) {
                segment_point_at_height(&ends[0], &ends[0], &ends[1],
                                        REST_COLUMN_SIZE);
            }
            if (ends[1].y < 0.0F) {
                segment_point_at_height(&ends[1], &ends[1], &ends[0], 0.0F);
            } else if (ends[1].y > REST_COLUMN_SIZE) {
                segment_point_at_height(&ends[1], &ends[1], &ends[0],
                                        REST_COLUMN_SIZE);
            }
            Vector point;
            float distance =
                segment_nearest_to_axis(&point.x, &ends[0].x, &ends[1].x);
            if (distance <= 0.0F || !(least > distance)) {
                continue;
            }
            least = distance;
            vector_copy3(&at, &point);
            found = 1;
        }
        // above rise * reach, taper the lift to zero at the edge of the search
        // radius
        if (found) {
            float height;
            if (at.y <= rise * reach) {
                height = at.y - least * rise;
            } else {
                height = (1.0F - least / reach) * at.y;
            }
            if (height > most) {
                most = height;
                vector_copy3(&lifting, &at);
            }
        }
    }
    if (most > 0.0F) {
        if (lift) {
            vector_set_length(lift, (const Vector *)&gathered_space.m[4], most);
        }
        if (normal) {
            Vector off;
            vector_copy3(&off, &lifting);
            off.y -= most;
            {
                Vector axis;
                vector_cross_inline(&axis, &off, &world_up);
                vector_cross_inline(&off, &axis, &off);
            }
            matrix_push(&gathered_space);
            matrix_current_transform_direction(&off.x, &off.x);
            matrix_pop(1);
            // blend world_up with off, perpendicular to the line from the
            // lifted point to the step. off has full weight at half height and
            // zero weight at either end
            float side = 0.0F;
            if (0.0F != lifting.y) {
                float ratio = most / lifting.y * 2.0F - 1.0F;
                side = 1.0F - ABS(ratio);
            }
            vector_set_length(&off, &off, side);
            {
                Vector up;
                vector_set_length(&up, &world_up, 1.0F - side);
                vector_add(&off, &off, &up);
            }
            vector_normalize(normal, &off);
        }
        result = 1;
    }
    return result;
}

// find the nearest reachable open edge with the axis outside its face. on
// success set *rests from column_rests_ahead and return 1. without a ledge or
// push, return 0 and leave both outputs untouched
int column_ledge_nearest(ColumnEdge *edge, int *rests, float reach)
{
    int result = 0;
    int found = 0;
    float best = reach;
    int surface = 0;
    Vector point;
    if (!gathered_face_count) {
        return 0;
    }
    edge_push_count = 0;
    for (int i = 0; i < gathered_face_count; i++) {
        if (!gathered_in_use[i]) {
            continue;
        }
        for (int k = 0; k < 3; k++) {
            if (!(gathered_open_edges[i] & 1 << k)) {
                continue;
            }
            Vector ends[2];
            vector_copy3(&ends[0], &gathered_faces[i].corners[k]);
            int next = (k + 1) % 3;
            Unit *unit = gather_unit;
            vector_copy3(&ends[1], &gathered_faces[i].corners[next]);
            // lower both height limits by one unit in water
            float high;
            float low;
            if (unit_has_trait(unit, TRAIT_LEDGES)) {
                high = 2.1F;
                low = REST_COLUMN_SIZE;
            } else {
                high = 1.1F;
                low = REST_COLUMN_SIZE;
            }
            if (unit->move_class == MOVE_CLASS_UNDERWATER ||
                unit->move_class == MOVE_CLASS_AFLOAT) {
                low = -0.45F;
                high -= 1.0F;
            }
            if (ends[0].y <= low && ends[1].y <= low) {
                continue;
            }
            if (ends[0].y > high && ends[1].y > high) {
                continue;
            }
            // the axis must lie outside the face, as in column_step_lift
            if (ends[0].z * ends[1].x - ends[0].x * ends[1].z > 0.0F) {
                continue;
            }
            if (ends[0].y < low) {
                segment_point_at_height(&ends[0], &ends[0], &ends[1], low);
            } else if (ends[0].y > high) {
                segment_point_at_height(&ends[0], &ends[0], &ends[1], high);
            }
            if (ends[1].y < low) {
                segment_point_at_height(&ends[1], &ends[1], &ends[0], low);
            } else if (ends[1].y > high) {
                segment_point_at_height(&ends[1], &ends[1], &ends[0], high);
            }
            Vector nearest;
            float distance =
                segment_nearest_to_axis(&nearest.x, &ends[0].x, &ends[1].x);
            if (distance <= 0.0F) {
                continue;
            }
            // the upright probe beyond the ledge must hit an active face
            int meets;
            {
                Vector beyond;
                vector_copy3(&beyond, &nearest);
                beyond.y = 0.0F;
                vector_scale(&beyond, &beyond, EDGE_COLUMN_STEP / distance);
                beyond.x = beyond.x + nearest.x;
                beyond.y = beyond.y + nearest.y;
                beyond.z = beyond.z + nearest.z;
                float column[3] = {REST_COLUMN_SIZE, -REST_COLUMN_SIZE,
                                   EDGE_COLUMN_RADIUS};
                meets = 0;
                for (int j = 0; j < gathered_face_count; j++) {
                    if (!gathered_in_use[j]) {
                        continue;
                    }
                    Vector corners[3];
                    vector_subtract(&corners[0], &gathered_faces[j].corners[0],
                                    &beyond);
                    vector_subtract(&corners[1], &gathered_faces[j].corners[1],
                                    &beyond);
                    vector_subtract(&corners[2], &gathered_faces[j].corners[2],
                                    &beyond);
                    if (column_meets_triangle(0, 0, 0, 0, column, corners,
                                              gathered_open_edges[j])) {
                        meets = 1;
                        break;
                    }
                }
            }
            if (!meets) {
                continue;
            }
            // check for overhangs. the horizontal probe must clear inactive
            // faces that face back along its path
            int blocked = 0;
            {
                matrix_copy(&gathered_space_saved, &gathered_space);
                memcpy(gathered_faces_saved, gathered_faces,
                       sizeof(gathered_faces));
                __declspec(align(16)) Matrix place;
                __declspec(align(16)) Matrix turned;
                Vector foot;
                vector_copy3(&foot, &nearest);
                foot.y += EDGE_COLUMN_STEP;
                float side_x = nearest.x / distance;
                float side_z = nearest.z / distance;
                matrix_base_get(&place);
                place.m[0] = side_z;
                place.m[1] = 0.0F;
                place.m[2] = -side_x;
                place.m[3] = 0.0F;
                place.m[8] = side_x;
                place.m[9] = 0.0F;
                place.m[10] = side_z;
                place.m[11] = 0.0F;
                place.m[12] = foot.x;
                place.m[13] = foot.y;
                place.m[14] = foot.z;
                place.m[15] = 1.0F;
                matrix_turn_to_face(&turned, 0, FACE_UP_MINUS_Z);
                matrix_product(&place, &turned, &place);
                matrix_push(&place);
                matrix_invert_rigid();
                for (int j = 0; j < gathered_face_count; j++) {
                    matrix_apply_points(gathered_faces[j].corners,
                                        gathered_faces[j].corners, 3);
                }
                matrix_stack_pop();
                matrix_product(&gathered_space, &place, &gathered_space);
                float lying[3] = {reach, -REST_COLUMN_SIZE, EDGE_COLUMN_RADIUS};
                for (int j = 0; j < gathered_face_count; j++) {
                    if (i == j || gathered_in_use[j]) {
                        continue;
                    }
                    Vector normal;
                    triangle_normal(&normal, gathered_faces[j].corners);
                    int slope = (int)(atan2(sqrt(normal.z * normal.z +
                                                 normal.x * normal.x),
                                            normal.y) *
                                      RADIANS_TO_ANGLE);
                    if (slope > ANGLE_TURN / 6) {
                        continue;
                    }
                    if (column_meets_triangle(&normal.x, 0, 0, 0, lying,
                                              gathered_faces[j].corners,
                                              gathered_open_edges[j])) {
                        blocked = 1;
                        break;
                    }
                }
                matrix_copy(&gathered_space, &gathered_space_saved);
                memcpy(gathered_faces, gathered_faces_saved,
                       sizeof(gathered_faces));
            }
            if (blocked) {
                continue;
            }
            if (distance < reach) {
                Vector short_of;
                // @bug arithmetic: reach and distance are horizontal. scaling a
                // 3D vector to distance - reach leaves too little horizontal
                // push after edge_pushes_combine discards y
                vector_set_length(&short_of, &nearest, distance - reach);
                if (edge_push_count < EDGE_PUSHES) {
                    vector_copy3(&edge_pushes[edge_push_count], &short_of);
                    edge_push_count++;
                }
            }
            if (distance < best) {
                best = distance;
                vector_copy3(&point, &nearest);
                surface = gathered_surfaces[i];
                found = 1;
            }
        }
    }
    if (found) {
        Vector direction;
        vector_set(&direction, -point.x / best, 0.0F, -point.z / best, 0.0F);
        result = edge_pushes_combine(&edge->push.x, &edge->push_in_space.x,
                                     &direction);
        if (result) {
            vector_copy3(&edge->point, &point);
            edge->surface = surface;
            *rests = column_rests_ahead(edge);
        }
    }
    return result;
}

#define REST_AHEAD 1.5F

// check for support REST_AHEAD in front of the unit at ledge height. skip group
// kind 0x20 and units without TRAIT_LEDGES
int column_rests_ahead(ColumnEdge *edge)
{
    if (!gathered_face_count) {
        return 0;
    }
    if ((edge->surface & SURFACE_GROUP_KIND) == GROUP_NO_REST_AHEAD) {
        return 0;
    }
    Unit *unit = gather_unit;
    if (!unit_has_trait(unit, TRAIT_LEDGES)) {
        return 0;
    }
    matrix_copy(&gathered_space_saved, &gathered_space);
    memcpy(gathered_faces_saved, gathered_faces, sizeof(gathered_faces));
    Vector ahead;
    vector_scale(&ahead,
                 (Vector *)&character_states[unit->record].heading_space.m[8],
                 REST_AHEAD);
    vector_add(&ahead, &ahead, &unit->positions[0]);
    matrix_push(&gathered_space);
    matrix_invert_rigid();
    matrix_current_transform_point_in_place(&ahead.x);
    matrix_pop(1);
    float y = edge->point.y;
    for (int i = 0; i < gathered_face_count; i++) {
        GatheredFace *face = &gathered_faces[i];
        face->corners[0].x -= ahead.x;
        face->corners[0].y -= y;
        face->corners[0].z -= ahead.z;
        face->corners[1].x -= ahead.x;
        face->corners[1].y -= y;
        face->corners[1].z -= ahead.z;
        face->corners[2].x -= ahead.x;
        face->corners[2].y -= y;
        face->corners[2].z -= ahead.z;
    }
    int rests = column_resting_face(0, 0, 0);
    matrix_copy(&gathered_space, &gathered_space_saved);
    memcpy(gathered_faces, gathered_faces_saved, sizeof(gathered_faces));
    return rests;
}

// find the nearest open edge where the ground under the column ends. return 1
// and record both probes in meeting. without a brink or push, return 0 and
// leave both outputs untouched
int column_brink_nearest(ColumnEdge *edge, ColumnEdgeMeeting *meeting,
                         float reach)
{
    int result = 0;
    int found = 0;
    float best = reach;
    int surface = 0;
    Vector point;
    if (!gathered_face_count) {
        return 0;
    }
    ColumnEdgeMeeting best_meeting = {0, 0, 0, 0.0F};
    edge_push_count = 0;
    for (int i = 0; i < gathered_face_count; i++) {
        if (!gathered_in_use[i]) {
            continue;
        }
        for (int k = 0; k < 3; k++) {
            ColumnEdgeMeeting met;
            met.blocked = 0;
            met.met_brink_group = 0;
            met.crossed_ledge_group = 0;
            met.met_height = 0.0F;
            if (!(gathered_open_edges[i] & 1 << k)) {
                continue;
            }
            Vector ends[2];
            vector_copy3(&ends[0], &gathered_faces[i].corners[k]);
            int next = (k + 1) % 3;
            vector_copy3(&ends[1], &gathered_faces[i].corners[next]);
            if (ends[0].y < -REST_COLUMN_SIZE &&
                ends[1].y < -REST_COLUMN_SIZE) {
                continue;
            }
            if (ends[0].y > REST_COLUMN_SIZE && ends[1].y > REST_COLUMN_SIZE) {
                continue;
            }
            // the axis must be on the inner side of this edge
            if (ends[0].z * ends[1].x - ends[0].x * ends[1].z < 0.0F) {
                continue;
            }
            if (ends[0].y < -REST_COLUMN_SIZE) {
                segment_point_at_height(&ends[0], &ends[0], &ends[1],
                                        -REST_COLUMN_SIZE);
            } else if (ends[0].y > REST_COLUMN_SIZE) {
                segment_point_at_height(&ends[0], &ends[0], &ends[1],
                                        REST_COLUMN_SIZE);
            }
            if (ends[1].y < -REST_COLUMN_SIZE) {
                segment_point_at_height(&ends[1], &ends[1], &ends[0],
                                        -REST_COLUMN_SIZE);
            } else if (ends[1].y > REST_COLUMN_SIZE) {
                segment_point_at_height(&ends[1], &ends[1], &ends[0],
                                        REST_COLUMN_SIZE);
            }
            Vector nearest;
            float distance =
                segment_nearest_to_axis(&nearest.x, &ends[0].x, &ends[1].x);
            if (distance <= 0.0F) {
                continue;
            }
            if (distance >= reach) {
                continue;
            }
            Vector beyond;
            vector_copy3(&beyond, &nearest);
            beyond.y = 0.0F;
            vector_scale(&beyond, &beyond, EDGE_COLUMN_STEP / distance);
            vector_add(&beyond, &beyond, &nearest);
            float column[3] = {BRINK_COLUMN_TOP, -REST_COLUMN_SIZE,
                               EDGE_COLUMN_RADIUS};
            int passed_over = 0;
            for (int j = 0; j < gathered_face_count; j++) {
                if (i == j || !gathered_in_use[j]) {
                    continue;
                }
                Vector corners[3];
                vector_subtract(&corners[0], &gathered_faces[j].corners[0],
                                &beyond);
                vector_subtract(&corners[1], &gathered_faces[j].corners[1],
                                &beyond);
                vector_subtract(&corners[2], &gathered_faces[j].corners[2],
                                &beyond);
                float depth;
                float outside;
                Vector direction;
                if (!column_meets_triangle(0, &depth, &outside, &direction.x,
                                           column, corners,
                                           gathered_open_edges[j])) {
                    continue;
                }
                // allow an outside face within across * EDGE_COLUMN_RADIUS.
                // across is 1 straight ahead or behind and 0 directly to either
                // side
                if (!(outside <= 0.0F)) {
                    float x = direction.x;
                    float z = direction.z;
                    float cosine = (float)((beyond.x * x + beyond.z * z) /
                                           (sqrt(beyond.x * beyond.x +
                                                 beyond.z * beyond.z) *
                                            sqrt(x * x + z * z)));
                    float across = !(cosine > 0.0F) ? -cosine : cosine;
                    if (!(across * EDGE_COLUMN_RADIUS >= outside)) {
                        continue;
                    }
                }
                // a ledge needs a change of group at the edge. entering
                // the brink group can leave a gap even without a ledge
                if ((!face_in_ledge_group(i) && face_in_ledge_group(j)) ||
                    (face_in_ledge_group(i) && !face_in_ledge_group(j))) {
                    if (depth < BRINK_COLUMN_TOP) {
                        met.crossed_ledge_group = 1;
                        met.met_height = BRINK_COLUMN_TOP - depth;
                    }
                } else {
                    if (face_group_kind(i) == GROUP_BRINK_BEYOND ||
                        face_group_kind(j) != GROUP_BRINK_BEYOND) {
                        passed_over = 1;
                        break;
                    }
                    met.met_brink_group = 1;
                }
            }
            if (passed_over) {
                continue;
            }
            // any other face facing back along the horizontal probe blocks the
            // brink
            matrix_copy(&gathered_space_saved, &gathered_space);
            memcpy(gathered_faces_saved, gathered_faces,
                   sizeof(gathered_faces));
            {
                __declspec(align(16)) Matrix place;
                __declspec(align(16)) Matrix turned;
                Vector foot;
                vector_copy3(&foot, &nearest);
                foot.y += EDGE_COLUMN_STEP;
                float side_x = nearest.x / distance;
                float side_z = nearest.z / distance;
                matrix_base_get(&place);
                place.m[0] = side_z;
                place.m[1] = 0.0F;
                place.m[2] = -side_x;
                place.m[3] = 0.0F;
                place.m[8] = side_x;
                place.m[9] = 0.0F;
                place.m[10] = side_z;
                place.m[11] = 0.0F;
                place.m[12] = foot.x;
                place.m[13] = foot.y;
                place.m[14] = foot.z;
                place.m[15] = 1.0F;
                matrix_turn_to_face(&turned, 0, FACE_UP_MINUS_Z);
                matrix_product(&place, &turned, &place);
                matrix_push(&place);
                matrix_invert_rigid();
                for (int j = 0; j < gathered_face_count; j++) {
                    matrix_apply_points(gathered_faces[j].corners,
                                        gathered_faces[j].corners, 3);
                }
                matrix_stack_pop();
                matrix_product(&gathered_space, &place, &gathered_space);
                float lying[3] = {reach, -REST_COLUMN_SIZE, EDGE_COLUMN_RADIUS};
                for (int j = 0; j < gathered_face_count; j++) {
                    if (i == j) {
                        continue;
                    }
                    Vector normal;
                    triangle_normal(&normal, gathered_faces[j].corners);
                    if (direction_tilt(&normal.x) > ANGLE_QUARTER_TURN) {
                        continue;
                    }
                    if (column_meets_triangle(&normal.x, 0, 0, 0, lying,
                                              gathered_faces[j].corners,
                                              gathered_open_edges[j])) {
                        met.blocked = 1;
                    }
                }
            }
            matrix_copy(&gathered_space, &gathered_space_saved);
            memcpy(gathered_faces, gathered_faces_saved,
                   sizeof(gathered_faces));
            if (distance < reach) {
                Vector short_of;
                // @bug arithmetic: as in column_ledge_nearest, discarding y
                // after scaling the push shortens it whenever the brink and
                // column differ in height
                vector_set_length(&short_of, &nearest, distance - reach);
                if (edge_push_count < EDGE_PUSHES) {
                    vector_copy3(&edge_pushes[edge_push_count], &short_of);
                    edge_push_count++;
                }
            }
            if (distance < best) {
                best = distance;
                vector_copy3(&point, &nearest);
                surface = gathered_surfaces[i];
                best_meeting = met;
                found = 1;
            }
        }
    }
    if (found) {
        Vector direction;
        vector_set(&direction, -point.x / best, 0.0F, -point.z / best, 0.0F);
        result = edge_pushes_combine(&edge->push.x, &edge->push_in_space.x,
                                     &direction);
        if (result) {
            vector_copy3(&edge->point, &point);
            edge->surface = surface;
            *meeting = best_meeting;
        }
    }
    return result;
}

int column_rest_turned(ColumnRest *rest, Vector *normal, Unit *unit,
                       const float *point, const Vector *direction)
{
    gather_unit = unit;
    Vector work;
    float angle;
    axis_rotation_to_direction(&work, &angle, direction, AXIS_Y,
                               &unit->matrices[0], 0);
    __declspec(align(16)) Matrix turned;
    matrix_rotate_axis_radians_to(&turned, &unit->matrices[0], &work, angle);
    floats3_copy(&turned.m[12], point);
    faces_gather_around(&turned, GATHER_RADIUS);
    if (!gathered_face_count) {
        return 0;
    }
    int found = column_rest_find_recentred(rest);
    if (found) {
        if (column_step_lift(&work, normal)) {
            vector_add(&rest->position, &rest->position, &work);
        } else {
            vector_copy3(normal, &rest->normal);
        }
    }
    return found;
}

int points_ground_heights(const Matrix *matrix, unsigned char *met,
                          float *heights, const Vector *points, int count,
                          float length, float radius)
{
    int hits = 0;
    faces_gather_around(matrix, radius);
    if (!gathered_face_count) {
        return 0;
    }
    for (int i = 0; i < count; i++) {
        float column[3] = {length, -length, 0.0F};
        int found = 0;
        float least = 0.0F;
        for (int j = 0; j < gathered_face_count; j++) {
            if (!gathered_in_use[j]) {
                continue;
            }
            Vector corners[3];
            vector_subtract(&corners[0], &gathered_faces[j].corners[0],
                            &points[i]);
            vector_subtract(&corners[1], &gathered_faces[j].corners[1],
                            &points[i]);
            vector_subtract(&corners[2], &gathered_faces[j].corners[2],
                            &points[i]);
            float depth;
            if (column_meets_triangle(0, &depth, 0, 0, column, corners,
                                      gathered_open_edges[j]) &&
                (!found || depth < least)) {
                found = 1;
                least = depth;
            }
        }
        if (found) {
            hits++;
            met[i] = 1;
            heights[i] = length - least;
        }
    }
    return hits;
}

// intersect line ab with height y. a horizontal line returns point a
void segment_point_at_height(Vector *to, const Vector *a, const Vector *b,
                             float y)
{
    if (a->y == b->y) {
        vector_copy3(to, a);
        return;
    }
    float t = (y - b->y) / (a->y - b->y);
    Vector pa;
    Vector pb;
    vector_scale(&pa, a, t);
    vector_scale(&pb, b, 1.0F - t);
    vector_add(to, &pa, &pb);
}

// write the closest point on the segment to the y axis into three floats and
// return its horizontal distance from the axis
float segment_nearest_to_axis(float *out, const float *start, const float *end)
{
    float distance;
    Vector along;
    floats3_subtract(&along.x, end, start);
    float before = -(start[0] * along.x + start[2] * along.z);
    if (before <= 0.0F) {
        floats3_copy(out, start);
        distance = length_xz(start[0], start[2]);
    } else {
        floats3_subtract(&along.x, start, end);
        float after = -(end[0] * along.x + end[2] * along.z);
        if (after <= 0.0F) {
            floats3_copy(out, end);
            distance = length_xz(end[0], end[2]);
        } else {
            Vector nearest;
            vector_scale(&nearest, &along, after / (after + before));
            floats3_add(&nearest.x, end, &nearest.x);
            floats3_copy(out, &nearest.x);
            float z_squared = nearest.z * nearest.z;
            float x_squared = nearest.x * nearest.x;
            distance = sqrt(z_squared + x_squared);
        }
    }
    return distance;
}

// discard components within this distance of zero along or across direction
#define PUSH_NOTHING 0.01F

// take the strongest push along each axis parallel and perpendicular to
// direction. average opposing extremes. write the world vector to out and the
// local one to out_in_space if supplied. return 1 on success or 0 without
// writing either output if there is no push
int edge_pushes_combine(float *out, float *out_in_space,
                        const Vector *direction)
{
    int result = 0;
    float along_most = 0.0F;
    float along_least = 0.0F;
    float across_most = 0.0F;
    float across_least = 0.0F;
    if (!edge_push_count) {
        return result;
    }
    for (int i = 0; i < edge_push_count; i++) {
        float along =
            edge_pushes[i].x * direction->x + edge_pushes[i].z * direction->z;
        if (!(along <= PUSH_NOTHING && along >= -PUSH_NOTHING)) {
            if (along > along_most) {
                along_most = along;
            }
            if (along < along_least) {
                along_least = along;
            }
        }
        float across =
            edge_pushes[i].x * direction->z - edge_pushes[i].z * direction->x;
        if (!(across <= PUSH_NOTHING && across >= -PUSH_NOTHING)) {
            if (across > across_most) {
                across_most = across;
            }
            if (across < across_least) {
                across_least = across;
            }
        }
    }
    if (0.0F == along_most && 0.0F == along_least && 0.0F == across_most &&
        0.0F == across_least) {
        return result;
    }
    result = 1;
    Vector push;
    push.y = 0.0F;
    push.w = 0.0F;
    push.z = along_least + along_most;
    push.x = across_least + across_most;
    if (0.0F != along_most && 0.0F != along_least) {
        push.z *= 0.5F;
    }
    if (0.0F != across_most && 0.0F != across_least) {
        push.x *= 0.5F;
    }
    __declspec(align(16)) Matrix turned;
    matrix_base_get(&turned);
    turned.m[0] = direction->z;
    turned.m[1] = 0.0F;
    turned.m[2] = -direction->x;
    turned.m[3] = 0.0F;
    turned.m[8] = direction->x;
    turned.m[9] = 0.0F;
    turned.m[10] = direction->z;
    turned.m[11] = 0.0F;
    if (out_in_space) {
        matrix_push(&turned);
        matrix_transform_direction(&matrix_current, out_in_space, &push.x);
        matrix_pop(1);
    }
    matrix_product(&turned, &turned, &gathered_space);
    matrix_push(&turned);
    matrix_transform_direction(&matrix_current, out, &push.x);
    matrix_stack_pop();
    return result;
}

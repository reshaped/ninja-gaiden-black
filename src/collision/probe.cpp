#include "collision/edge.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "collision/query.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/unit.h"

unsigned char probe_result;

Unit *probe_unit;

unsigned char probe_segment_objects(Unit *unit, const float *from,
                                    const float *to)
{
    matrix_stack_push();
    SegmentQuery query;
    unsigned char index;
    probe_unit = unit;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.pass_8_to_13 = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.parts = 0;
    query.points = 0;
    query.normals = 0;
    query.distances = 0;
    query.surfaces = 0;
    query.flags = QUERY_OBJECTS;
    query.from = from;
    query.to = to;
    query.indexes = &index;
    query.capacity = 1;
    probe_result = segment_query_run(&query);
    probe_unit = 0;
    unsigned char result =
        probe_result && index < UNITS ? PROBE_OBJECT(index) : 0;
    matrix_pop(1);
    return result;
}

unsigned char probe_segment_stage(Unit *unit, const float *from,
                                  const float *to, Vector *point,
                                  Vector *normal, float *distance,
                                  unsigned short *surface)
{
    matrix_stack_push();
    SegmentQuery query;
    probe_unit = unit;
    query.from = from;
    query.to = to;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.pass_8_to_13 = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.indexes = 0;
    query.parts = 0;
    query.flags = QUERY_STAGES;
    query.capacity = 1;
    query.points = point;
    query.normals = normal;
    query.distances = distance;
    query.surfaces = surface;
    probe_result = segment_query_run(&query);
    probe_unit = 0;
    unsigned char result;
    if (probe_result) {
        result = PROBE_STAGE;
    } else {
        result = 0;
    }
    matrix_pop(1);
    return result;
}

unsigned char probe_segment_objects_hit(Unit *unit, unsigned char skip,
                                        const float *from, const float *to,
                                        Vector *point, Vector *normal,
                                        float *distance,
                                        unsigned short *surface)
{
    matrix_stack_push();
    SegmentQuery query;
    unsigned char index;
    unsigned char result = 0;
    probe_unit = unit;
    query.skip = skip;
    query.from = from;
    query.to = to;
    query.indexes = &index;
    query.points = point;
    query.normals = normal;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.pass_8_to_13 = 0;
    query.kinds = 0;
    query.parts = 0;
    query.flags = QUERY_OBJECTS;
    query.capacity = 1;
    query.distances = distance;
    query.surfaces = surface;
    probe_result = segment_query_run(&query);
    probe_unit = 0;
    if (probe_result && index < UNITS) {
        result = PROBE_OBJECT(index);
    }
    matrix_pop(1);
    return result;
}

unsigned char probe_segment_stage_piece(Unit *unit, const float *from,
                                        const float *to, unsigned char *stage,
                                        unsigned char *piece, Vector *point,
                                        Vector *normal, float *distance,
                                        unsigned short *surface)
{
    matrix_stack_push();
    SegmentQuery query;
    probe_unit = unit;
    query.from = from;
    query.to = to;
    query.indexes = stage;
    query.parts = piece;
    query.points = point;
    query.normals = normal;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.pass_8_to_13 = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.flags = QUERY_STAGES;
    query.capacity = 1;
    query.distances = distance;
    query.surfaces = surface;
    probe_result = segment_query_run(&query);
    probe_unit = 0;
    unsigned char result;
    if (probe_result) {
        result = PROBE_STAGE;
    } else {
        result = 0;
    }
    matrix_pop(1);
    return result;
}

unsigned char probe_segment_object_part(Unit *unit, unsigned char skip,
                                        const float *from, const float *to,
                                        unsigned char *part, Vector *point,
                                        Vector *normal, float *distance,
                                        unsigned short *surface)
{
    matrix_stack_push();
    SegmentQuery query;
    unsigned char index;
    probe_unit = unit;
    query.skip = skip;
    query.from = from;
    query.to = to;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.pass_8_to_13 = 0;
    query.kinds = 0;
    query.flags = QUERY_OBJECTS;
    query.capacity = 1;
    query.indexes = &index;
    query.parts = part;
    query.points = point;
    query.normals = normal;
    query.distances = distance;
    query.surfaces = surface;
    probe_result = segment_query_run(&query);
    probe_unit = 0;
    unsigned char result =
        probe_result && index < UNITS ? PROBE_OBJECT(index) : 0;
    matrix_pop(1);
    return result;
}

unsigned char probe_segment(Unit *unit, const float *from, const float *to,
                            Vector *point, Vector *normal, float *distance,
                            unsigned short *surface)
{
    matrix_stack_push();
    SegmentQuery query;
    unsigned char kind;
    unsigned char index;
    unsigned char result = 0;
    probe_unit = unit;
    query.from = from;
    query.to = to;
    query.kinds = &kind;
    query.indexes = &index;
    query.points = point;
    query.normals = normal;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.pass_8_to_13 = 0;
    query.skip = UNITS;
    query.parts = 0;
    query.flags = QUERY_STAGES | QUERY_OBJECTS;
    query.capacity = 1;
    query.distances = distance;
    query.surfaces = surface;
    probe_result = segment_query_run(&query);
    probe_unit = 0;
    if (probe_result) {
        if (kind == QUERY_HIT_STAGE) {
            result = PROBE_STAGE;
        } else if (kind == QUERY_HIT_OBJECT && index < UNITS) {
            result = PROBE_OBJECT(index);
        }
    }
    matrix_pop(1);
    return result;
}

unsigned char probe_segment_both_sides(Unit *unit, const float *from,
                                       const float *to, Vector *point,
                                       Vector *normal, float *distance,
                                       unsigned short *surface)
{
    matrix_stack_push();
    SegmentQuery query;
    unsigned char kind;
    unsigned char index;
    unsigned char result = 0;
    probe_unit = unit;
    query.from = from;
    query.to = to;
    query.kinds = &kind;
    query.indexes = &index;
    query.points = point;
    query.normals = normal;
    query.sight = 0;
    query.pass_8_to_13 = 0;
    query.skip = UNITS;
    query.parts = 0;
    query.flags = QUERY_STAGES | QUERY_OBJECTS;
    query.mode = MESH_EITHER_SIDE;
    query.capacity = 1;
    query.distances = distance;
    query.surfaces = surface;
    probe_result = segment_query_run(&query);
    probe_unit = 0;
    if (probe_result) {
        if (kind == QUERY_HIT_STAGE) {
            result = PROBE_STAGE;
        } else if (kind == QUERY_HIT_OBJECT && index < UNITS) {
            result = PROBE_OBJECT(index);
        }
    }
    matrix_pop(1);
    return result;
}

unsigned char probe_segment_sight(const float *from, const float *to,
                                  Vector *point, Vector *normal,
                                  float *distance, unsigned short *surface)
{
    matrix_stack_push();
    SegmentQuery query;
    unsigned char kind;
    unsigned char index;
    unsigned char result = 0;
    query.from = from;
    query.to = to;
    query.kinds = &kind;
    query.indexes = &index;
    query.points = point;
    query.mode = MESH_FRONT;
    query.pass_8_to_13 = 0;
    query.skip = UNITS;
    query.parts = 0;
    query.flags = QUERY_STAGES | QUERY_OBJECTS;
    query.sight = 1;
    query.capacity = 1;
    query.normals = normal;
    query.distances = distance;
    query.surfaces = surface;
    probe_result = segment_query_run(&query);
    if (probe_result) {
        if (kind == QUERY_HIT_STAGE) {
            result = PROBE_STAGE;
        } else if (kind == QUERY_HIT_OBJECT && index < UNITS) {
            result = PROBE_OBJECT(index);
        }
    }
    matrix_pop(1);
    return result;
}

unsigned char probe_sphere_stage(Unit *unit, const float *sphere, Vector *point,
                                 Vector *normal, float *depth,
                                 unsigned short *surface)
{
    matrix_stack_push();
    SphereQuery query;
    probe_unit = unit;
    query.sphere = sphere;
    query.points = point;
    query.normals = normal;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.indexes = 0;
    query.parts = 0;
    query.corners = 0;
    query.flags = QUERY_STAGES;
    query.capacity = 1;
    query.depths = depth;
    query.surfaces = surface;
    probe_result = sphere_query_run(&query);
    probe_unit = 0;
    unsigned char result;
    if (probe_result) {
        result = 1;
    } else {
        result = 0;
    }
    matrix_pop(1);
    return result;
}

unsigned char probe_sphere_stage_all(Unit *unit, const float *sphere,
                                     Vector *points, Vector *normals,
                                     float *depths, unsigned short *surfaces)
{
    matrix_stack_push();
    SphereQuery query;
    probe_unit = unit;
    query.sphere = sphere;
    query.points = points;
    query.normals = normals;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.indexes = 0;
    query.parts = 0;
    query.corners = 0;
    query.flags = QUERY_STAGES;
    query.capacity = QUERY_HITS;
    query.depths = depths;
    query.surfaces = surfaces;
    probe_result = sphere_query_run(&query);
    probe_unit = 0;
    matrix_pop(1);
    return probe_result;
}

unsigned char probe_sphere_objects_all(Unit *unit, unsigned char skip,
                                       const float *sphere,
                                       unsigned char *indexes,
                                       unsigned char *parts, Vector *points,
                                       Vector *normals, float *depths,
                                       unsigned short *surfaces)
{
    matrix_stack_push();
    SphereQuery query;
    probe_unit = unit;
    query.skip = skip;
    query.sphere = sphere;
    query.indexes = indexes;
    query.parts = parts;
    query.points = points;
    query.normals = normals;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.kinds = 0;
    query.corners = 0;
    query.flags = QUERY_OBJECTS;
    query.capacity = QUERY_HITS;
    query.depths = depths;
    query.surfaces = surfaces;
    probe_result = sphere_query_run(&query);
    probe_unit = 0;
    matrix_pop(1);
    return probe_result;
}

unsigned char probe_sphere_stage_triangles(Unit *unit, const float *sphere,
                                           Vector *points, Vector *normals,
                                           float *depths,
                                           unsigned short *surfaces,
                                           Matrix *corners)
{
    matrix_stack_push();
    SphereQuery query;
    probe_unit = unit;
    query.sphere = sphere;
    query.points = points;
    query.normals = normals;
    query.sight = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.indexes = 0;
    query.parts = 0;
    query.flags = QUERY_STAGES;
    query.mode = MESH_EITHER_SIDE;
    query.capacity = QUERY_HITS;
    query.depths = depths;
    query.surfaces = surfaces;
    query.corners = corners;
    probe_result = sphere_query_run(&query);
    probe_unit = 0;
    matrix_pop(1);
    return probe_result;
}

unsigned char probe_sphere_objects_triangles(
    Unit *unit, unsigned char skip, const float *sphere, unsigned char *indexes,
    unsigned char *parts, Vector *points, Vector *normals, float *depths,
    unsigned short *surfaces, Matrix *corners)
{
    matrix_stack_push();
    SphereQuery query;
    probe_unit = unit;
    query.skip = skip;
    query.sphere = sphere;
    query.indexes = indexes;
    query.parts = parts;
    query.points = points;
    query.normals = normals;
    query.sight = 0;
    query.kinds = 0;
    query.flags = QUERY_OBJECTS;
    query.mode = MESH_EITHER_SIDE;
    query.capacity = QUERY_HITS;
    query.depths = depths;
    query.surfaces = surfaces;
    query.corners = corners;
    probe_result = sphere_query_run(&query);
    probe_unit = 0;
    matrix_pop(1);
    return probe_result;
}

unsigned char probe_sphere_stage_both_sides(Unit *unit, const float *sphere,
                                            Vector *points, Vector *normals,
                                            float *depths,
                                            unsigned short *surfaces)
{
    matrix_stack_push();
    SphereQuery query;
    probe_unit = unit;
    query.sphere = sphere;
    query.points = points;
    query.normals = normals;
    query.sight = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.indexes = 0;
    query.parts = 0;
    query.corners = 0;
    query.flags = QUERY_STAGES;
    query.mode = MESH_EITHER_SIDE;
    query.capacity = QUERY_HITS;
    query.depths = depths;
    query.surfaces = surfaces;
    probe_result = sphere_query_run(&query);
    probe_unit = 0;
    matrix_pop(1);
    return probe_result;
}

unsigned char probe_sphere_objects_both_sides(
    Unit *unit, unsigned char skip, const float *sphere, unsigned char *indexes,
    Vector *points, Vector *normals, float *depths, unsigned short *surfaces)
{
    matrix_stack_push();
    SphereQuery query;
    probe_unit = unit;
    query.skip = skip;
    query.sphere = sphere;
    query.indexes = indexes;
    query.points = points;
    query.sight = 0;
    query.kinds = 0;
    query.parts = 0;
    query.corners = 0;
    query.flags = QUERY_OBJECTS;
    query.mode = MESH_EITHER_SIDE;
    query.capacity = QUERY_HITS;
    query.normals = normals;
    query.depths = depths;
    query.surfaces = surfaces;
    probe_result = sphere_query_run(&query);
    probe_unit = 0;
    matrix_pop(1);
    return probe_result;
}

unsigned char probe_sphere_sight_all(const float *sphere,
                                     unsigned char *indexes, Vector *points,
                                     Vector *normals, float *depths,
                                     unsigned short *surfaces)
{
    matrix_stack_push();
    SphereQuery query;
    query.mode = MESH_FRONT;
    query.kinds = 0;
    query.parts = 0;
    query.corners = 0;
    query.sphere = sphere;
    query.indexes = indexes;
    query.points = points;
    query.normals = normals;
    query.skip = UNITS;
    query.flags = QUERY_STAGES | QUERY_OBJECTS;
    query.sight = 1;
    query.capacity = QUERY_HITS;
    query.depths = depths;
    query.surfaces = surfaces;
    probe_result = sphere_query_run(&query);
    matrix_pop(1);
    return probe_result;
}

unsigned char probe_sphere_facing(const float *sphere, unsigned char *indexes,
                                  Vector *points, Vector *normals,
                                  float *depths, unsigned short *surfaces,
                                  const float *direction)
{
    matrix_stack_push();
    SphereQuery query;
    query.kinds = 0;
    query.parts = 0;
    query.corners = 0;
    query.sight = 1;
    query.mode = MESH_EITHER_SIDE;
    query.sphere = sphere;
    query.indexes = indexes;
    query.points = points;
    query.normals = normals;
    query.skip = UNITS;
    query.flags = QUERY_STAGES | QUERY_OBJECTS;
    query.capacity = QUERY_HITS;
    query.depths = depths;
    query.surfaces = surfaces;
    probe_result = sphere_query_run_facing(&query, direction);
    matrix_pop(1);
    return probe_result;
}

unsigned char probe_sphere_edges(const Vector *sphere, unsigned char kind,
                                 Vector *nearest, float *distances,
                                 unsigned char side, Vector *ends_a,
                                 Vector *ends_b, Vector *normals,
                                 Vector *across, unsigned char *other_kinds,
                                 Vector *other_normals, Vector *other_across)
{
    matrix_stack_push();
    Edge edges[QUERY_HITS];
    EdgeQuery query;
    query.sphere = sphere;
    query.kind = kind;
    query.side = side;
    query.points = nearest;
    query.skip = UNITS;
    query.kinds = 0;
    query.flags = QUERY_STAGES;
    query.capacity = QUERY_HITS;
    query.edges = edges;
    query.distances = distances;
    probe_result = edge_query_run(&query);
    probe_unit = 0;
    matrix_pop(1);
    for (int i = 0; i < probe_result; i++) {
        const Edge *edge = &edges[i];
        if (ends_a) {
            ends_a[i] = edge->a;
        }
        if (ends_b) {
            ends_b[i] = edge->b;
        }
        unsigned char own;
        unsigned char other;
        if (kind == edge->sides[0].kind) {
            own = 0;
            other = 1;
        } else {
            own = 1;
            other = 0;
        }
        if (normals) {
            normals[i] = edge->sides[own].normal;
        }
        if (across) {
            across[i] = edge->sides[own].across;
        }
        if (edge->sides[other].set) {
            if (other_kinds) {
                other_kinds[i] = edge->sides[other].kind;
            }
            if (other_normals) {
                other_normals[i] = edge->sides[other].normal;
            }
            if (other_across) {
                other_across[i] = edge->sides[other].across;
            }
        } else if (other_kinds) {
            other_kinds[i] = 0;
        }
    }
    return probe_result;
}

unsigned char probe_segment_any(const float *from, const float *to)
{
    matrix_stack_push();
    SegmentQuery query;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.pass_8_to_13 = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.indexes = 0;
    query.parts = 0;
    query.points = 0;
    query.normals = 0;
    query.distances = 0;
    query.surfaces = 0;
    query.flags = QUERY_STAGES | QUERY_OBJECTS;
    query.from = from;
    query.to = to;
    query.capacity = 1;
    probe_result = segment_query_run(&query);
    unsigned char result;
    if (probe_result) {
        result = PROBE_MET;
    } else {
        result = 0;
    }
    matrix_pop(1);
    return result;
}

unsigned char probe_sphere_any(const float *sphere)
{
    matrix_stack_push();
    SphereQuery query;
    query.sphere = sphere;
    query.mode = MESH_FRONT;
    query.sight = 0;
    query.skip = UNITS;
    query.kinds = 0;
    query.indexes = 0;
    query.parts = 0;
    query.points = 0;
    query.normals = 0;
    query.depths = 0;
    query.surfaces = 0;
    query.corners = 0;
    query.flags = QUERY_STAGES | QUERY_OBJECTS;
    query.capacity = 1;
    probe_result = sphere_query_run(&query);
    unsigned char result;
    if (probe_result) {
        result = PROBE_MET;
    } else {
        result = 0;
    }
    matrix_pop(1);
    return result;
}

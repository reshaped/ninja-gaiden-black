// mesh queries share one set of hit buffers. a new query overwrites the
// previous results, so copy the hits out before starting another

#include <math.h>
#include <string.h>
#ifdef NGB_ARM64
#include "probe_observer.h"
#endif
#include "character/info.h"
#include "collision/edge.h"
#include "collision/filter.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "collision/query.h"
#include "item/rule.h"
#include "map/room.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "unit/unit.h"

Edge edge_candidates[PIECE_EDGES_NEAR];

unsigned char kept_kinds[QUERY_HITS];

Vector mesh_slot_normals[MESH_SLOTS];

float kept_distances_squared[QUERY_HITS];

Vector kept_normals[QUERY_HITS];

Vector kept_edge_points[QUERY_HITS];

Edge kept_edges[QUERY_HITS];

Vector kept_points[QUERY_HITS];

Vector edge_candidate_points[PIECE_EDGES_NEAR];

unsigned short kept_surfaces[QUERY_HITS];

unsigned char kept_indexes[QUERY_HITS];

PlacedMesh placed_piece_meshes[PLACED_MESHES];

int kept_count;

Matrix kept_corners[QUERY_HITS];

Matrix mesh_slot_corners[MESH_SLOTS];

float kept_edge_distances_squared[QUERY_HITS];

float kept_depths[QUERY_HITS];

PlacedMesh placed_object_meshes[PLACED_MESHES];

float edge_candidate_distances_squared[PIECE_EDGES_NEAR];

unsigned char kept_parts[QUERY_HITS];

Vector mesh_slot_points[MESH_SLOTS];

int placed_object_mesh_count = 0;

int placed_piece_mesh_count = 0;

float mesh_slot_distances_squared[MESH_SLOTS];

int mesh_slots_used[MESH_SLOTS];

unsigned char mesh_hit_passable;

unsigned char mesh_slot_passable[MESH_SLOTS];

unsigned char mesh_slot_group_kinds[MESH_SLOTS];

float mesh_slot_depths[MESH_SLOTS];

unsigned char mesh_slot_kinds[MESH_SLOTS];

void segment_query_keep_hits(SegmentQuery *query, unsigned char kind,
                             unsigned char index, unsigned short part);
void kept_set_from_slot(unsigned char kind, unsigned char index,
                        unsigned char part, int to, int from);
void segment_query_write(SegmentQuery *out);
void sphere_query_keep_hits(SphereQuery *query, unsigned char kind,
                            unsigned char index, unsigned short part);
void kept_set_from_slot_triangle(unsigned char kind, unsigned char index,
                                 unsigned char part, int to, int from);
void sphere_query_write(SphereQuery *out);
void edge_query_keep_edges(unsigned char kind, int count);
inline void kept_set_from_edge(unsigned char kind, int from, int to);
void edge_query_write(EdgeQuery *out);
int mesh_slot_passed_over(unsigned char sight, unsigned char pass_8_to_13,
                          int slot);

unsigned char probe_segment_any_sight(const float *from, const float *to)
{
    matrix_stack_push();
    SegmentQuery query;
    query.mode = MESH_FRONT;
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
    query.sight = 1;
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

unsigned char probe_sphere_any_sight(const float *sphere)
{
    matrix_stack_push();
    SphereQuery query;
    query.sphere = sphere;
    query.mode = MESH_FRONT;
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
    query.sight = 1;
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

unsigned char probe_segment_pass_8_to_13(const float *from, const float *to,
                                         Vector *point, Vector *normal,
                                         float *distance,
                                         unsigned short *surface)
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
    query.sight = 0;
    query.skip = UNITS;
    query.parts = 0;
    query.flags = QUERY_STAGES | QUERY_OBJECTS;
    query.pass_8_to_13 = 1;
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

// split the current matrix into a three-float position and a rotation
inline void matrix_current_place_rotation_get(float *position, Matrix *rotation)
{
    for (int out = 0, column = 12; column < 15; column++, out++) {
        position[out] = matrix_current.m[column];
    }
    for (int row = 0; row < 3; row++) {
        int col = 0;
        rotation->m[row * 4 + col] = matrix_current.m[row * 4 + col];
        col++;
        rotation->m[row * 4 + col] = matrix_current.m[row * 4 + col];
        col++;
        rotation->m[row * 4 + col] = matrix_current.m[row * 4 + col];
    }
}

unsigned char segment_query_run(SegmentQuery *query)
{
    char test_only = 1;
    if (query->kinds || query->indexes || query->parts || query->points ||
        query->normals || query->distances || query->surfaces) {
        test_only = 0;
    }
    memset(kept_indexes, 0, sizeof(kept_indexes));
    memset(kept_kinds, 0, sizeof(kept_kinds));
    kept_count = 0;
    if (query->flags & QUERY_OBJECTS) {
        for (int i = 0; i < placed_object_mesh_count; i++) {
            PlacedMesh *placed = &placed_object_meshes[i];
            __declspec(align(16)) float position[4];
            position[3] = 1.0F;
            Unit *unit = &units[placed->index];
            __declspec(align(16)) Matrix rotation;
            matrix_base_get(&rotation);
            matrix_load_at(&unit->matrices[0], unit->position);
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + placed->part],
                           &matrix_current);
            matrix_current_place_rotation_get(position, &rotation);
            int hit = mesh_segment_hits(
                MESH_NO_STAGE, MESH_NO_PIECE, query->mode, query->from,
                query->to, position, &rotation, test_only, placed->mesh);
            if (query->sight && hit && mesh_hit_passable == 1) {
                hit = 0;
            }
            if (query->pass_8_to_13 && hit && mesh_hit_passable == 1) {
                hit = 0;
            }
            if (hit) {
                if (test_only) {
                    return hit;
                }
                segment_query_keep_hits(query, QUERY_HIT_OBJECT, placed->index,
                                        placed->part);
            }
        }
    }
    if (query->flags & QUERY_STAGES) {
        for (int i = 0; i < placed_piece_mesh_count; i++) {
            PlacedMesh *placed = &placed_piece_meshes[i];
            StagePiece *piece = &stages[placed->index].pieces[placed->part];
            int hit =
                mesh_segment_hits(placed->index, placed->part, query->mode,
                                  query->from, query->to, piece->point,
                                  &piece->matrix, test_only, placed->mesh);
            if (query->sight && hit && mesh_hit_passable == 1) {
                hit = 0;
            }
            if (query->pass_8_to_13 && hit && mesh_hit_passable == 1) {
                hit = 0;
            }
            if (hit) {
                if (test_only) {
                    return hit;
                }
                segment_query_keep_hits(query, QUERY_HIT_STAGE, placed->index,
                                        placed->part);
            }
        }
    }
    if (kept_count) {
        segment_query_write(query);
    }
    return kept_count;
}

// skip filtered hits. when all QUERY_HITS slots are full, a nearer hit replaces
// the farthest
void segment_query_keep_hits(SegmentQuery *query, unsigned char kind,
                             unsigned char index, unsigned short part)
{
    for (int i = 0; i < MESH_SLOTS; i++) {
        if (!mesh_slots_used[i]) {
            continue;
        }
        if (mesh_slot_passed_over(query->sight, query->pass_8_to_13, i)) {
            continue;
        }
        if (kept_count < QUERY_HITS) {
            kept_set_from_slot(kind, index, part, kept_count, i);
            kept_count++;
        } else {
            int farthest = 0;
            float most = kept_distances_squared[0];
            for (int j = 0; j < QUERY_HITS; j++) {
                if (kept_distances_squared[j] > most) {
                    farthest = j;
                    most = kept_distances_squared[j];
                }
            }
            if (kept_distances_squared[farthest] >
                mesh_slot_distances_squared[i]) {
                kept_set_from_slot(kind, index, part, farthest, i);
            }
        }
    }
}

void kept_set_from_slot(unsigned char kind, unsigned char index,
                        unsigned char part, int to, int from)
{
    kept_kinds[to] = kind;
    kept_indexes[to] = index;
    kept_parts[to] = part;
    kept_distances_squared[to] = mesh_slot_distances_squared[from];
    vector_copy(&kept_points[to], &mesh_slot_points[from]);
    vector_copy(&kept_normals[to], &mesh_slot_normals[from]);
    kept_depths[to] = mesh_slot_depths[from];
    kept_surfaces[to] =
        ((mesh_slot_passable[from] == 1) << SURFACE_PASSABLE_SHIFT) |
        (mesh_slot_kinds[from] << SURFACE_MESH_KIND_SHIFT) |
        mesh_slot_group_kinds[from];
}

// write hits nearest first and set kept_count to the number that fit
void segment_query_write(SegmentQuery *out)
{
    char left[QUERY_HITS];
    int count = kept_count;
    if (out->capacity < kept_count) {
        count = out->capacity;
    }
    memset(left, 1, sizeof(left));
    for (int i = 0; i < count; i++) {
        int found;
        float best;
        for (found = 0; found < kept_count; found++) {
            if (left[found]) {
                best = kept_distances_squared[found];
                break;
            }
        }
        for (int j = 0; j < kept_count; j++) {
            if (left[j] && best > kept_distances_squared[j]) {
                best = kept_distances_squared[j];
                found = j;
            }
        }
        left[found] = 0;
        if (out->kinds) {
            out->kinds[i] = kept_kinds[found];
        }
        if (out->indexes) {
            out->indexes[i] = kept_indexes[found];
        }
        if (out->parts) {
            out->parts[i] = kept_parts[found];
        }
        if (out->points) {
            out->points[i].x = kept_points[found].x;
            out->points[i].y = kept_points[found].y;
            out->points[i].z = kept_points[found].z;
            out->points[i].w = 1.0F;
        }
        if (out->normals) {
            out->normals[i].x = kept_normals[found].x;
            out->normals[i].y = kept_normals[found].y;
            out->normals[i].z = kept_normals[found].z;
            out->normals[i].w = 1.0F;
        }
        if (out->distances) {
            out->distances[i] = sqrt(kept_distances_squared[found]);
        }
        if (out->surfaces) {
            out->surfaces[i] = kept_surfaces[found];
        }
    }
    kept_count = count;
}

unsigned char sphere_query_run(SphereQuery *query)
{
    char test_only = 1;
    if (query->kinds || query->indexes || query->parts || query->points ||
        query->normals || query->depths || query->surfaces || query->corners) {
        test_only = 0;
    }
    memset(kept_indexes, 0, sizeof(kept_indexes));
    memset(kept_kinds, 0, sizeof(kept_kinds));
    kept_count = 0;
    if (query->flags & QUERY_OBJECTS) {
        for (int i = 0; i < placed_object_mesh_count; i++) {
            PlacedMesh *placed = &placed_object_meshes[i];
            __declspec(align(16)) float position[4];
            position[3] = 1.0F;
            Unit *unit = &units[placed->index];
            __declspec(align(16)) Matrix rotation;
            matrix_base_get(&rotation);
            matrix_load_at(&unit->matrices[0], unit->position);
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + placed->part],
                           &matrix_current);
            matrix_current_place_rotation_get(position, &rotation);
            int hit = mesh_sphere_hits(MESH_NO_STAGE, MESH_NO_PIECE,
                                       query->mode, query->sphere, position,
                                       &rotation, test_only, placed->mesh);
            if (query->sight && hit && mesh_hit_passable == 1) {
                hit = 0;
            }
            if (hit) {
                if (test_only) {
                    return hit;
                }
                sphere_query_keep_hits(query, QUERY_HIT_OBJECT, placed->index,
                                       placed->part);
            }
        }
    }
    if (query->flags & QUERY_STAGES) {
        for (int i = 0; i < placed_piece_mesh_count; i++) {
            PlacedMesh *placed = &placed_piece_meshes[i];
            StagePiece *piece = &stages[placed->index].pieces[placed->part];
            int hit = mesh_sphere_hits(placed->index, placed->part, query->mode,
                                       query->sphere, piece->point,
                                       &piece->matrix, test_only, placed->mesh);
            if (query->sight && hit && mesh_hit_passable == 1) {
                hit = 0;
            }
            if (hit) {
                if (test_only) {
                    return hit;
                }
                sphere_query_keep_hits(query, QUERY_HIT_STAGE, placed->index,
                                       placed->part);
            }
        }
    }
    if (kept_count) {
        sphere_query_write(query);
    }
#ifdef NGB_ARM64
    if (ngb::observe_stage_probe && query->flags == QUERY_STAGES &&
        query->corners) {
        ngb::observe_stage_probe(probe_unit, query->sphere, placed_piece_meshes,
                                 placed_piece_mesh_count, kept_indexes,
                                 kept_parts, kept_count);
    }
#endif
    return kept_count;
}

unsigned char sphere_query_run_facing(SphereQuery *query,
                                      const float *direction)
{
    char flag = 1;
    char *const &test_only = &flag;
    if (query->kinds || query->indexes || query->parts || query->points ||
        query->normals || query->depths || query->surfaces || query->corners) {
        *test_only = 0;
    }
    kept_count = 0;
    memset(kept_indexes, 0, sizeof(kept_indexes));
    memset(kept_kinds, 0, sizeof(kept_kinds));
    int next = 0;
    for (int room = active_rooms[next++]; room != ROOMS;
         room = active_rooms[next++]) {
        AxisBox bounds;
        Matrix *from_world;
        if (room_frame(room, &bounds, 0, &from_world) != ROOM_FRAME_IN_REACH) {
            break;
        }
        const Matrix *to_map = from_world;
        if (!room_filter_select(room)) {
            continue;
        }
        if (query->flags & QUERY_OBJECTS) {
            // @hack type: narrow the room index to one byte here and in the
            // other room scans
            unsigned char *listed = rooms[(unsigned char)room].objects;
            unsigned char index;
            while ((index = *listed++) != UNIT_NONE) {
                if (query->skip == index) {
                    continue;
                }
                if (units[index].family != UNIT_OBJECT ||
                    !model_file_collision(units[index].model->file) ||
                    !unit_filter_select(index)) {
                    continue;
                }
                for (unsigned short part = 0; part < UNIT_PARTS; part++) {
                    __declspec(align(16)) Vector position = {0.0F, 0.0F, 0.0F,
                                                             1.0F};
                    if (!units[index].part_used[part] ||
                        !unit_filter_select_part(part)) {
                        continue;
                    }
                    __declspec(align(16)) Matrix rotation;
                    matrix_base_get(&rotation);
                    matrix_load_at(&units[index].matrices[0],
                                   units[index].position);
                    matrix_product(
                        &matrix_current,
                        &units[index].matrices[UNIT_OWN_MATRICES + part],
                        &matrix_current);
                    position.x = matrix_current.m[12];
                    position.y = matrix_current.m[13];
                    position.z = matrix_current.m[14];
                    matrix_copy_rotation(rotation.m, matrix_current.m);
                    int hit = mesh_sphere_hits_facing(
                        query->sphere, units[index].model, MESH_NO_STAGE,
                        MESH_NO_PIECE, query->mode,
                        units[index].part_entries[part], &position.x, &rotation,
                        *test_only, direction);
                    if (query->sight && hit && mesh_hit_passable == 1) {
                        hit = 0;
                    }
                    if (hit) {
                        if (*test_only) {
                            return hit;
                        }
                        sphere_query_keep_hits(query, QUERY_HIT_OBJECT, index,
                                               part);
                    }
                }
            }
        }
        if (query->flags & QUERY_STAGES) {
            matrix_load(to_map);
            Vector centre;
            point_transform_inline(&centre.x, query->sphere, &matrix_current);
            centre.w = query->sphere[3];
            // add size and reach before the offset. the result can round
            // differently from box_near_sphere
            float reach = centre.w + MESH_BOX_MARGIN;
            float x = bounds.corner.x - centre.x;
            if ((bounds.size.x + reach) + x < 0.0F || x - reach > 0.0F) {
                continue;
            }
            float y = bounds.corner.y - centre.y;
            if ((bounds.size.y + reach) + y < 0.0F || y - reach > 0.0F) {
                continue;
            }
            float z = bounds.corner.z - centre.z;
            if ((bounds.size.z + reach) + z < 0.0F || z - reach > 0.0F) {
                continue;
            }
            for (unsigned char stage = 0; stage < STAGES; stage++) {
                if (!stages[stage].used ||
                    !model_file_collision(stages[stage].model->file)) {
                    continue;
                }
                for (unsigned short piece = 0; piece < stages[stage].count;
                     piece++) {
                    if (!stages[stage].pieces[piece].used ||
                        stages[stage].pieces[piece].room != room ||
                        !room_filter_select_piece(piece)) {
                        continue;
                    }
                    int hit = mesh_sphere_hits_facing(
                        query->sphere, stages[stage].model, stage, piece,
                        query->mode, stages[stage].pieces[piece].mesh,
                        stages[stage].pieces[piece].point,
                        &stages[stage].pieces[piece].matrix, *test_only,
                        direction);
                    if (query->sight && hit && mesh_hit_passable == 1) {
                        hit = 0;
                    }
                    if (hit) {
                        if (*test_only) {
                            return hit;
                        }
                        sphere_query_keep_hits(query, QUERY_HIT_STAGE, stage,
                                               piece);
                    }
                }
            }
        }
    }
    if (kept_count) {
        sphere_query_write(query);
    }
    return kept_count;
}

void sphere_query_keep_hits(SphereQuery *query, unsigned char kind,
                            unsigned char index, unsigned short part)
{
    for (int i = 0; i < MESH_SLOTS; i++) {
        if (!mesh_slots_used[i]) {
            continue;
        }
        if (mesh_slot_passed_over(query->sight, 0, i)) {
            continue;
        }
        if (kept_count < QUERY_HITS) {
            kept_set_from_slot_triangle(kind, index, part, kept_count, i);
            kept_count++;
        } else {
            int farthest = 0;
            float most = kept_distances_squared[0];
            for (int j = 0; j < QUERY_HITS; j++) {
                if (kept_distances_squared[j] > most) {
                    farthest = j;
                    most = kept_distances_squared[j];
                }
            }
            if (kept_distances_squared[farthest] >
                mesh_slot_distances_squared[i]) {
                kept_set_from_slot_triangle(kind, index, part, farthest, i);
            }
        }
    }
}

void kept_set_from_slot_triangle(unsigned char kind, unsigned char index,
                                 unsigned char part, int to, int from)
{
    kept_kinds[to] = kind;
    kept_indexes[to] = index;
    kept_parts[to] = part;
    kept_distances_squared[to] = mesh_slot_distances_squared[from];
    vector_copy(&kept_points[to], &mesh_slot_points[from]);
    vector_copy(&kept_normals[to], &mesh_slot_normals[from]);
    kept_depths[to] = mesh_slot_depths[from];
    kept_surfaces[to] =
        ((mesh_slot_passable[from] == 1) << SURFACE_PASSABLE_SHIFT) |
        (mesh_slot_kinds[from] << SURFACE_MESH_KIND_SHIFT) |
        mesh_slot_group_kinds[from];
    matrix_copy(&kept_corners[to], &mesh_slot_corners[from]);
}

void sphere_query_write(SphereQuery *out)
{
    char left[QUERY_HITS];
    int count = kept_count;
    if (out->capacity < kept_count) {
        count = out->capacity;
    }
    memset(left, 1, sizeof(left));
    for (int i = 0; i < count; i++) {
        int found;
        float best;
        for (found = 0; found < kept_count; found++) {
            if (left[found]) {
                best = kept_distances_squared[found];
                break;
            }
        }
        for (int j = 0; j < kept_count; j++) {
            if (left[j] && best > kept_distances_squared[j]) {
                best = kept_distances_squared[j];
                found = j;
            }
        }
        left[found] = 0;
        if (out->kinds) {
            out->kinds[i] = kept_kinds[found];
        }
        if (out->indexes) {
            out->indexes[i] = kept_indexes[found];
        }
        if (out->parts) {
            out->parts[i] = kept_parts[found];
        }
        if (out->points) {
            out->points[i].x = kept_points[found].x;
            out->points[i].y = kept_points[found].y;
            out->points[i].z = kept_points[found].z;
            out->points[i].w = 1.0F;
        }
        if (out->normals) {
            out->normals[i].x = kept_normals[found].x;
            out->normals[i].y = kept_normals[found].y;
            out->normals[i].z = kept_normals[found].z;
            out->normals[i].w = 1.0F;
        }
        if (out->depths) {
            out->depths[i] = kept_depths[found];
        }
        if (out->surfaces) {
            out->surfaces[i] = kept_surfaces[found];
        }
        if (out->corners) {
            matrix_copy(&out->corners[i], &kept_corners[found]);
        }
    }
    kept_count = count;
}

unsigned char edge_query_run(EdgeQuery *query)
{
    memset(kept_kinds, 0, sizeof(kept_kinds));
    kept_count = 0;
    int next = 0;
    for (int room = active_rooms[next++]; room != ROOMS;
         room = active_rooms[next++]) {
        struct {
            Vector position;
            AxisBox bounds;
        } work;
        Matrix *from_world;
        if (room_frame(room, &work.bounds, 0, &from_world) !=
            ROOM_FRAME_IN_REACH) {
            break;
        }
        const Matrix *to_map = from_world;
        if (query->flags & QUERY_OBJECTS) {
            unsigned char *listed = rooms[(unsigned char)room].objects;
            unsigned char index;
            while ((index = *listed++) != UNIT_NONE) {
                if (query->skip == index) {
                    continue;
                }
                if (units[index].family != UNIT_OBJECT ||
                    !model_file_collision(units[index].model->file)) {
                    continue;
                }
                for (unsigned char part = 0; part < UNIT_PARTS; part++) {
                    Vector *const &position = &work.position;
                    position->x = 0.0F;
                    position->y = 0.0F;
                    position->z = 0.0F;
                    position->w = 1.0F;
                    if (!units[index].part_used[part]) {
                        continue;
                    }
                    __declspec(align(16)) Matrix rotation;
                    matrix_base_get(&rotation);
                    matrix_load_at(&units[index].matrices[0],
                                   units[index].position);
                    matrix_product(
                        &matrix_current,
                        &units[index].matrices[UNIT_OWN_MATRICES + part],
                        &matrix_current);
                    position->x = matrix_current.m[12];
                    position->y = matrix_current.m[13];
                    position->z = matrix_current.m[14];
                    matrix_copy_rotation_inline(rotation.m, matrix_current.m);
                    int count = piece_edges_near(
                        units[index].model, MESH_NO_PIECE, MESH_NO_STAGE,
                        query->sphere, units[index].part_entries[part],
                        &rotation, query->kind, query->side,
                        edge_candidate_distances_squared, edge_candidate_points,
                        edge_candidates);
                    if (count) {
                        edge_query_keep_edges(QUERY_HIT_OBJECT, count);
                    }
                }
            }
        }
        if (query->flags & QUERY_STAGES) {
            matrix_load(to_map);
            Vector centre;
            point_transform_inline(&centre.x, &query->sphere->x,
                                   &matrix_current);
            centre.w = query->sphere->w;
            // add size and reach before the offset. the result can round
            // differently from box_near_sphere
            float reach = centre.w + MESH_BOX_MARGIN;
            float x = work.bounds.corner.x - centre.x;
            if ((work.bounds.size.x + reach) + x < 0.0F || x - reach > 0.0F) {
                continue;
            }
            float y = work.bounds.corner.y - centre.y;
            if ((work.bounds.size.y + reach) + y < 0.0F || y - reach > 0.0F) {
                continue;
            }
            float z = work.bounds.corner.z - centre.z;
            if ((work.bounds.size.z + reach) + z < 0.0F || z - reach > 0.0F) {
                continue;
            }
            for (unsigned char stage = 0; stage < STAGES; stage++) {
                if (!stages[stage].used ||
                    !model_file_collision(stages[stage].model->file)) {
                    continue;
                }
                for (unsigned short piece = 0; piece < stages[stage].count;
                     piece++) {
                    if (!stages[stage].pieces[piece].used ||
                        stages[stage].pieces[piece].room != room) {
                        continue;
                    }
                    int count = piece_edges_near(
                        stages[stage].model, piece, stage, query->sphere,
                        stages[stage].pieces[piece].mesh,
                        &stages[stage].pieces[piece].matrix, query->kind,
                        query->side, edge_candidate_distances_squared,
                        edge_candidate_points, edge_candidates);
                    if (count) {
                        edge_query_keep_edges(QUERY_HIT_STAGE, count);
                    }
                }
            }
        }
    }
    if (kept_count) {
        edge_query_write(query);
    }
    return kept_count;
}

void edge_query_keep_edges(unsigned char kind, int count)
{
    for (int i = 0; i < count; i++) {
        if (kept_count < QUERY_HITS) {
            kept_set_from_edge(kind, i, kept_count);
            kept_count++;
        } else {
            // @bug logic: the comparison uses stale segment or sphere distances
            // instead of the edge arrays. once QUERY_HITS slots fill, distance
            // no longer determines which edges survive. every accepted edge
            // overwrites the same slot
            int farthest = 0;
            float most = kept_distances_squared[0];
            for (int j = 0; j < QUERY_HITS; j++) {
                if (kept_distances_squared[j] > most) {
                    farthest = j;
                    most = kept_distances_squared[j];
                }
            }
            if (kept_distances_squared[farthest] >
                mesh_slot_distances_squared[i]) {
                kept_set_from_edge(kind, i, farthest);
            }
        }
    }
}

// @hack link: removing inline changes edge_query_keep_edges
inline void kept_set_from_edge(unsigned char kind, int from, int to)
{
    kept_kinds[to] = kind;
    kept_edge_distances_squared[to] = edge_candidate_distances_squared[from];
    vector_copy(&kept_edge_points[to], &edge_candidate_points[from]);
    kept_edges[to] = edge_candidates[from];
}

void edge_query_write(EdgeQuery *out)
{
    char left[QUERY_HITS];
    int count = kept_count;
    if (out->capacity < kept_count) {
        count = out->capacity;
    }
    memset(left, 1, sizeof(left));
    for (int i = 0; i < count; i++) {
        int found;
        float best;
        for (found = 0; found < kept_count; found++) {
            if (left[found]) {
                best = kept_edge_distances_squared[found];
                break;
            }
        }
        for (int j = 0; j < kept_count; j++) {
            if (left[j] && best > kept_edge_distances_squared[j]) {
                best = kept_edge_distances_squared[j];
                found = j;
            }
        }
        left[found] = 0;
        // @bug logic: copying edge i instead of the nearest remaining edge at
        // found preserves insertion order
        if (out->kinds) {
            out->kinds[i] = kept_kinds[i];
        }
        if (out->points) {
            out->points[i] = kept_edge_points[i];
        }
        if (out->edges) {
            out->edges[i] = kept_edges[i];
        }
        if (out->distances) {
            out->distances[i] = sqrt(kept_edge_distances_squared[i]);
        }
    }
    kept_count = count;
}

// return 1 if the query skips this mesh kind
int mesh_slot_passed_over(unsigned char sight, unsigned char pass_8_to_13,
                          int slot)
{
    int result = 0;
    switch (mesh_slot_kinds[slot]) {
    case MESH_KIND_SIGHT_AND_FOES: {
        bool foe = false;
        if (probe_unit && probe_unit->family == UNIT_CHARACTER) {
            CharacterInfo *info = &character_infos[probe_unit->record];
            if (info->in_use == 1 && info->side == SIDE_FOE) {
                foe = true;
            }
        }
        if (!sight) {
            if (!foe) {
                result = 1;
            } else {
                result = 0;
            }
        } else {
            result = 0;
        }
        break;
    }
    case MESH_KIND_SIGHT_ONLY:
        if (!sight) {
            result = 1;
        } else {
            result = 0;
        }
        break;
    }
    if (!result && pass_8_to_13 &&
        mesh_slot_kinds[slot] >= MESH_KIND_NOT_GROUND &&
        mesh_slot_kinds[slot] <= MESH_KIND_SIGHT_AND_FOES) {
        result = 1;
    }
    if (!result && probe_unit && probe_unit->family == UNIT_ITEM &&
        !item_may_meet_surface(probe_unit->kind, mesh_slot_kinds[slot])) {
        result = 1;
    }
    return result;
}

void placed_meshes_collect_objects(void)
{
    placed_object_mesh_count = 0;
    int next = 0;
    for (unsigned short room = active_rooms[next++]; room != ROOMS;
         room = active_rooms[next++]) {
        unsigned char *listed = rooms[(unsigned char)room].objects;
        unsigned char index;
        while ((index = *listed) != UNIT_NONE) {
            Unit *unit = &units[index];
            listed++;
            if (unit->family != UNIT_OBJECT ||
                !model_file_collision(unit->model->file)) {
                continue;
            }
            Model *model = unit->model;
            for (unsigned short part = 0; part < UNIT_PARTS; part++) {
                if (!unit->part_used[part]) {
                    continue;
                }
                CollisionMesh *mesh =
                    model_collision_mesh(model, unit->part_entries[part]);
                if (!mesh) {
                    continue;
                }
                // @bug memory: excess meshes overwrite
                // edge_candidate_distances_squared first. later queries read
                // the overflow as mesh entries
                PlacedMesh *placed =
                    &placed_object_meshes[placed_object_mesh_count];
                placed->mesh = mesh;
                placed->index = index;
                placed->part = part;
                placed_object_mesh_count++;
            }
        }
    }
}

void placed_meshes_collect_pieces(void)
{
    placed_piece_mesh_count = 0;
    int next = 0;
    for (unsigned short room = active_rooms[next++]; room != ROOMS;
         room = active_rooms[next++]) {
        for (unsigned char i = 0; i < STAGES; i++) {
            Stage *stage = &stages[i];
            if (!stage->used || !model_file_collision(stage->model->file)) {
                continue;
            }
            Model *model = stage->model;
            for (unsigned short j = 0; j < stage->count; j++) {
                StagePiece *piece = &stage->pieces[j];
                if (!piece->used || piece->room != room) {
                    continue;
                }
                CollisionMesh *mesh = model_collision_mesh(model, piece->mesh);
                if (!mesh) {
                    continue;
                }
                // @bug memory: excess meshes overwrite kept_count first. later
                // queries read the overflow as mesh entries
                PlacedMesh *placed =
                    &placed_piece_meshes[placed_piece_mesh_count];
                placed->mesh = mesh;
                placed->index = i;
                placed->part = j;
                placed_piece_mesh_count++;
            }
        }
    }
}

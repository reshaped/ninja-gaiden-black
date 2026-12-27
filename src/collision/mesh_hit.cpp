#include <math.h>
#include <stddef.h>
#include "collision/box.h"
#include "collision/filter.h"
#include "collision/mesh.h"
#include "collision/stage.h"
#include "math/box.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "stage/stage.h"
#include "system/compiler.h"

// signed edge test in the u,v plane. multiplying by the remaining normal
// component gives a negative result outside the edge from a to b
#define EDGE_SIDE(a, b, p, u, v)                                               \
    (((b)->v - (a)->v) * ((a)->u - (p).u) -                                    \
     ((a)->v - (p).v) * ((b)->u - (a)->u))

// triangle tests work in mesh coordinates. after testing the mesh, the nearest
// hit replaces the last triangle's result in world coordinates
Vector mesh_hit_normal;

Vector mesh_hit_point;

Matrix mesh_hit_corners;

float line_nearest_y;

float line_nearest_along;

float line_nearest_x;

float line_nearest_z;

unsigned char mesh_hit_group_kind;

unsigned char mesh_hit_kind;

// set if the last mesh test found a hit
int mesh_hit_found;

float mesh_hit_depth;

float mesh_hit_distance_squared;

bool segment_near_box(const AxisBox *box, const Vector *from, const Vector *to);
int segment_hits_triangle(unsigned char mode, Vector **corners,
                          const Vector *plane, const Vector *from,
                          const Vector *to);
int sphere_meets_triangle(Vector **corners, const Vector *sphere, char mode,
                          const Vector *plane);
int sphere_meets_triangle_front_depth(Vector **corners, const Vector *sphere,
                                      char mode, const Vector *plane);
void mesh_slots_clear(void);
void mesh_slots_add(void);

// transform the current hit and all occupied slots
__forceinline void mesh_hit_and_slots_transform(void)
{
    matrix_current_transform_point_in_place(&mesh_hit_point.x);
    matrix_current_transform_point_in_place(&mesh_hit_corners.m[0]);
    matrix_current_transform_point_in_place(&mesh_hit_corners.m[4]);
    matrix_current_transform_point_in_place(&mesh_hit_corners.m[8]);
    matrix_current_transform_direction_in_place(&mesh_hit_normal.x);
    for (int i = 0; i < MESH_SLOTS; i++) {
        if (mesh_slots_used[i]) {
            matrix_current_transform_point_in_place(&mesh_slot_points[i].x);
            matrix_current_transform_point_in_place(&mesh_slot_corners[i].m[0]);
            matrix_current_transform_point_in_place(&mesh_slot_corners[i].m[4]);
            matrix_current_transform_point_in_place(&mesh_slot_corners[i].m[8]);
            matrix_current_transform_direction_in_place(
                &mesh_slot_normals[i].x);
        }
    }
}

// include points on the boundary
static inline bool point_in_box(const Vector *point, const Vector *low,
                                const Vector *high)
{
    if (!(0.0F >= (low->x - point->x) * (high->x - point->x))) {
        return false;
    }
    if (!(0.0F >= (low->y - point->y) * (high->y - point->y))) {
        return false;
    }
    if (!(0.0F >= (low->z - point->z) * (high->z - point->z))) {
        return false;
    }
    return true;
}

// @hack spelling: keep both face tests inline for queries that need no hit
// position
static __forceinline bool
low_face_crossed_nested(const Vector *from, const Vector *to, const Vector *low,
                        const Vector *high, int axis, int u, int v)
{
    const float *from_axes = &from->x;
    const float *to_axes = &to->x;
    float face = (&low->x)[axis];
    float to_outside = -(to_axes[axis] - face);
    float from_outside = -(from_axes[axis] - face);
    if (!(0.0F >= from_outside * to_outside)) {
        return false;
    }
    if (to_outside == from_outside) {
        return false;
    }
    float along = to_outside / (from_outside - to_outside);
    float crossing[3];
    crossing[0] = (to_axes[0] - from_axes[0]) * along + to_axes[0];
    crossing[1] = (to_axes[1] - from_axes[1]) * along + to_axes[1];
    crossing[2] = (to_axes[2] - from_axes[2]) * along + to_axes[2];
    if (0.0F >= ((&high->x)[u] - crossing[u]) * ((&low->x)[u] - crossing[u])) {
        if (!(0.0F >=
              ((&high->x)[v] - crossing[v]) * ((&low->x)[v] - crossing[v]))) {
            return false;
        }
        return true;
    }
    return false;
}

static __forceinline bool high_face_crossed_nested(const Vector *from,
                                                   const Vector *to,
                                                   const Vector *low,
                                                   const Vector *high, int axis,
                                                   int u, int v)
{
    const float *from_axes = &from->x;
    const float *to_axes = &to->x;
    float face = (&high->x)[axis];
    float to_outside = to_axes[axis] - face;
    float from_outside = from_axes[axis] - face;
    if (!(0.0F >= from_outside * to_outside)) {
        return false;
    }
    if (to_outside == from_outside) {
        return false;
    }
    float along = to_outside / (from_outside - to_outside);
    float crossing[3];
    crossing[0] = (to_axes[0] - from_axes[0]) * along + to_axes[0];
    crossing[1] = (to_axes[1] - from_axes[1]) * along + to_axes[1];
    crossing[2] = (to_axes[2] - from_axes[2]) * along + to_axes[2];
    if (0.0F >= ((&high->x)[u] - crossing[u]) * ((&low->x)[u] - crossing[u])) {
        if (!(0.0F >=
              ((&high->x)[v] - crossing[v]) * ((&low->x)[v] - crossing[v]))) {
            return false;
        }
        return true;
    }
    return false;
}

// intersect the lower face perpendicular to axis. endpoints on the face count,
// coplanar segments do not. hit is optional
static __forceinline bool low_face_crossed(Vector *hit, const Vector *from,
                                           const Vector *to, const Vector *low,
                                           const Vector *high, int axis, int u,
                                           int v)
{
    const float *from_axes = &from->x;
    const float *to_axes = &to->x;
    float face = (&low->x)[axis];
    float to_outside = -(to_axes[axis] - face);
    float from_outside = -(from_axes[axis] - face);
    if (!(0.0F >= from_outside * to_outside)) {
        return false;
    }
    if (to_outside == from_outside) {
        return false;
    }
    float along = to_outside / (from_outside - to_outside);
    float crossing[3];
    crossing[0] = (to_axes[0] - from_axes[0]) * along + to_axes[0];
    crossing[1] = (to_axes[1] - from_axes[1]) * along + to_axes[1];
    crossing[2] = (to_axes[2] - from_axes[2]) * along + to_axes[2];
    if (!(0.0F >=
          ((&low->x)[u] - crossing[u]) * ((&high->x)[u] - crossing[u]))) {
        return false;
    }
    if (!(0.0F >=
          ((&low->x)[v] - crossing[v]) * ((&high->x)[v] - crossing[v]))) {
        return false;
    }
    if (hit) {
        point_set(hit, crossing[0], crossing[1], crossing[2]);
    }
    return true;
}

static __forceinline bool high_face_crossed(Vector *hit, const Vector *from,
                                            const Vector *to, const Vector *low,
                                            const Vector *high, int axis, int u,
                                            int v)
{
    const float *from_axes = &from->x;
    const float *to_axes = &to->x;
    float face = (&high->x)[axis];
    float to_outside = to_axes[axis] - face;
    float from_outside = from_axes[axis] - face;
    if (!(0.0F >= from_outside * to_outside)) {
        return false;
    }
    if (to_outside == from_outside) {
        return false;
    }
    float along = to_outside / (from_outside - to_outside);
    float crossing[3];
    crossing[0] = (to_axes[0] - from_axes[0]) * along + to_axes[0];
    crossing[1] = (to_axes[1] - from_axes[1]) * along + to_axes[1];
    crossing[2] = (to_axes[2] - from_axes[2]) * along + to_axes[2];
    if (!(0.0F >=
          ((&low->x)[u] - crossing[u]) * ((&high->x)[u] - crossing[u]))) {
        return false;
    }
    if (!(0.0F >=
          ((&low->x)[v] - crossing[v]) * ((&high->x)[v] - crossing[v]))) {
        return false;
    }
    if (hit) {
        point_set(hit, crossing[0], crossing[1], crossing[2]);
    }
    return true;
}

static __forceinline void mesh_slot_fill(int slot)
{
    mesh_slots_used[slot] = 1;
    vector_copy(&mesh_slot_points[slot], &mesh_hit_point);
    vector_copy(&mesh_slot_normals[slot], &mesh_hit_normal);
    mesh_slot_distances_squared[slot] = mesh_hit_distance_squared;
    mesh_slot_depths[slot] = mesh_hit_depth;
    mesh_slot_kinds[slot] = mesh_hit_kind;
    mesh_slot_passable[slot] = mesh_hit_passable;
    mesh_slot_group_kinds[slot] = mesh_hit_group_kind;
    matrix_copy(&mesh_slot_corners[slot], &mesh_hit_corners);
}

// a successful test always fills slot 0
static __forceinline void mesh_hit_take_nearest(void)
{
    float least = mesh_slot_distances_squared[0];
    int nearest = 0;
    for (int i = 1; i < MESH_SLOTS; i++) {
        if (mesh_slots_used[i] && least > mesh_slot_distances_squared[i]) {
            least = mesh_slot_distances_squared[i];
            nearest = i;
        }
    }
    vector_copy(&mesh_hit_point, &mesh_slot_points[nearest]);
    vector_copy(&mesh_hit_normal, &mesh_slot_normals[nearest]);
    mesh_hit_distance_squared = mesh_slot_distances_squared[nearest];
    mesh_hit_depth = mesh_slot_depths[nearest];
    mesh_hit_kind = mesh_slot_kinds[nearest];
    mesh_hit_passable = mesh_slot_passable[nearest];
    mesh_hit_group_kind = mesh_slot_group_kinds[nearest];
    matrix_copy(&mesh_hit_corners, &mesh_slot_corners[nearest]);
}

int mesh_segment_hits(unsigned char stage, unsigned short piece,
                      unsigned char mode, const float *from, const float *to,
                      float *position, const Matrix *matrix, char test_only,
                      CollisionMesh *mesh)
{
    Vector mesh_from;
    Vector mesh_to;
    mesh_hit_found = 0;
    if (piece == MESH_NO_PIECE) {
        matrix_load_at(matrix, position);
        matrix_invert_rigid();
        matrix_current_transform_point(&mesh_from.x, from);
        mesh_from.w = 1.0F;
        matrix_current_transform_point(&mesh_to.x, to);
        mesh_to.w = 1.0F;
        if (!segment_near_box(&mesh->box, &mesh_from, &mesh_to)) {
            return 0;
        }
    } else {
        StageCollision *collision = stages[stage].collision;
        if (!collision) {
            return 0;
        }
        if (!segment_near_box(&collision->pieces[piece].box,
                              (const Vector *)from, (const Vector *)to)) {
            return 0;
        }
        matrix_load(&collision->pieces[piece].inverse);
        matrix_current_transform_point(&mesh_from.x, from);
        mesh_from.w = 1.0F;
        matrix_current_transform_point(&mesh_to.x, to);
        mesh_to.w = 1.0F;
    }
    mesh_slots_clear();
    CollisionMeshGroup *next = mesh->groups;
    for (unsigned short i = 0; i < mesh->group_count; i++) {
        CollisionMeshGroup *group = next;
        next = (CollisionMeshGroup *)((char *)mesh + group->next);
        if (!mesh_filter_allows(i)) {
            continue;
        }
        if (!segment_near_box(&group->box, &mesh_from, &mesh_to)) {
            continue;
        }
        Vector *planes = (Vector *)((char *)mesh + group->planes);
        Vector *points = (Vector *)((char *)mesh + group->points);
        for (unsigned short j = 0; j < group->triangle_count; j++) {
            CollisionTriangle *triangle = &group->triangles[j];
            Vector *corners[3];
            corners[0] = &points[triangle->corners[0]];
            corners[1] = &points[triangle->corners[1]];
            corners[2] = &points[triangle->corners[2]];
            Vector *plane = &planes[triangle->plane];
            if (segment_hits_triangle(mode, corners, plane, &mesh_from,
                                      &mesh_to)) {
                mesh_hit_found = 1;
                mesh_hit_kind = mesh->kind;
                mesh_hit_passable = mesh->passable;
                mesh_hit_group_kind = group->kind;
                if (test_only) {
                    return 1;
                }
                point_set((Vector *)&mesh_hit_corners.m[0], corners[0]->x,
                          corners[0]->y, corners[0]->z);
                point_set((Vector *)&mesh_hit_corners.m[4], corners[1]->x,
                          corners[1]->y, corners[1]->z);
                point_set((Vector *)&mesh_hit_corners.m[8], corners[2]->x,
                          corners[2]->y, corners[2]->z);
                point_set((Vector *)&mesh_hit_corners.m[12], 0.0F, 0.0F, 0.0F);
                mesh_slots_add();
            }
        }
    }
    if (mesh_hit_found == 1) {
        mesh_hit_take_nearest();
        if (piece == MESH_NO_PIECE) {
            matrix_load_at(matrix, position);
            mesh_hit_and_slots_transform();
        } else {
            StageCollision *collision = stages[stage].collision;
            if (collision) {
                matrix_load(&collision->pieces[piece].matrix);
                mesh_hit_and_slots_transform();
            }
        }
    }
    return mesh_hit_found;
}

bool segment_near_box(const AxisBox *box, const Vector *from, const Vector *to)
{
    Vector low;
    Vector high;
    int from_greater_x, from_greater_y, from_greater_z;
    low.x = box->corner.x - MESH_BOX_MARGIN;
    if (from->x > to->x) {
        if (low.x > from->x) {
            return false;
        }
        from_greater_x = 1;
    } else {
        if (low.x > to->x) {
            return false;
        }
        from_greater_x = 0;
    }
    low.y = box->corner.y - MESH_BOX_MARGIN;
    if (from->y > to->y) {
        if (low.y > from->y) {
            return false;
        }
        from_greater_y = 1;
    } else {
        if (low.y > to->y) {
            return false;
        }
        from_greater_y = 0;
    }
    low.z = box->corner.z - MESH_BOX_MARGIN;
    if (from->z > to->z) {
        if (low.z > from->z) {
            return false;
        }
        from_greater_z = 1;
    } else {
        if (low.z > to->z) {
            return false;
        }
        from_greater_z = 0;
    }
    high.x = box->corner.x + box->size.x + MESH_BOX_MARGIN;
    if (from_greater_x) {
        if (to->x > high.x) {
            return false;
        }
    } else {
        if (from->x > high.x) {
            return false;
        }
    }
    high.y = box->corner.y + box->size.y + MESH_BOX_MARGIN;
    if (from_greater_y) {
        if (to->y > high.y) {
            return false;
        }
    } else {
        if (from->y > high.y) {
            return false;
        }
    }
    high.z = box->corner.z + box->size.z + MESH_BOX_MARGIN;
    if (from_greater_z) {
        if (to->z > high.z) {
            return false;
        }
    } else {
        if (from->z > high.z) {
            return false;
        }
    }
    if (point_in_box(from, &low, &high)) {
        return true;
    }
    if (point_in_box(to, &low, &high)) {
        return true;
    }
    if (low.z >= from->z) {
        if (low_face_crossed_nested(from, to, &low, &high, AXIS_Z, AXIS_X,
                                    AXIS_Y)) {
            return true;
        }
    } else if (from->z >= high.z) {
        if (high_face_crossed_nested(from, to, &low, &high, AXIS_Z, AXIS_X,
                                     AXIS_Y)) {
            return true;
        }
    }
    if (low.y >= from->y) {
        if (low_face_crossed_nested(from, to, &low, &high, AXIS_Y, AXIS_X,
                                    AXIS_Z)) {
            return true;
        }
    } else if (from->y >= high.y) {
        if (high_face_crossed_nested(from, to, &low, &high, AXIS_Y, AXIS_X,
                                     AXIS_Z)) {
            return true;
        }
    }
    if (low.x >= from->x) {
        if (low_face_crossed_nested(from, to, &low, &high, AXIS_X, AXIS_Y,
                                    AXIS_Z)) {
            return true;
        }
    } else if (from->x >= high.x) {
        if (high_face_crossed_nested(from, to, &low, &high, AXIS_X, AXIS_Y,
                                     AXIS_Z)) {
            return true;
        }
    }
    return false;
}

bool segment_box_hit(const AxisBox *box, const Vector *from, const Vector *to,
                     Vector *hit)
{
    Vector low;
    Vector high;
    vector_copy3(&low, &box->corner);
    high.x = box->corner.x + box->size.x;
    high.y = box->corner.y + box->size.y;
    high.z = box->corner.z + box->size.z;
    if (!hit) {
        if (point_in_box(from, &low, &high)) {
            return true;
        }
        if (point_in_box(to, &low, &high)) {
            return true;
        }
    } else if (point_in_box(from, &low, &high) &&
               point_in_box(to, &low, &high)) {
        point_set(hit, from->x, from->y, from->z);
        return true;
    }
    // without a requested hit point, both endpoints are outside here. only
    // faces on the starting side can be entry faces
    if ((hit || from->z <= low.z) &&
        low_face_crossed(hit, from, to, &low, &high, AXIS_Z, AXIS_X, AXIS_Y)) {
        return true;
    }
    if ((hit || from->z >= high.z) &&
        high_face_crossed(hit, from, to, &low, &high, AXIS_Z, AXIS_X, AXIS_Y)) {
        return true;
    }
    if ((hit || from->y <= low.y) &&
        low_face_crossed(hit, from, to, &low, &high, AXIS_Y, AXIS_X, AXIS_Z)) {
        return true;
    }
    if ((hit || from->y >= high.y) &&
        high_face_crossed(hit, from, to, &low, &high, AXIS_Y, AXIS_X, AXIS_Z)) {
        return true;
    }
    if ((hit || from->x <= low.x) &&
        low_face_crossed(hit, from, to, &low, &high, AXIS_X, AXIS_Y, AXIS_Z)) {
        return true;
    }
    if ((hit || from->x >= high.x) &&
        high_face_crossed(hit, from, to, &low, &high, AXIS_X, AXIS_Y, AXIS_Z)) {
        return true;
    }
    return false;
}

// tolerate this much error on either side of an edge
#define EDGE_SIDE_TOLERANCE 0.00001F

// reject parallel segments. front-face tests require a start in front of the
// plane and an end on or behind it. two-sided tests also accept the reverse. on
// success record the point, normal, squared distance and depth
int segment_hits_triangle(unsigned char mode, Vector **corners,
                          const Vector *plane, const Vector *from,
                          const Vector *to)
{
    float normal_x = plane->x;
    float normal_y = plane->y;
    float normal_z = plane->z;
    float plane_w = plane->w;
    float to_side =
        to->x * normal_x + to->y * normal_y + to->z * normal_z + plane_w;
    if (mode == MESH_FRONT && to_side > 0.0F) {
        return 0;
    }
    float from_side =
        from->x * normal_x + from->y * normal_y + from->z * normal_z + plane_w;
    if (mode == MESH_FRONT) {
        if (0.0F >= from_side) {
            return 0;
        }
    } else if (mode == MESH_EITHER_SIDE) {
        if (from_side * to_side > 0.0F) {
            return 0;
        }
    }
    if (to_side == from_side) {
        return 0;
    }
    // project along the largest component of the normal
    int axis = AXIS_X;
    float ax = ABS(normal_x);
    float ay = ABS(normal_y);
    float az = ABS(normal_z);
    Vector crossing;
    crossing.x = (to->x - from->x) * (to_side / (from_side - to_side)) + to->x;
    crossing.y = (to->y - from->y) * (to_side / (from_side - to_side)) + to->y;
    crossing.z = (to->z - from->z) * (to_side / (from_side - to_side)) + to->z;
    if (ay > ax) {
        if (ay > az) {
            axis = AXIS_Y;
        } else {
            axis = AXIS_Z;
        }
    } else if (az > ax) {
        if (az > ay) {
            axis = AXIS_Z;
        } else {
            axis = AXIS_Y;
        }
    }
    const Vector *first;
    switch (axis) {
    case AXIS_X: {
        first = corners[0];
        float side = EDGE_SIDE(first, corners[1], crossing, y, z);
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_x) {
                return 0;
            }
        }
        side = EDGE_SIDE(corners[1], corners[2], crossing, y, z);
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_x) {
                return 0;
            }
        }
        side = EDGE_SIDE(corners[2], first, crossing, y, z);
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_x) {
                return 0;
            }
        }
        break;
    }
    case AXIS_Y: {
        first = corners[0];
        float side = EDGE_SIDE(first, corners[1], crossing, z, x);
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_y) {
                return 0;
            }
        }
        side = EDGE_SIDE(corners[1], corners[2], crossing, z, x);
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_y) {
                return 0;
            }
        }
        side = EDGE_SIDE(corners[2], first, crossing, z, x);
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_y) {
                return 0;
            }
        }
        break;
    }
    case AXIS_Z: {
        first = corners[0];
        float side = EDGE_SIDE(first, corners[1], crossing, x, y);
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_z) {
                return 0;
            }
        }
        side = EDGE_SIDE(corners[1], corners[2], crossing, x, y);
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_z) {
                return 0;
            }
        }
        float across = (first->x - corners[2]->x);
        side = (first->y - corners[2]->y) * (corners[2]->x - crossing.x) -
               (corners[2]->y - crossing.y) * across;
        if (side <= -EDGE_SIDE_TOLERANCE || side >= EDGE_SIDE_TOLERANCE) {
            if (0.0F > side * normal_z) {
                return 0;
            }
        }
        break;
    }
    }
    float distance_squared = (from->x - crossing.x) * (from->x - crossing.x) +
                             (from->y - crossing.y) * (from->y - crossing.y) +
                             (from->z - crossing.z) * (from->z - crossing.z);
    mesh_hit_distance_squared = distance_squared;
    mesh_hit_depth = vector_distance(from, to) - sqrt(distance_squared);
    point_set(&mesh_hit_point, crossing.x, crossing.y, crossing.z);
    point_set(&mesh_hit_normal, normal_x, normal_y, normal_z);
    return 1;
}

int mesh_sphere_hits(unsigned char stage, unsigned short piece,
                     unsigned char mode, const float *sphere, float *position,
                     const Matrix *matrix, char test_only, CollisionMesh *mesh)
{
    Vector centre;
    mesh_hit_found = 0;
    if (piece == MESH_NO_PIECE) {
        matrix_load_at(matrix, position);
        matrix_invert_rigid();
        matrix_current_transform_point(&centre.x, sphere);
        centre.w = sphere[3];
        if (!box_near_sphere(&mesh->box, &centre)) {
            return 0;
        }
    } else {
        StageCollision *collision = stages[stage].collision;
        if (!collision) {
            return 0;
        }
        if (!box_near_sphere(&collision->pieces[piece].box,
                             (const Vector *)sphere)) {
            return 0;
        }
        matrix_load(&collision->pieces[piece].inverse);
        matrix_current_transform_point(&centre.x, sphere);
        centre.w = sphere[3];
    }
    mesh_slots_clear();
    CollisionMeshGroup *next = mesh->groups;
    for (unsigned short i = 0; i < mesh->group_count; i++) {
        Vector *points = 0;
        Vector *planes = 0;
        CollisionMeshGroup *group = next;
        next = (CollisionMeshGroup *)((char *)mesh + group->next);
        if (!mesh_filter_allows(i)) {
            continue;
        }
        if (!box_near_sphere(&group->box, &centre)) {
            continue;
        }
        planes = (Vector *)((char *)mesh + group->planes);
        points = (Vector *)((char *)mesh + group->points);
        for (unsigned short j = 0; j < group->triangle_count; j++) {
            CollisionTriangle *triangle = &group->triangles[j];
            Vector *corners[3];
            corners[0] = &points[triangle->corners[0]];
            corners[1] = &points[triangle->corners[1]];
            corners[2] = &points[triangle->corners[2]];
            Vector *plane = &planes[triangle->plane];
            if (sphere_meets_triangle(corners, &centre, mode, plane)) {
                mesh_hit_found = 1;
                mesh_hit_kind = mesh->kind;
                mesh_hit_passable = mesh->passable;
                mesh_hit_group_kind = group->kind;
                if (test_only) {
                    return 1;
                }
                point_set((Vector *)&mesh_hit_corners.m[0], corners[0]->x,
                          corners[0]->y, corners[0]->z);
                point_set((Vector *)&mesh_hit_corners.m[4], corners[1]->x,
                          corners[1]->y, corners[1]->z);
                point_set((Vector *)&mesh_hit_corners.m[8], corners[2]->x,
                          corners[2]->y, corners[2]->z);
                point_set((Vector *)&mesh_hit_corners.m[12], 0.0F, 0.0F, 0.0F);
                mesh_slots_add();
            }
        }
    }
    if (mesh_hit_found == 1) {
        mesh_hit_take_nearest();
        if (piece == MESH_NO_PIECE) {
            matrix_load_at(matrix, position);
            mesh_hit_and_slots_transform();
        } else {
            StageCollision *collision = stages[stage].collision;
            if (collision) {
                matrix_load(&collision->pieces[piece].matrix);
                mesh_hit_and_slots_transform();
            }
        }
    }
    return mesh_hit_found;
}

int mesh_sphere_hits_facing(const float *sphere, Model *model,
                            unsigned char stage, unsigned short piece,
                            unsigned char mode, unsigned short index,
                            float *position, const Matrix *matrix,
                            char test_only, const float *direction)
{
    Vector centre;
    Vector toward;
    mesh_hit_found = 0;
    if (!model) {
        return 0;
    }
    // @hack redundant: compiler barrier after the lookup
    CollisionMesh *mesh;
    ModelFile *section = model_file_collision(model->file);
    if (section) {
        mesh = (CollisionMesh *)pack_entry(&section->pack, index);
    } else {
        mesh = 0;
    }
    _ReadWriteBarrier();
    if (!mesh) {
        return 0;
    }
    if (piece == MESH_NO_PIECE) {
        matrix_load_at(matrix, position);
        matrix_invert_rigid();
        matrix_current_transform_point(&centre.x, sphere);
        centre.w = sphere[3];
        matrix_current_transform_direction(&toward.x, direction);
        AxisBox box;
        if (!model_mesh_box(model, index, &box)) {
            return 0;
        }
        if (!box_near_sphere(&box, &centre)) {
            return 0;
        }
    } else {
        StageCollision *collision = stages[stage].collision;
        if (!collision) {
            return 0;
        }
        if (!box_near_sphere(&collision->pieces[piece].box,
                             (const Vector *)sphere)) {
            return 0;
        }
        matrix_load(&collision->pieces[piece].inverse);
        matrix_current_transform_point(&centre.x, sphere);
        centre.w = sphere[3];
        matrix_current_transform_direction(&toward.x, direction);
    }
    mesh_slots_clear();
    const char *next =
        (const char *)mesh + offsetof(CollisionMesh, group_count);
    unsigned short group_count = *(const unsigned short *)next;
    next +=
        offsetof(CollisionMesh, kind) - offsetof(CollisionMesh, group_count);
    unsigned char kind = *(const unsigned char *)next;
    next += offsetof(CollisionMesh, passable) - offsetof(CollisionMesh, kind);
    unsigned char passable = *(const unsigned char *)next;
    next += offsetof(CollisionMesh, groups) - offsetof(CollisionMesh, passable);

    for (unsigned short i = 0; i < group_count; i++) {
        const char *at = next;
        unsigned short triangle_count = *(const unsigned short *)at;
        at += offsetof(CollisionMeshGroup, points) -
              offsetof(CollisionMeshGroup, triangle_count);
        int points_offset = *(const int *)at;
        at += offsetof(CollisionMeshGroup, planes) -
              offsetof(CollisionMeshGroup, points);
        int planes_offset = *(const int *)at;
        at += offsetof(CollisionMeshGroup, next) -
              offsetof(CollisionMeshGroup, planes);
        int next_offset = *(const int *)at;
        at += offsetof(CollisionMeshGroup, box) -
              offsetof(CollisionMeshGroup, next);
        const char *bounds = at;
        at += offsetof(CollisionMeshGroup, kind) -
              offsetof(CollisionMeshGroup, box);
        int group_kind = *(const int *)at;
        at += offsetof(CollisionMeshGroup, triangles) -
              offsetof(CollisionMeshGroup, kind);
        next = (const char *)mesh + next_offset;
        if (!mesh_filter_allows(i)) {
            continue;
        }
        AxisBox group_box;
        group_box.corner.x = *(const float *)bounds;
        bounds += offsetof(AxisBox, corner.y) - offsetof(AxisBox, corner.x);
        group_box.corner.y = *(const float *)bounds;
        bounds += offsetof(AxisBox, corner.z) - offsetof(AxisBox, corner.y);
        group_box.corner.z = *(const float *)bounds;
        bounds += offsetof(AxisBox, size.x) - offsetof(AxisBox, corner.z);
        group_box.size.x = *(const float *)bounds;
        bounds += offsetof(AxisBox, size.y) - offsetof(AxisBox, size.x);
        group_box.size.y = *(const float *)bounds;
        bounds += offsetof(AxisBox, size.z) - offsetof(AxisBox, size.y);
        group_box.size.z = *(const float *)bounds;
        // adding reach before size can round differently from box_near_sphere
        float reach = centre.w + MESH_BOX_MARGIN;
        bool apart =
            0.0F > group_box.corner.x - centre.x + reach + group_box.size.x ||
            group_box.corner.x - centre.x - reach > 0.0F ||
            0.0F > group_box.corner.y - centre.y + reach + group_box.size.y ||
            group_box.corner.y - centre.y - reach > 0.0F ||
            0.0F > group_box.corner.z - centre.z + reach + group_box.size.z ||
            group_box.corner.z - centre.z - reach > 0.0F;
        if (apart) {
            continue;
        }
        Vector *planes = (Vector *)((char *)mesh + planes_offset);
        Vector *points = (Vector *)((char *)mesh + points_offset);
        for (unsigned short j = 0; j < triangle_count; j++) {
            const CollisionTriangle *triangle =
                ((const CollisionTriangle *)at) + j;
            Vector *corners[3];
            corners[0] = &points[triangle->corners[0]];
            corners[1] = &points[triangle->corners[1]];
            corners[2] = &points[triangle->corners[2]];
            Vector *plane = &planes[triangle->plane];
            if (vector_dot_inline(plane, &toward) >= 0.0F) {
                continue;
            }
            if (sphere_meets_triangle_front_depth(corners, &centre, mode,
                                                  plane)) {
                mesh_hit_found = 1;
                mesh_hit_kind = kind;
                mesh_hit_passable = passable;
                mesh_hit_group_kind = group_kind;
                if (test_only) {
                    return 1;
                }
                point_set((Vector *)&mesh_hit_corners.m[0], corners[0]->x,
                          corners[0]->y, corners[0]->z);
                point_set((Vector *)&mesh_hit_corners.m[4], corners[1]->x,
                          corners[1]->y, corners[1]->z);
                point_set((Vector *)&mesh_hit_corners.m[8], corners[2]->x,
                          corners[2]->y, corners[2]->z);
                point_set((Vector *)&mesh_hit_corners.m[12], 0.0F, 0.0F, 0.0F);
                mesh_slots_add();
            }
        }
    }
    // a miss can leave an earlier hit in slot 0
    //
    // @hack spelling: this copy of mesh_hit_take_nearest uses an unsigned byte
    // as its search index
    float least = mesh_slot_distances_squared[0];
    int nearest = 0;
    for (unsigned char i = 1; i < MESH_SLOTS; i++) {
        if (mesh_slots_used[i] && least > mesh_slot_distances_squared[i]) {
            least = mesh_slot_distances_squared[i];
            nearest = i;
        }
    }
    vector_copy(&mesh_hit_point, &mesh_slot_points[nearest]);
    vector_copy(&mesh_hit_normal, &mesh_slot_normals[nearest]);
    mesh_hit_distance_squared = mesh_slot_distances_squared[nearest];
    mesh_hit_depth = mesh_slot_depths[nearest];
    mesh_hit_kind = mesh_slot_kinds[nearest];
    mesh_hit_passable = mesh_slot_passable[nearest];
    mesh_hit_group_kind = mesh_slot_group_kinds[nearest];
    matrix_copy(&mesh_hit_corners, &mesh_slot_corners[nearest]);
    if (piece == MESH_NO_PIECE) {
        matrix_load_at(matrix, position);
        matrix_current_transform_point_in_place(&mesh_hit_point.x);
        matrix_current_transform_point_in_place(&mesh_hit_corners.m[0]);
        matrix_current_transform_point_in_place(&mesh_hit_corners.m[4]);
        matrix_current_transform_point_in_place(&mesh_hit_corners.m[8]);
        for (int i = 0; i < MESH_SLOTS; i++) {
            if (mesh_slots_used[i]) {
                matrix_current_transform_point_in_place(&mesh_slot_points[i].x);
                matrix_current_transform_point_in_place(
                    &mesh_slot_corners[i].m[0]);
                matrix_current_transform_point_in_place(
                    &mesh_slot_corners[i].m[4]);
                matrix_current_transform_point_in_place(
                    &mesh_slot_corners[i].m[8]);
            }
        }
    } else {
        StageCollision *collision = stages[stage].collision;
        if (collision) {
            matrix_load(&collision->pieces[piece].matrix);
            matrix_current_transform_point_in_place(&mesh_hit_point.x);
            matrix_current_transform_point_in_place(&mesh_hit_corners.m[0]);
            matrix_current_transform_point_in_place(&mesh_hit_corners.m[4]);
            matrix_current_transform_point_in_place(&mesh_hit_corners.m[8]);
            for (int i = 0; i < MESH_SLOTS; i++) {
                if (mesh_slots_used[i]) {
                    matrix_current_transform_point_in_place(
                        &mesh_slot_points[i].x);
                    matrix_current_transform_point_in_place(
                        &mesh_slot_corners[i].m[0]);
                    matrix_current_transform_point_in_place(
                        &mesh_slot_corners[i].m[4]);
                    matrix_current_transform_point_in_place(
                        &mesh_slot_corners[i].m[8]);
                }
            }
        }
    }
    matrix_load(matrix);
    matrix_current_transform_point_in_place(&mesh_hit_normal.x);
    for (int i = 0; i < MESH_SLOTS; i++) {
        if (mesh_slots_used[i]) {
            matrix_current_transform_point_in_place(&mesh_slot_normals[i].x);
        }
    }
    return mesh_hit_found;
}

bool box_near_sphere(const AxisBox *box, const Vector *sphere)
{
    float reach = sphere->w + MESH_BOX_MARGIN;
    float low = box->corner.x - sphere->x;
    if (0.0F > (box->size.x + low) + reach) {
        return false;
    }
    if (low - reach > 0.0F) {
        return false;
    }
    low = box->corner.y - sphere->y;
    if (0.0F > (box->size.y + low) + reach) {
        return false;
    }
    if (low - reach > 0.0F) {
        return false;
    }
    low = box->corner.z - sphere->z;
    if (0.0F > (box->size.z + low) + reach) {
        return false;
    }
    if (!(low - reach > 0.0F)) {
        return true;
    }
    return false;
}

bool box_touches_sphere(const AxisBox *box, const Vector *sphere)
{
    Vector low;
    Vector high;
    Vector offset;
    Vector start;
    Vector end;
    Vector nearest;
    Vector centre;
    // work relative to the box centre. low and high are the box's corners
    // there, and offset is the sphere's centre
    centre.x = (box->corner.x * 2.0F + box->size.x) * 0.5F;
    centre.y = (box->corner.y * 2.0F + box->size.y) * 0.5F;
    centre.z = (box->corner.z * 2.0F + box->size.z) * 0.5F;
    vector_subtract(&low, &box->corner, &centre);
    vector_set_xyz(&high, box->size.x + box->corner.x - centre.x,
                   box->size.y + box->corner.y - centre.y,
                   box->size.z + box->corner.z - centre.z);
    vector_subtract(&offset, sphere, &centre);
    offset.w = 1.0F;
    float radius = sphere->w;

    // test faces when the centre projects inside the box on the other two axes
    if ((high.x + radius - offset.x) * (low.x - radius - offset.x) <= 0.0F &&
        (high.y - offset.y) * (low.y - offset.y) <= 0.0F &&
        (high.z - offset.z) * (low.z - offset.z) <= 0.0F) {
        return true;
    }
    if ((high.x - offset.x) * (low.x - offset.x) <= 0.0F &&
        (high.y + radius - offset.y) * (low.y - radius - offset.y) <= 0.0F &&
        (high.z - offset.z) * (low.z - offset.z) <= 0.0F) {
        return true;
    }
    if ((high.x - offset.x) * (low.x - offset.x) <= 0.0F &&
        (high.y - offset.y) * (low.y - offset.y) <= 0.0F &&
        (high.z + radius - offset.z) * (low.z - radius - offset.z) <= 0.0F) {
        return true;
    }

    // beyond two or three axes, only the nearest edge can touch the sphere.
    // beyond just one, the face test already ruled out a hit
    bool found = true;
    if (offset.x >= high.x && offset.z >= high.z) {
        vector_set_xyz(&start, high.x, high.y, high.z);
        vector_set_xyz(&end, high.x, low.y, high.z);
        end.w = start.w = 1.0F;
    } else if (low.x >= offset.x && offset.z >= high.z) {
        vector_set_xyz(&start, low.x, high.y, high.z);
        vector_set_xyz(&end, low.x, low.y, high.z);
        end.w = start.w = 1.0F;
    } else if (offset.x >= high.x && low.z >= offset.z) {
        vector_set_xyz(&start, high.x, high.y, low.z);
        // @hack redundant: compiler barrier between the two endpoints
        _ReadWriteBarrier();
        vector_set_xyz(&end, high.x, low.y, low.z);
        end.w = start.w = 1.0F;
    } else if (low.x >= offset.x && low.z >= offset.z) {
        vector_set_xyz(&start, low.x, high.y, low.z);
        vector_set_xyz(&end, low.x, low.y, low.z);
        end.w = start.w = 1.0F;
    } else if (offset.y >= high.y && offset.z >= high.z) {
        vector_set_xyz(&start, high.x, high.y, high.z);
        vector_set_xyz(&end, low.x, high.y, high.z);
        end.w = start.w = 1.0F;
    } else if (low.y >= offset.y && offset.z >= high.z) {
        vector_set_xyz(&start, high.x, low.y, high.z);
        vector_set_xyz(&end, low.x, low.y, high.z);
        end.w = start.w = 1.0F;
    } else if (offset.y >= high.y && low.z >= offset.z) {
        start.x = high.x;
        start.z = low.z;
        start.y = high.y;
        vector_set_xyz(&end, low.x, high.y, low.z);
        end.w = start.w = 1.0F;
    } else if (low.y >= offset.y && low.z >= offset.z) {
        vector_set_xyz(&start, high.x, low.y, low.z);
        vector_set_xyz(&end, low.x, low.y, low.z);
        end.w = start.w = 1.0F;
    } else if (offset.x >= high.x && offset.y >= high.y) {
        vector_set_xyz(&start, high.x, high.y, high.z);
        vector_set_xyz(&end, high.x, high.y, low.z);
        end.w = start.w = 1.0F;
    } else if (low.x >= offset.x && offset.y >= high.y) {
        start.x = low.x;
        start.z = high.z;
        start.y = high.y;
        vector_set_xyz(&end, low.x, high.y, low.z);
        end.w = start.w = 1.0F;
    } else if (offset.x >= high.x && low.y >= offset.y) {
        vector_set_xyz(&start, high.x, low.y, high.z);
        vector_set_xyz(&end, high.x, low.y, low.z);
        end.w = start.w = 1.0F;
    } else if (low.x >= offset.x && low.y >= offset.y) {
        vector_set_xyz(&start, low.x, low.y, high.z);
        vector_set_xyz(&end, low.x, low.y, low.z);
        end.w = start.w = 1.0F;
    } else {
        found = false;
    }
    if (!found) {
        return false;
    }
    if (SegmentProjection<Vector>::segment_nearest(&offset, &start, &end,
                                                   &nearest) <= radius) {
        return true;
    }
    return false;
}

// front-face tests reject centres behind the plane. on success record the
// point, normal, squared distance and depth
int sphere_meets_triangle(Vector **corners, const Vector *sphere, char mode,
                          const Vector *plane)
{
    float normal_x = plane->x;
    float normal_y = plane->y;
    float normal_z = plane->z;
    float radius_squared = sphere->w * sphere->w;
    float distance = sphere->x * normal_x + sphere->y * normal_y +
                     sphere->z * normal_z + plane->w;
    if (mode == MESH_FRONT && 0.0F > distance) {
        return 0;
    }
    float scale = (-1.0F / (normal_x * normal_x + normal_y * normal_y +
                            normal_z * normal_z)) *
                  distance;
    float distance_squared = -scale * distance;
    if (distance_squared > radius_squared) {
        return 0;
    }
    // project along the largest component of the normal
    int axis = AXIS_X;
    // project the centre onto the plane. outside the triangle, use the closest
    // point on the first violated edge
    Vector point;
    point.x = scale * normal_x + sphere->x;
    point.y = scale * normal_y + sphere->y;
    point.z = scale * normal_z + sphere->z;
    float ax = ABS(normal_x);
    float ay = ABS(normal_y);
    float az = ABS(normal_z);
    if (ay > ax) {
        if (ay > az) {
            axis = AXIS_Y;
        } else {
            axis = AXIS_Z;
        }
    } else if (az > ax) {
        if (ay > az) {
            axis = AXIS_Y;
        } else {
            axis = AXIS_Z;
        }
    }
    const Vector *corner;
    float along;
    float line_squared;
    float dx, dy, dz;
    float across;
    // @bug logic: near an obtuse corner the projection may cross two edges.
    // testing only the first can miss a closer second edge
    switch (axis) {
    case AXIS_X:
        if (0.0F > EDGE_SIDE(corners[0], corners[1], point, y, z) * normal_x) {
            goto edge_ab;
        }
        if (0.0F > EDGE_SIDE(corners[1], corners[2], point, y, z) * normal_x) {
            goto edge_bc;
        }
        across = (corners[2]->y - point.y);
        if (0.0F >
            ((corners[0]->z - corners[2]->z) * across -
             (corners[2]->z - point.z) * (corners[0]->y - corners[2]->y)) *
                normal_x) {
            goto edge_ca;
        }
        goto hit;
    case AXIS_Y:
        if (0.0F > EDGE_SIDE(corners[0], corners[1], point, z, x) * normal_y) {
            goto edge_ab;
        }
        if (0.0F > EDGE_SIDE(corners[1], corners[2], point, z, x) * normal_y) {
            goto edge_bc;
        }
        across = (corners[0]->x - corners[2]->x);
        if (0.0F >
            (across * (corners[2]->z - point.z) -
             (corners[2]->x - point.x) * (corners[0]->z - corners[2]->z)) *
                normal_y) {
            goto edge_ca;
        }
        goto hit;
    case AXIS_Z:
        if (0.0F > EDGE_SIDE(corners[0], corners[1], point, x, y) * normal_z) {
            goto edge_ab;
        }
        if (0.0F > EDGE_SIDE(corners[1], corners[2], point, x, y) * normal_z) {
            goto edge_bc;
        }
        across = (corners[2]->x - point.x);
        if (0.0F >
            ((corners[0]->y - corners[2]->y) * across -
             (corners[2]->y - point.y) * (corners[0]->x - corners[2]->x)) *
                normal_z) {
            goto edge_ca;
        }
        goto hit;
    }
edge_ab:
    line_squared = line_nearest_squared(corners[0], corners[1], sphere);
    if (line_squared > radius_squared) {
        return 0;
    }
    along = line_nearest_along;
    if (along >= 0.0F && 1.0F >= along) {
        point.x = line_nearest_x;
        point.y = line_nearest_y;
        point.z = line_nearest_z;
        distance_squared = line_squared;
        goto hit;
    }
    corner = 0.0F > along ? corners[1] : corners[0];
    point.x = corner->x;
    point.y = corner->y;
    point.z = corner->z;
    dx = sphere->x - point.x;
    dy = sphere->y - point.y;
    dz = sphere->z - point.z;
    distance_squared = dx * dx + dy * dy + dz * dz;
    if (!(radius_squared > distance_squared)) {
        return 0;
    }
    goto hit;
edge_bc:
    line_squared = line_nearest_squared(corners[1], corners[2], sphere);
    if (line_squared > radius_squared) {
        return 0;
    }
    along = line_nearest_along;
    if (along >= 0.0F && 1.0F >= along) {
        point.x = line_nearest_x;
        point.y = line_nearest_y;
        point.z = line_nearest_z;
        distance_squared = line_squared;
        goto hit;
    }
    corner = 0.0F > along ? corners[2] : corners[1];
    point.x = corner->x;
    point.y = corner->y;
    point.z = corner->z;
    dx = sphere->x - point.x;
    dy = sphere->y - point.y;
    dz = sphere->z - point.z;
    distance_squared = dx * dx + dy * dy + dz * dz;
    if (!(radius_squared > distance_squared)) {
        return 0;
    }
    goto hit;
edge_ca:
    line_squared = line_nearest_squared(corners[2], corners[0], sphere);
    if (line_squared > radius_squared) {
        return 0;
    }
    along = line_nearest_along;
    if (along >= 0.0F && 1.0F >= along) {
        point.x = line_nearest_x;
        point.y = line_nearest_y;
        point.z = line_nearest_z;
        distance_squared = line_squared;
    } else {
        corner = 0.0F > along ? corners[0] : corners[2];
        point.x = corner->x;
        point.y = corner->y;
        point.z = corner->z;
        dx = sphere->x - point.x;
        dy = sphere->y - point.y;
        dz = sphere->z - point.z;
        distance_squared = dx * dx + dy * dy + dz * dz;
        if (!(radius_squared > distance_squared)) {
            return 0;
        }
    }
hit:
    mesh_hit_distance_squared = distance_squared;
    // @bug logic: squared distance cannot be negative. centres behind the plane
    // get front-side depth. sphere_meets_triangle_front_depth handles both
    // sides
    if (0.0F > distance_squared) {
        mesh_hit_depth = sqrt(distance_squared) + sphere->w;
    } else {
        mesh_hit_depth = sphere->w - sqrt(distance_squared);
    }
    point_set(&mesh_hit_point, point.x, point.y, point.z);
    mesh_hit_normal.x = plane->x;
    mesh_hit_normal.y = plane->y;
    mesh_hit_normal.z = plane->z;
    mesh_hit_normal.w = 1.0F;
    return 1;
}

// add distance to the radius for centres behind the plane. summing plane
// distance in a different order can also change rounding
int sphere_meets_triangle_front_depth(Vector **corners, const Vector *sphere,
                                      char mode, const Vector *plane)
{
    const Vector *centre = sphere;
    float normal_x = plane->x;
    const float *const &centre_z = &sphere->z;
    float normal_y = plane->y;
    float normal_z = plane->z;
    float radius = centre->w;
    float radius_squared = radius * centre->w;
    const float *const &offset = &plane->w;
    const float *const &centre_y = &sphere->y;
    float distance = ((sphere->x * normal_x) + (*centre_z * normal_z)) +
                     *centre_y * normal_y + *offset;
    float scale, distance_squared;
    int behind = 0;
    if (mode == MESH_FRONT) {
        if (0.0F > distance) {
            return 0;
        }
        scale = (-1.0F / (normal_x * normal_x + normal_y * normal_y +
                          normal_z * normal_z)) *
                distance;
        distance_squared = -scale * distance;
    } else {
        if (0.0F > distance) {
            behind = 1;
        }
        scale = (-1.0F / (normal_x * normal_x + normal_y * normal_y +
                          normal_z * normal_z)) *
                distance;
        distance_squared = -scale * distance;
    }
    if (distance_squared > radius_squared) {
        return 0;
    }
    // project along the largest component of the normal
    int axis = AXIS_X;
    // project the centre onto the plane and clamp to the first violated edge
    Vector point;
    point.x = scale * normal_x + sphere->x;
    point.y = scale * normal_y + sphere->y;
    point.z = scale * normal_z + sphere->z;
    float ax = ABS(normal_x);
    float ay = ABS(normal_y);
    float az = ABS(normal_z);
    if (ay > ax) {
        if (ay > az) {
            axis = AXIS_Y;
        } else {
            axis = AXIS_Z;
        }
    } else if (az > ax) {
        if (ay > az) {
            axis = AXIS_Y;
        } else {
            axis = AXIS_Z;
        }
    }
    const Vector *corner;
    float along;
    float line_squared;
    float dx, dy, dz;
    float across;
    // @bug logic: as in sphere_meets_triangle, testing only the first edge can
    // miss the nearer edge of an obtuse corner
    switch (axis) {
    case AXIS_X:
        if (0.0F > EDGE_SIDE(corners[0], corners[1], point, y, z) * normal_x) {
            goto edge_ab;
        }
        if (0.0F > EDGE_SIDE(corners[1], corners[2], point, y, z) * normal_x) {
            goto edge_bc;
        }
        across = (corners[2]->y - point.y);
        if (0.0F >
            ((corners[0]->z - corners[2]->z) * across -
             (corners[2]->z - point.z) * (corners[0]->y - corners[2]->y)) *
                normal_x) {
            goto edge_ca;
        }
        goto hit;
    case AXIS_Y:
        if (0.0F > EDGE_SIDE(corners[0], corners[1], point, z, x) * normal_y) {
            goto edge_ab;
        }
        if (0.0F > EDGE_SIDE(corners[1], corners[2], point, z, x) * normal_y) {
            goto edge_bc;
        }
        across = (corners[0]->x - corners[2]->x);
        if (0.0F >
            (across * (corners[2]->z - point.z) -
             (corners[2]->x - point.x) * (corners[0]->z - corners[2]->z)) *
                normal_y) {
            goto edge_ca;
        }
        goto hit;
    case AXIS_Z:
        if (0.0F > EDGE_SIDE(corners[0], corners[1], point, x, y) * normal_z) {
            goto edge_ab;
        }
        if (0.0F > EDGE_SIDE(corners[1], corners[2], point, x, y) * normal_z) {
            goto edge_bc;
        }
        across = (corners[2]->x - point.x);
        if (0.0F >
            ((corners[0]->y - corners[2]->y) * across -
             (corners[2]->y - point.y) * (corners[0]->x - corners[2]->x)) *
                normal_z) {
            goto edge_ca;
        }
        goto hit;
    }
edge_ab:
    line_squared = line_nearest_squared(corners[0], corners[1], sphere);
    if (line_squared > radius_squared) {
        return 0;
    }
    along = line_nearest_along;
    if (along >= 0.0F && 1.0F >= along) {
        point.x = line_nearest_x;
        point.y = line_nearest_y;
        point.z = line_nearest_z;
        distance_squared = line_squared;
        goto hit;
    }
    corner = 0.0F > along ? corners[1] : corners[0];
    point.x = corner->x;
    point.y = corner->y;
    point.z = corner->z;
    dx = sphere->x - point.x;
    dy = sphere->y - point.y;
    dz = sphere->z - point.z;
    distance_squared = dx * dx + dy * dy + dz * dz;
    if (!(radius_squared > distance_squared)) {
        return 0;
    }
    goto hit;
edge_bc:
    line_squared = line_nearest_squared(corners[1], corners[2], sphere);
    if (line_squared > radius_squared) {
        return 0;
    }
    along = line_nearest_along;
    if (along >= 0.0F && 1.0F >= along) {
        point.x = line_nearest_x;
        point.y = line_nearest_y;
        point.z = line_nearest_z;
        distance_squared = line_squared;
        goto hit;
    }
    corner = 0.0F > along ? corners[2] : corners[1];
    point.x = corner->x;
    point.y = corner->y;
    point.z = corner->z;
    dx = sphere->x - point.x;
    dy = sphere->y - point.y;
    dz = sphere->z - point.z;
    distance_squared = dx * dx + dy * dy + dz * dz;
    if (!(radius_squared > distance_squared)) {
        return 0;
    }
    goto hit;
edge_ca:
    line_squared = line_nearest_squared(corners[2], corners[0], sphere);
    if (line_squared > radius_squared) {
        return 0;
    }
    along = line_nearest_along;
    if (along >= 0.0F && 1.0F >= along) {
        point.x = line_nearest_x;
        point.y = line_nearest_y;
        point.z = line_nearest_z;
        distance_squared = line_squared;
    } else {
        corner = 0.0F > along ? corners[0] : corners[2];
        point.x = corner->x;
        point.y = corner->y;
        point.z = corner->z;
        dx = sphere->x - point.x;
        dy = sphere->y - point.y;
        dz = sphere->z - point.z;
        distance_squared = dx * dx + dy * dy + dz * dz;
        if (!(radius_squared > distance_squared)) {
            return 0;
        }
    }
hit:
    mesh_hit_distance_squared = distance_squared;
    // @hack redundant: squared distance cannot be negative
    if (behind) {
        mesh_hit_depth = sqrt(distance_squared) + sphere->w;
    } else if (0.0F > distance_squared) {
        mesh_hit_depth = sqrt(distance_squared) + sphere->w;
    } else {
        mesh_hit_depth = sphere->w - sqrt(distance_squared);
    }
    point_set(&mesh_hit_point, point.x, point.y, point.z);
    mesh_hit_normal.x = plane->x;
    mesh_hit_normal.y = plane->y;
    mesh_hit_normal.z = plane->z;
    mesh_hit_normal.w = 1.0F;
    return 1;
}

bool capsule_box_hit(const AxisBox *box, const Vector *from, const Vector *to,
                     Vector *hit)
{
    AxisBox centred;
    Vector centre;
    Vector start;
    Vector end;
    AxisBox grown;
    Vector crossing;
    Vector on_edge;
    Vector on_path;
    // centre the box at the origin and shift the segment with it
    centre.x = (box->corner.x * 2.0F + box->size.x) * 0.5F;
    centre.y = (box->corner.y * 2.0F + box->size.y) * 0.5F;
    centre.z = (box->corner.z * 2.0F + box->size.z) * 0.5F;
    vector_subtract(&centred.corner, &box->corner, &centre);
    vector_copy3(&centred.size, &box->size);
    point_set(&start, from->x - centre.x, from->y - centre.y,
              from->z - centre.z);
    point_set(&end, to->x - centre.x, to->y - centre.y, to->z - centre.z);
    float radius = from->w;

    point_set(&grown.corner, centred.corner.x - radius, centred.corner.y,
              centred.corner.z);
    point_set(&grown.size, centred.size.x + radius * 2.0F, centred.size.y,
              centred.size.z);
    if (segment_box_hit(&grown, &start, &end, &crossing)) {
        if (hit) {
            box_nearest(&grown, &crossing, hit);
            vector_add(hit, hit, &centre);
            hit->w = 1.0F;
        }
        return true;
    }
    point_set(&grown.corner, centred.corner.x, centred.corner.y - radius,
              centred.corner.z);
    point_set(&grown.size, centred.size.x, centred.size.y + radius * 2.0F,
              centred.size.z);
    if (segment_box_hit(&grown, &start, &end, &crossing)) {
        if (hit) {
            box_nearest(&grown, &crossing, hit);
            vector_add(hit, hit, &centre);
            hit->w = 1.0F;
        }
        return true;
    }
    point_set(&grown.corner, centred.corner.x, centred.corner.y,
              centred.corner.z - radius);
    point_set(&grown.size, centred.size.x, centred.size.y,
              centred.size.z + radius * 2.0F);
    if (segment_box_hit(&grown, &start, &end, &crossing)) {
        if (hit) {
            box_nearest(&grown, &crossing, hit);
            vector_add(hit, hit, &centre);
            hit->w = 1.0F;
        }
        return true;
    }

    // four edges per axis in y, x, z order
    Vector edge_start;
    Vector edge_end;
    point_set(&edge_start, centred.corner.x + centred.size.x,
              centred.corner.y + centred.size.y,
              centred.corner.z + centred.size.z);
    point_set(&edge_end, centred.corner.x + centred.size.x, centred.corner.y,
              centred.corner.z + centred.size.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x, centred.corner.y + centred.size.y,
              centred.corner.z + centred.size.z);
    point_set(&edge_end, centred.corner.x, centred.corner.y,
              centred.corner.z + centred.size.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x + centred.size.x,
              centred.corner.y + centred.size.y, centred.corner.z);
    point_set(&edge_end, centred.corner.x + centred.size.x, centred.corner.y,
              centred.corner.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x, centred.corner.y + centred.size.y,
              centred.corner.z);
    point_set(&edge_end, centred.corner.x, centred.corner.y, centred.corner.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x + centred.size.x,
              centred.corner.y + centred.size.y,
              centred.corner.z + centred.size.z);
    point_set(&edge_end, centred.corner.x, centred.corner.y + centred.size.y,
              centred.corner.z + centred.size.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x + centred.size.x, centred.corner.y,
              centred.corner.z + centred.size.z);
    point_set(&edge_end, centred.corner.x, centred.corner.y,
              centred.corner.z + centred.size.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x + centred.size.x,
              centred.corner.y + centred.size.y, centred.corner.z);
    point_set(&edge_end, centred.corner.x, centred.corner.y + centred.size.y,
              centred.corner.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x + centred.size.x, centred.corner.y,
              centred.corner.z);
    point_set(&edge_end, centred.corner.x, centred.corner.y, centred.corner.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x + centred.size.x,
              centred.corner.y + centred.size.y,
              centred.corner.z + centred.size.z);
    point_set(&edge_end, centred.corner.x + centred.size.x,
              centred.corner.y + centred.size.y, centred.corner.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x, centred.corner.y + centred.size.y,
              centred.corner.z + centred.size.z);
    point_set(&edge_end, centred.corner.x, centred.corner.y + centred.size.y,
              centred.corner.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x + centred.size.x, centred.corner.y,
              centred.corner.z + centred.size.z);
    point_set(&edge_end, centred.corner.x + centred.size.x, centred.corner.y,
              centred.corner.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    point_set(&edge_start, centred.corner.x, centred.corner.y,
              centred.corner.z + centred.size.z);
    point_set(&edge_end, centred.corner.x, centred.corner.y, centred.corner.z);
    if (segments_nearest(&edge_start, &edge_end, &start, &end, &on_edge,
                         &on_path) <= radius) {
        if (hit) {
            point_set(hit, on_edge.x + centre.x, on_edge.y + centre.y,
                      on_edge.z + centre.z);
        }
        return true;
    }
    return false;
}

float line_nearest_squared(const Vector *end, const Vector *start,
                           const Vector *point)
{
    float dx = end->x - start->x;
    float dy = end->y - start->y;
    float dz = end->z - start->z;
    float px = point->x - start->x;
    float py = point->y - start->y;
    float pz = point->z - start->z;
    if (0.0F == dx && 0.0F == dy && 0.0F == dz) {
        line_nearest_x = start->x;
        line_nearest_y = start->y;
        line_nearest_z = start->z;
        line_nearest_along = 0.0F;
        return vector_distance_squared(point, start);
    }
    float along = (px * dx + py * dy + pz * dz) / (dx * dx + dy * dy + dz * dz);
    line_nearest_x = along * dx + start->x;
    line_nearest_y = along * dy + start->y;
    line_nearest_z = along * dz + start->z;
    line_nearest_along = along;
    Vector between;
    between.x = point->x - line_nearest_x;
    between.y = point->y - line_nearest_y;
    between.z = point->z - line_nearest_z;
    return vector_dot_inline(&between, &between);
}

void mesh_slots_clear(void)
{
    for (int i = 0; i < MESH_SLOTS; i++) {
        mesh_slots_used[i] = 0;
    }
}

// once all slots are full, replace the farthest hit only with a closer one
void mesh_slots_add(void)
{
    int i;
    for (i = 0; i < MESH_SLOTS; i++) {
        if (!mesh_slots_used[i]) {
            mesh_slot_fill(i);
            return;
        }
    }
    float farthest = mesh_slot_distances_squared[0];
    int slot = 0;
    for (i = 1; i < MESH_SLOTS; i++) {
        if (mesh_slot_distances_squared[i] > farthest) {
            farthest = mesh_slot_distances_squared[i];
            slot = i;
        }
    }
    if (mesh_slot_distances_squared[slot] > mesh_hit_distance_squared) {
        mesh_slot_fill(slot);
    }
}

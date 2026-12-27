// each step moves the cloth points, pushes them out of the unit's collision
// shapes and updates the mesh vertices

#include <d3d8.h>
#include <float.h>
#include <math.h>
#include <xbox.h>
#include "character/move.h"
#include "effect/wind.h"
#include "game/play.h"
#include "math/float.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/cloth.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "model/shape.h"
#include "render/vertex_buffer_pool.h"
#include "system/main.h"
#include "unit/part.h"
#include "unit/unit.h"
#include "model/cloth/values.inc"

#define SETTLE_STEPS 5
// the share of its velocity a settling point loses, for each step left
#define SETTLE_DAMPING 0.2F
// the steps a cloth moves as it is placed, before it is first drawn
#define PLACE_STEPS 20
#define WIND_SCALE 60.0F

// cloth weight multipliers by unit move_class
#define FALL_AFLOAT 0.5F
#define FALL_UNDERWATER (-0.2F) // it floats up

// indices into the face depths in cloth_keep_out_of_box
#define FACE_X_LOW 0
#define FACE_X_HIGH 1
#define FACE_Y_LOW 2
#define FACE_Y_HIGH 3
#define FACE_Z_LOW 4
#define FACE_Z_HIGH 5
#define FACES 6

struct ClothFlagSet {
    char cloth; // negative for every cloth of the node
    unsigned char value;
};

void unit_cloths_reset(Unit *unit);
int node_cloth_normals_rebuild_set(ModelNode *node, void *context);
int node_cloth_keep_above_set(ModelNode *node, void *context);
void cloth_update(Cloth *cloth, Unit *unit, ModelNode *node, float fall);
void cloth_place(Cloth *cloth, const Matrix *matrix);
void cloth_step(Cloth *cloth, ModelNode *node, float fall);
void cloth_vertices_write(Cloth *cloth, ModelNode *node, Model *model);
void cloth_normals_build(ClothMesh *mesh, NormalVertex *vertices);
void cloth_shapes_collide(Cloth *cloth, Unit *unit);
void cloth_keep_out_of_box(Cloth *cloth, const ModelBox *box,
                           const Matrix *into, const Matrix *back);
void cloth_keep_out_of_rounded_box(Cloth *cloth, const ModelBox *box,
                                   const Matrix *into, const Matrix *back);
void cloth_keep_out_of_sphere(Cloth *cloth, const ModelSphere *sphere,
                              const Matrix *matrix);
void cloth_keep_out_of_capsule(Cloth *cloth, const AxisCapsule *capsule,
                               const Matrix *matrix);
void cloth_keep_above(Cloth *cloth, float least);
// select this frame's cached vertices or the previous frame's vertices. null
// copies return null
static inline NormalVertex *vertex_copy_vertices(VertexCopies *copy,
                                                 bool previous)
{
    if (!copy) {
        return 0;
    }
    int index =
        (previous ? ~system_state.frame_count : system_state.frame_count) & 1;
    D3DResource *const &buffer = &copy->copies[index];
    if (!previous) {
        XPhysicalProtect(vertex_buffer_data(buffer), copy->size,
                         PAGE_READWRITE);
    }
    return (NormalVertex *)vertex_buffer_data(buffer);
}
// write the three floats at from to `to`, scaled to a length of about 1
static inline void normal_normalize(float *to, const float *from)
{
    // @asm operand: from and to are each stored to the stack and loaded from
    // it into the register the block names for it
#ifdef NGB_ARM64
    float x = from[0], y = from[1], z = from[2];
    float scale = 1.0F / __builtin_sqrtf(x * x + y * y + z * z);
    to[0] = x * scale;
    to[1] = y * scale;
    to[2] = z * scale;
#else
    // clang-format off
    __asm {
        mov eax, from
        movups xmm0, [eax]
        mulps xmm0, xmm0
        movaps xmm1, xmm0
        shufps xmm1, xmm1, 0x39
        addss xmm0, xmm1
        shufps xmm1, xmm1, 0x39
        addss xmm0, xmm1
        rsqrtss xmm0, xmm0
        movups xmm1, [eax]
        shufps xmm1, xmm1, 0x9c
        mov ecx, to
        shufps xmm0, xmm0, 0xc
        mulps xmm1, xmm0
        movss [ecx], xmm1
        movhps [ecx + 4], xmm1
    }
    // clang-format on
#endif
}

// a mask to keep an SSE register's first float and clear the other three
extern const unsigned int first_float_mask[4] = {
#include "model/cloth/first_float_mask.inc"
};

int cloth_takes_wind = CLOTH_TAKES_WIND_INITIAL;

// bring b to within `limit` of a
void point_keep_within(float *a, float *b, float limit)
{
    Vector apart;
    apart.x = b[0] - a[0];
    apart.y = b[1] - a[1];
    apart.z = b[2] - a[2];
    float length = sqrt(vector_dot_inline(&apart, &apart));
    if (length < limit) {
        return;
    }
    if (length == 0.0F) {
        length = ZERO_DISTANCE_DIVISOR;
    }
    vector_scale(&apart, &apart, (length - limit) / length);
    b[0] -= apart.x;
    b[1] -= apart.y;
    b[2] -= apart.z;
}

// split the correction evenly to reach the requested separation
void points_set_distance(float *a, float *b, float wanted)
{
    Vector apart;
    apart.x = a[0] - b[0];
    apart.y = a[1] - b[1];
    apart.z = a[2] - b[2];
    float length = sqrt(vector_dot_inline(&apart, &apart));
    if (length == 0.0F) {
        length = ZERO_DISTANCE_DIVISOR;
    }
    vector_scale(&apart, &apart, (length - wanted) / (length * 2.0F));
    a[0] -= apart.x;
    a[1] -= apart.y;
    a[2] -= apart.z;
    b[0] += apart.x;
    b[1] += apart.y;
    b[2] += apart.z;
}

// estimate segment distance and optionally write the closest points. parallel
// segments return FLT_MAX without writing either. see segment_pair_distance in
// swing.cpp
float segments_distance(const Vector *a_start, const Vector *a_end,
                        const Vector *b_start, const Vector *b_end,
                        Vector *a_nearest, Vector *b_nearest)
{
    Vector a_point;
    Vector b_point;
    float distance = 0.0F;
    Vector *to_a = a_nearest ? a_nearest : &a_point;
    Vector *to_b = b_nearest ? b_nearest : &b_point;
    Vector a_along;
    Vector b_along;
    Vector between;
    a_along.x = a_end->x - a_start->x;
    a_along.y = a_end->y - a_start->y;
    a_along.z = a_end->z - a_start->z;
    b_along.x = b_end->x - b_start->x;
    b_along.y = b_end->y - b_start->y;
    b_along.z = b_end->z - b_start->z;
    between.x = b_start->x - a_start->x;
    between.y = b_start->y - a_start->y;
    between.z = b_start->z - a_start->z;
    float aa = vector_dot_inline(&a_along, &a_along);
    float bb = vector_dot_inline(&b_along, &b_along);
    float ab = vector_dot_inline(&a_along, &b_along);
    float a_between = vector_dot_inline(&a_along, &between);
    float b_between = vector_dot_inline(&b_along, &between);
    float determinant = bb * aa - ab * ab;
    float determinant_size = ABS(determinant);
    if (determinant_size < PARALLEL_LIMIT) {
        return FLT_MAX;
    }
    float s = (a_between * bb - b_between * ab) * (1.0F / determinant);
    float t = (a_between * ab - b_between * aa) * (1.0F / determinant);
    // @hack type: the upper bound on s is the double 1.0, not 1.0F
    if (s >= 0.0F && s <= 1.0 && t >= 0.0F && t <= 1.0F) {
        vector_scale(to_a, &a_along, s);
        vector_add(to_a, to_a, a_start);
        vector_scale(to_b, &b_along, t);
        vector_add(to_b, to_b, b_start);
        distance = vector_distance(to_a, to_b);
    } else {
        // clamp the farther overshoot to its endpoint, then project that
        // endpoint onto the other segment
        const Vector *a_bound = 0;
        const Vector *b_bound = 0;
        if (s <= 0.0F) {
            a_bound = a_start;
        } else if (s >= 1.0F) {
            a_bound = a_end;
        }
        if (t <= 0.0F) {
            b_bound = b_start;
        } else if (t >= 1.0F) {
            b_bound = b_end;
        }
        int a_keeps_end = 0;
        if (a_bound) {
            if (!b_bound) {
                a_keeps_end = 1;
            } else {
                float s_from_middle = s - 0.5F;
                float t_from_middle = t - 0.5F;
                if (ABS(s_from_middle) > ABS(t_from_middle)) {
                    a_keeps_end = 1;
                }
            }
        }
        // @bug logic: if the projection lands on an endpoint too, a closer
        // point inside the clamped segment can be missed. the overestimate can
        // leave cloth inside a capsule
        if (a_keeps_end) {
            vector_copy3(to_a, a_bound);
            distance = segment_distance(to_a, to_b, b_start, b_end);
        } else if (b_bound) {
            vector_copy3(to_b, b_bound);
            distance = segment_distance(to_b, to_a, a_start, a_end);
        }
    }
    return distance;
}

// add the triangle's normal, of a length of about 1, to na, nb and nc. it is
// (b - a) cross (c - b). each pointer must have four floats to read, and the
// fourth of each normal is written back as it was
void triangle_normal_add(float *na, float *nb, float *nc, const float *a,
                         const float *b, const float *c)
{
    // @asm operand: a, b and c, and then na, nb and nc, are each loaded from
    // the stack into the register the block names for it
#ifdef NGB_ARM64
    float ab[3], bc[3], cross[3], normal[3];
    for (int i = 0; i < 3; i++) {
        ab[i] = b[i] - a[i];
        bc[i] = c[i] - b[i];
    }
    for (int i = 0; i < 3; i++) {
        int j = (i + 1) % 3;
        int k = (i + 2) % 3;
        cross[i] = ab[j] * bc[k] - ab[k] * bc[j];
    }
    normal_normalize(normal, cross);
    for (int i = 0; i < 3; i++) {
        na[i] += normal[i];
        nb[i] += normal[i];
        nc[i] += normal[i];
    }
#else
    // clang-format off
    __asm {
        mov eax, a
        mov edx, b
        mov ecx, c
        movups xmm0, [eax]
        movups xmm1, [edx]
        movups xmm2, [ecx]
        subps xmm2, xmm1
        subps xmm1, xmm0
        movaps xmm3, xmm1
        shufps xmm3, xmm3, 0xc9
        mulps xmm3, xmm2
        shufps xmm2, xmm2, 0xc9
        mulps xmm1, xmm2
        subps xmm1, xmm3
        shufps xmm1, xmm1, 0xc9
        movaps xmm0, xmm1
        mulps xmm1, xmm1
        movaps xmm2, xmm1
        shufps xmm2, xmm2, 0x39
        addss xmm1, xmm2
        shufps xmm2, xmm2, 0x39
        addss xmm1, xmm2
        movups xmm3, first_float_mask
        andps xmm1, xmm3
        rsqrtss xmm1, xmm1
        mov eax, na
        mov edx, nb
        mov ecx, nc
        movups xmm2, [eax]
        movups xmm3, [edx]
        movups xmm4, [ecx]
        shufps xmm1, xmm1, 0x40
        mulps xmm0, xmm1
        addps xmm2, xmm0
        addps xmm3, xmm0
        addps xmm4, xmm0
        movups [eax], xmm2
        movups [edx], xmm3
        movups [ecx], xmm4
    }
    // clang-format on
#endif
}

void node_cloths_step(Unit *unit, ModelNode *node)
{
    ClothSet *set = node->cloths;
    if (!node->vertex_copies || world_paused || set->hold) {
        return;
    }
    Cloth *cloth = set->cloths;
    float fall = 1.0F;
    switch (unit->move_class) {
    case MOVE_CLASS_AFLOAT:
        fall = FALL_AFLOAT;
        break;
    case MOVE_CLASS_UNDERWATER:
        fall = FALL_UNDERWATER;
        break;
    }
    for (char i = 0; i < set->count; i++, cloth++) {
        cloth_update(cloth, unit, node, fall);
    }
}

void node_cloth_vertices_keep(ModelNode *node)
{
    if (!node->vertex_copies) {
        return;
    }
    if (!world_paused && !node->cloths->hold) {
        return;
    }
    ClothSet *set = node->cloths;
    Cloth *cloth = set->cloths;
    // @bug logic: if queueing fails, held cloth draws with unnormalized
    // normals. only cloth_vertices_write has a CPU fallback
    node_queue_normalize_normals(node);
    for (char i = 0; i < set->count; i++, cloth++) {
        ClothMesh *mesh = cloth->mesh;
        NormalVertex *to = vertex_copy_vertices(node->vertex_copies, false);
        const NormalVertex *from =
            vertex_copy_vertices(node->vertex_copies, true);
        ClothVertex *vertex = mesh->vertices;
        for (unsigned int n = mesh->vertex_count; n; n--, vertex++) {
            to[vertex->vertex] = from[vertex->vertex];
        }
    }
}

void units_cloths_reset(int index)
{
    if (index < UNITS) {
        unit_cloths_reset(&units[index]);
        return;
    }
    for (int i = 0; i < UNITS; i++) {
        unit_cloths_reset(&units[i]);
    }
}

void unit_cloths_reset(Unit *unit)
{
    int count = unit_part_count(unit);
    for (int i = 0; i < count; i++) {
        if (unit->part_used[i]) {
            ClothSet *set = unit->part_nodes[i]->cloths;
            if (set) {
                Cloth *cloth = set->cloths;
                for (short n = set->count; n != 0; n--, cloth++) {
                    cloth->settling_steps = CLOTH_UNPLACED;
                }
            }
        }
    }
}

void unit_cloth_normals_rebuild_set(Unit *unit, short mesh_index, char cloth,
                                    unsigned char rebuild)
{
    ClothFlagSet change;
    change.cloth = cloth;
    change.value = rebuild;
    if (mesh_index < 0) {
        unit_parts_visit(unit, node_cloth_normals_rebuild_set, &change);
        return;
    }
    ModelNode *node = model_node_first(unit->model, mesh_index);
    if (node) {
        node_cloth_normals_rebuild_set(node, &change);
    }
}

int node_cloth_normals_rebuild_set(ModelNode *node, void *context)
{
    ClothFlagSet *change = (ClothFlagSet *)context;
    ClothSet *cloths = node->cloths;
    if (!cloths) {
        return 1;
    }
    Cloth *cloth = cloths->cloths;
    unsigned char count = cloths->count;
    if (change->cloth >= 0) {
        count = 1;
        cloth = &cloth[change->cloth];
    }
    for (; count; count--, cloth++) {
        cloth->keep_normals = !change->value;
    }
    return 1;
}

void unit_cloth_keep_above_set(Unit *unit, short mesh_index, char cloth,
                               unsigned char keep)
{
    ClothFlagSet change;
    change.cloth = cloth;
    change.value = keep;
    if (mesh_index < 0) {
        unit_parts_visit(unit, node_cloth_keep_above_set, &change);
        return;
    }
    ModelNode *node = model_node_first(unit->model, mesh_index);
    if (node) {
        node_cloth_keep_above_set(node, &change);
    }
}

int node_cloth_keep_above_set(ModelNode *node, void *context)
{
    ClothFlagSet *change = (ClothFlagSet *)context;
    ClothSet *cloths = node->cloths;
    if (!cloths) {
        return 1;
    }
    Cloth *cloth = cloths->cloths;
    unsigned char count = cloths->count;
    if (change->cloth >= 0) {
        count = 1;
        cloth = &cloth[change->cloth];
    }
    for (; count; count--, cloth++) {
        cloth->keep_above = change->value;
    }
    return 1;
}

void cloth_update(Cloth *cloth, Unit *unit, ModelNode *node, float fall)
{
    // @hack link: an unread model parameter on cloth_vertices_write. this
    // preserves cloth_update, node_cloths_step and the two node steps
    // unit_part_node_step and unit_child_node_step
    Model *model = unit->model;
    if (cloth->settling_steps == CLOTH_UNPLACED) {
        cloth_place(cloth, node->matrix);
        for (int i = 0; i < PLACE_STEPS; i++) {
            cloth_step(cloth, node, fall);
            cloth_shapes_collide(cloth, unit);
        }
    }
    cloth_step(cloth, node, fall);
    cloth_shapes_collide(cloth, unit);
    cloth_vertices_write(cloth, node, model);
}

// reset positions and velocities before settling
void cloth_place(Cloth *cloth, const Matrix *matrix)
{
    ClothAnchor *anchor = cloth->mesh->anchors;
    ClothPoint *point = cloth->points;
    cloth->settling_steps = SETTLE_STEPS;
    for (int i = 0; i < cloth->count; i++, point++, anchor++) {
        point_transform_inline(&point->position.x, anchor->position, matrix);
        floats3_copy(&point->previous.x, &point->position.x);
        point->velocity.x = 0.0F;
        point->velocity.y = 0.0F;
        point->velocity.z = 0.0F;
        point->velocity.w = 1.0F;
    }
}

// move each chain's loose points by their velocity, and then bring them back
// within reach of the points beside them. the first of each follows its
// anchor
void cloth_step(Cloth *cloth, ModelNode *node, float fall)
{
    // @hack redundant: five locals nothing reads
    int unread_a = 0, unread_b = 0, unread_c = 0, unread_d = 0, unread_e = 0;
    unsigned int chain;
    ClothPoint *point = cloth->points;
    ClothMesh *mesh = cloth->mesh;
    ClothAnchor *anchor = mesh->anchors;
    // @hack redundant: settling_steps is tested twice, not once
    float settling;
    if (cloth->settling_steps != 0) {
        settling = 1.0F - cloth->settling_steps * SETTLE_DAMPING;
    } else {
        settling = 1.0F;
    }
    float stiffness = mesh->stiffness + cloth->stiffness;
    if (cloth->settling_steps != 0) {
        cloth->settling_steps--;
    }
    for (chain = 0; chain < mesh->chain_count; chain++) {
        ClothAnchor *anchor_before = anchor;
        point_transform_inline(&point->position.x, anchor->position,
                               node->matrix);
        floats3_copy(&point->previous.x, &point->position.x);
        point++;
        anchor++;
        for (unsigned int i = 1; i < mesh->chain_length;
             i++, anchor++, point++) {
            Vector *velocity = &point->velocity;
            Vector step;
            step.x = point->position.x;
            step.x -= point->previous.x;
            step.y = point->position.y - point->previous.y;
            step.z = point->position.z - point->previous.z;
            vector_add(&point->velocity, velocity, &step);
            if (stiffness > 0.0F) {
                // point i takes 1 - (i / chain_length)^4 of the pull
                float along = (float)i;
                along *= along;
                float length = (float)mesh->chain_length;
                length *= length;
                Vector offset;
                offset.w = 1.0F;
                offset.x = anchor->position[0] - anchor_before->position[0];
                offset.y = anchor->position[1] - anchor_before->position[1];
                offset.z = anchor->position[2] - anchor_before->position[2];
                point_transform_inline(&offset.x, &offset.x, node->matrix);
                floats3_subtract(&offset.x, &offset.x, &node->matrix->m[12]);
                vector_scale(&offset, &offset,
                             (1.0F - along * along / (length * length)) /
                                 anchor->limit * stiffness);
                vector_add(velocity, velocity, &offset);
                anchor_before = anchor;
            }
            vector_scale(&point->velocity, &point->velocity,
                         mesh->velocity_kept);
            if (cloth_takes_wind) {
                Vector wind;
                if (::wind.stopped) {
                    wind.x = wind.y = wind.z = 0.0F;
                } else {
                    wind.x = vector_zero.x;
                    wind.y = vector_zero.y;
                    wind.z = vector_zero.z;
                    Vector *sample = &wind_samples[(wind_sample_next - 1) &
                                                   (WIND_SAMPLES - 1)];
                    wind.x = wind.x + sample->x;
                    wind.y = wind.y + sample->y;
                    wind.z = wind.z + sample->z;
                }
                float share = anchor->wind * mesh->weight * WIND_SCALE;
                vector_scale(&wind, &wind, share > 1.0F ? 1.0F : share);
                vector_add(&point->velocity, velocity, &wind);
            }
            vector_scale(&point->velocity, &point->velocity, settling);
            point->velocity.y -= (node->cloths->weight + mesh->weight) * fall;
            floats3_copy(&point->previous.x, &point->position.x);
            point->position.x += velocity->x;
            float *y = &point->position.y;
            *y += velocity->y;
            point->position.z += velocity->z;
        }
    }
    for (unsigned int i = 1; i < mesh->chain_length; i++) {
        for (chain = 0; chain < mesh->chain_count; chain++) {
            ClothPoint *at = &cloth->points[chain * mesh->chain_length + i];
            anchor = &mesh->anchors[chain * mesh->chain_length + i];
            point_keep_within(&at[-1].position.x, &at->position.x,
                              anchor->limit);
        }
        // an open cloth is spaced from its middle chain out, and a closed one
        // round its ring
        if (!mesh->closed) {
            for (chain = mesh->chain_count / 2; chain != 0; chain--) {
                ClothPoint *at =
                    &cloth->points[(chain - 1) * mesh->chain_length + i];
                anchor = &mesh->anchors[(chain - 1) * mesh->chain_length + i];
                points_set_distance(&at->position.x,
                                    &at[mesh->chain_length].position.x,
                                    anchor->after);
            }
            for (chain = mesh->chain_count / 2 + 1; chain < mesh->chain_count;
                 chain++) {
                ClothPoint *at = &cloth->points[chain * mesh->chain_length + i];
                anchor = &mesh->anchors[chain * mesh->chain_length + i];
                points_set_distance(&at->position.x,
                                    &(at - mesh->chain_length)->position.x,
                                    anchor->before);
            }
        } else {
            for (chain = 0; chain < mesh->chain_count; chain++) {
                ClothPoint *at = &cloth->points[chain * mesh->chain_length + i];
                ClothAnchor *anchor_at =
                    &mesh->anchors[chain * mesh->chain_length + i];
                ClothPoint *other;
                if (chain != 0) {
                    other = at - mesh->chain_length;
                } else {
                    other = &cloth->points[(mesh->chain_count - 1) *
                                               mesh->chain_length +
                                           i];
                }
                points_set_distance(&at->position.x, &other->position.x,
                                    anchor_at->before);
            }
        }
    }
}

// update this frame's copy of the first vertex run from cloth points in node
// space
void cloth_vertices_write(Cloth *cloth, ModelNode *node, Model *model)
{
    NormalVertex *vertices = vertex_copy_vertices(node->vertex_copies, false);
    // original vertices if their normals are preserved, otherwise null
    const NormalVertex *kept;
    if (cloth->keep_normals) {
        if (node->vertex_copies) {
            kept = (const NormalVertex *)vertex_buffer_data(
                node->vertex_copies->source);
        } else {
            kept = 0;
        }
    } else {
        kept = 0;
    }
    // @hack redundant: a test of kept whose arms are alike
    ClothPoint *begin;
    if (kept) {
        begin = cloth->points;
    } else {
        begin = cloth->points;
    }
    ClothPoint *point = begin;
    ClothMesh *mesh = cloth->mesh;
    ClothAnchor *anchor = mesh->anchors;
    for (unsigned int i = 0; i < mesh->anchor_count; i++, anchor++, point++) {
        Vector at;
        matrix_transform_point(node->inverse, &at.x, &point->position.x);
        for (unsigned int j = 0; j < anchor->vertex_count; j++) {
            const ClothVertex *vertex = &mesh->vertices[anchor->vertices[j]];
            NormalVertex *to = &vertices[vertex->vertex];
            to->position.x = vertex->offset[0] + at.x;
            to->position.y = vertex->offset[1] + at.y;
            to->position.z = vertex->offset[2] + at.z;
            if (kept) {
                const NormalVertex *from = &kept[vertex->vertex];
                to->normal.x = from->normal.x;
                to->normal.y = from->normal.y;
                to->normal.z = from->normal.z;
            } else {
                to->normal.z = 0.0F;
                to->normal.y = 0.0F;
                to->normal.x = 0.0F;
            }
        }
    }
    if (!kept) {
        cloth_normals_build(mesh, vertices);
        if (!node_queue_normalize_normals(node)) {
            ClothVertex *vertex = mesh->vertices;
            for (unsigned int i = mesh->vertex_count; i; i--, vertex++) {
                NormalVertex *to = &vertices[vertex->vertex];
                normal_normalize(&to->normal.x, &to->normal.x);
            }
        }
    }
}

// rebuild the vertices' normals, and leave their lengths as the sums come out.
// the caller clears them first
void cloth_normals_build(ClothMesh *mesh, NormalVertex *vertices)
{
    StartNormal *start = mesh->start_normals;
    unsigned short (*triangle)[3] = mesh->triangles;
    for (unsigned int i = mesh->start_normal_count; i; i--, start++) {
        vertices[start->vertex].normal = start->normal;
    }
    for (unsigned int i = mesh->triangle_count; i; i--, triangle++) {
        NormalVertex *a = &vertices[(*triangle)[0]];
        NormalVertex *b = &vertices[(*triangle)[1]];
        NormalVertex *c = &vertices[(*triangle)[2]];
        triangle_normal_add(&a->normal.x, &b->normal.x, &c->normal.x,
                            &a->position.x, &b->position.x, &c->position.x);
    }
}

// push the cloth out of the unit's shapes that block it. if the cloth is kept
// above the unit's position, push it above that too
void cloth_shapes_collide(Cloth *cloth, Unit *unit)
{
    Model *model = unit->model;
    Pack *shapes = pack_child_at(&model->file->pack, MODEL_SECTION_SHAPES);
    int count = shapes ? shapes->count : 0;
    for (int i = 0; i < count; i++) {
        // meshes beyond the part list need their own nodes
        //
        // @hack redundant: check part_count twice for the same index
        ModelNode *node = i < unit->part_count ? unit->part_nodes[i]
                                               : model_node_first(model, i);
        if (i < unit->part_count && !unit->part_used[i]) {
            continue;
        }
        if (!node->shown) {
            continue;
        }
        // @hack redundant: each node calls model_file_shape again for a shape
        // already in shapes
        ModelShape *shape = model_file_shape(model->file, node->mesh_index);
        if (!shape) {
            continue;
        }
        if (!(shape->flags & MODEL_SHAPE_BLOCKS_CLOTH)) {
            continue;
        }
        switch (shape->kind) {
        case MODEL_SHAPE_BOX:
            cloth_keep_out_of_box(cloth, &shape->box, node->inverse,
                                  node->matrix);
            break;
        case MODEL_SHAPE_ROUNDED_BOX:
            cloth_keep_out_of_rounded_box(cloth, &shape->box, node->inverse,
                                          node->matrix);
            break;
        case MODEL_SHAPE_CAPSULE:
            cloth_keep_out_of_capsule(cloth, &shape->capsule, node->matrix);
            break;
        case MODEL_SHAPE_SPHERE:
            cloth_keep_out_of_sphere(cloth, &shape->sphere, node->matrix);
            break;
        }
    }
    if (cloth->keep_above) {
        cloth_keep_above(cloth, unit->position[1]);
    }
}

// push each loose point in the box out through its nearest face. `into` takes
// a point to the box's space, and back takes it out again
void cloth_keep_out_of_box(Cloth *cloth, const ModelBox *box,
                           const Matrix *into, const Matrix *back)
{
    ClothMesh *mesh = cloth->mesh;
    ClothPoint *point = cloth->points;
    for (unsigned int chain = 0; chain < mesh->chain_count; chain++) {
        point++;
        for (unsigned int i = 1; i < mesh->chain_length; i++, point++) {
            Vector at;
            matrix_transform_point(into, &at.x, &point->position.x);
            float depth[FACES]; // how far inside each face the point is
            depth[FACE_X_LOW] = at.x - box->x.low;
            if (depth[FACE_X_LOW] < 0.0F) {
                continue;
            }
            depth[FACE_X_HIGH] = box->x.high - at.x;
            if (depth[FACE_X_HIGH] < 0.0F) {
                continue;
            }
            depth[FACE_Y_LOW] = at.y - box->y.low;
            if (depth[FACE_Y_LOW] < 0.0F) {
                continue;
            }
            depth[FACE_Y_HIGH] = box->y.high - at.y;
            if (depth[FACE_Y_HIGH] < 0.0F) {
                continue;
            }
            depth[FACE_Z_LOW] = at.z - box->z.low;
            if (depth[FACE_Z_LOW] < 0.0F) {
                continue;
            }
            depth[FACE_Z_HIGH] = box->z.high - at.z;
            if (depth[FACE_Z_HIGH] < 0.0F) {
                continue;
            }
            int nearest = 0;
            for (int face = 1; face < FACES; face++) {
                if (depth[nearest] > depth[face]) {
                    nearest = face;
                }
            }
            switch (nearest) {
            case FACE_X_LOW:
                at.x -= depth[nearest];
                break;
            case FACE_X_HIGH:
                at.x += depth[nearest];
                break;
            case FACE_Y_LOW:
                at.y -= depth[nearest];
                break;
            case FACE_Y_HIGH:
                at.y += depth[nearest];
                break;
            case FACE_Z_LOW:
                at.z -= depth[nearest];
                break;
            default:
                at.z += depth[nearest];
                break;
            }
            matrix_transform_point(back, &point->position.x, &at.x);
        }
    }
}

// push each loose point in the rounded box out of it. the box is what lies
// within its radius of a rectangle at the middle of its depth
void cloth_keep_out_of_rounded_box(Cloth *cloth, const ModelBox *box,
                                   const Matrix *into, const Matrix *back)
{
    ClothMesh *mesh = cloth->mesh;
    ClothPoint *point = cloth->points;
    for (unsigned int chain = 0; chain < mesh->chain_count; chain++) {
        point++;
        for (unsigned int i = 1; i < mesh->chain_length; i++, point++) {
            Vector at;
            matrix_transform_point(into, &at.x, &point->position.x);
            if (!(at.x < box->x.high && at.x > box->x.low &&
                  at.y < box->y.high && at.y > box->y.low &&
                  at.z < box->z.high && at.z > box->z.low)) {
                continue;
            }
            Vector out; // from the rectangle's nearest point
            out.x = 0.0F;
            out.y = 0.0F;
            out.w = 1.0F;
            float radius = (box->z.high - box->z.low) * 0.5F;
            if (at.x > box->x.high - radius) {
                out.x = at.x - (box->x.high - radius);
            } else if (at.x < box->x.low + radius) {
                out.x = at.x - (box->x.low + radius);
            }
            if (at.y > box->y.high - radius) {
                out.y = at.y - (box->y.high - radius);
            } else if (at.y < box->y.low + radius) {
                out.y = at.y - (box->y.low + radius);
            }
            out.z = at.z - (box->z.low + radius);
            float length = sqrt(vector_dot_inline(&out, &out));
            if (length > 0.0F && length < radius) {
                vector_scale(&out, &out, (radius - length) / length);
                vector_add(&at, &at, &out);
                point_transform(&point->position.x, &at.x, back);
            }
        }
    }
}

// push the cloth's crossings out of the sphere, both ends alike. a crossing
// joins the loose points at one index of two chains beside each other
void cloth_keep_out_of_sphere(Cloth *cloth, const ModelSphere *sphere,
                              const Matrix *matrix)
{
    ClothMesh *mesh = cloth->mesh;
    Vector centre;
    point_set(&centre, sphere->centre[0], sphere->centre[1], sphere->centre[2]);
    matrix_transform_point(matrix, &centre.x, &centre.x);
    for (unsigned int i = 1; i < mesh->chain_length; i++) {
        ClothPoint *previous;
        if (!mesh->closed) {
            previous = 0;
        } else {
            previous =
                &cloth
                     ->points[(mesh->chain_count - 1) * mesh->chain_length + i];
        }
        for (unsigned int chain = 0; chain < mesh->chain_count; chain++) {
            ClothPoint *point = &cloth->points[mesh->chain_length * chain + i];
            if (previous) {
                Vector nearest;
                float distance = segment_distance(
                    &centre, &nearest, &previous->position, &point->position);
                if (distance < sphere->radius) {
                    if (distance == 0.0F) {
                        distance = ZERO_DISTANCE_DIVISOR;
                    }
                    Vector away;
                    vector_subtract(&away, &nearest, &centre);
                    vector_scale(&away, &away,
                                 (sphere->radius - distance) / distance);
                    vector_add(&previous->position, &previous->position, &away);
                    vector_add(&point->position, &point->position, &away);
                }
            }
            previous = point;
        }
    }
}

// push cloth crossings outside the capsule as for a sphere. for a single open
// chain, push the links instead. the first link's push also moves the pinned
// point until the next step
void cloth_keep_out_of_capsule(Cloth *cloth, const AxisCapsule *capsule,
                               const Matrix *matrix)
{
    ClothMesh *mesh = cloth->mesh;
    Vector start;
    Vector end;
    Vector on_cloth;
    Vector on_axis;
    switch (float_to_int(capsule->axis)) {
    case AXIS_X:
        start.x = capsule->low;
        start.y = capsule->centre_b;
        start.z = capsule->centre_a;
        end.x = capsule->high;
        end.y = capsule->centre_b;
        end.z = capsule->centre_a;
        break;
    case AXIS_Y:
        start.x = capsule->centre_a;
        start.y = capsule->low;
        start.z = capsule->centre_b;
        end.x = capsule->centre_a;
        end.y = capsule->high;
        end.z = capsule->centre_b;
        break;
    default:
        start.x = capsule->centre_a;
        start.y = capsule->centre_b;
        start.z = capsule->low;
        end.x = capsule->centre_a;
        end.y = capsule->centre_b;
        end.z = capsule->high;
        break;
    }
    matrix_transform_point(matrix, &start.x, &start.x);
    matrix_transform_point(matrix, &end.x, &end.x);
    Vector centre;
    vector_subtract(&centre, &end, &start);
    vector_scale(&centre, &centre, 0.5F);
    float half = sqrtf(vector_dot_inline(&centre, &centre));
    centre.x += start.x;
    centre.y += start.y;
    centre.z += start.z;
    float reach = half + capsule->radius;
    float reach_squared = reach * reach;
    for (unsigned int i = 1; i < mesh->chain_length; i++) {
        ClothPoint *previous = 0;
        if (mesh->closed) {
            previous =
                &cloth
                     ->points[(mesh->chain_count - 1) * mesh->chain_length + i];
        } else if (mesh->chain_count == 1) {
            previous = &cloth->points[i - 1];
        }
        unsigned int chain = 0;
        while (chain < mesh->chain_count) {
            ClothPoint *point = &cloth->points[mesh->chain_length * chain + i];
            Vector middle;
            if (previous) {
                vector_subtract(&middle, &previous->position, &point->position);
                vector_scale(&middle, &middle, 0.5F);
                float crossing_half_squared =
                    vector_dot_inline(&middle, &middle);
                vector_add(&middle, &middle, &point->position);
                // @bug logic: adding squared reaches instead of squaring their
                // sum rejects some crossings that enter the capsule
                if (!(vector_distance_squared_inline(&centre, &middle) >=
                      crossing_half_squared + reach_squared)) {
                    float distance = segments_distance(
                        &start, &end, &previous->position, &point->position,
                        &on_axis, &on_cloth);
                    if (distance < capsule->radius) {
                        if (distance == 0.0F) {
                            distance = ZERO_DISTANCE_DIVISOR;
                        }
                        Vector away;
                        vector_subtract(&away, &on_cloth, &on_axis);
                        vector_scale(&away, &away,
                                     (capsule->radius - distance) / distance);
                        vector_add(&previous->position, &previous->position,
                                   &away);
                        vector_add(&point->position, &point->position, &away);
                    }
                }
            }
            ++chain;
            previous = point;
        }
    }
}

void cloth_keep_above(Cloth *cloth, float least)
{
    ClothMesh *mesh = cloth->mesh;
    ClothPoint *point = cloth->points;
    for (unsigned int chain = 0; chain < mesh->chain_count; chain++) {
        point++;
        for (unsigned int i = 1; i < mesh->chain_length; i++, point++) {
            if (point->position.y < least) {
                point->position.y = least;
            }
        }
    }
}

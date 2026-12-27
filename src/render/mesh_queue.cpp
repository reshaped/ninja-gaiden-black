// mesh and part sorting
//
// opaque meshes queue one draw per pass. passes without depth sorting use the
// first part's sort key. below full alpha the mesh draws as one item.
// queued_by_part meshes sort visible parts individually by sphere or key,
// grouping only the opaque near parts.
//
// has_far_depth adds a second draw for far items unless the mesh fades as a
// single item. the first sorts halfway to the far plane. the second writes
// depth

#include <math.h>
#include "camera/view.h"
#include "math/matrix.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/vertex_buffer_pool.h"

// all draws queued by one mesh_queue call share this record
struct MeshDraw {
    Matrix *matrix; // null if matrix_pool is full
    Model *model; // nothing reads it
    Mesh *mesh;
    int index; // mesh index in the model. unused
    float alpha;
    PassStates *states; // or null
};

enum PartDrawKind { PART_DRAW_MESH, PART_DRAW_NODE };

// a part queued by itself
struct PartDraw {
    int kind; // a PartDrawKind
    union {
        MeshDraw *mesh; // PART_DRAW_MESH's
        ModelNode *node; // PART_DRAW_NODE's
    };
    unsigned int part; // the part's index in its mesh
    float alpha; // nothing reads it for a PART_DRAW_NODE
};

void mesh_draw_queued(MeshDraw *draw);
void mesh_near_parts_draw_queued(MeshDraw *draw);
void mesh_far_parts_draw_queued(MeshDraw *draw);
void mesh_far_parts_draw_queued_writing_depth(MeshDraw *draw);
void mesh_first_parts_draw_queued(MeshDraw *draw);
void mesh_middle_parts_draw_queued(MeshDraw *draw);
void mesh_last_parts_draw_queued(MeshDraw *draw);
void part_draw_queued(PartDraw *part_draw);
void part_draw_queued_writing_depth(PartDraw *part_draw);
void node_draw_queued(ModelNode *node);
void node_near_parts_draw_queued(ModelNode *node);
void node_far_parts_draw_queued_writing_depth(ModelNode *node);
void node_first_parts_draw_queued(ModelNode *node);
void node_middle_parts_draw_queued(ModelNode *node);
void node_last_parts_draw_queued(ModelNode *node);

PartDraw part_draws[PART_DRAWS];

MeshDraw mesh_draws[MESH_DRAWS];

int mesh_draw_count = 0;

int mesh_draw_count_before = 0;

int part_draw_count = 0;

int part_draw_count_before = 0;

void node_draw_prepare(ModelNode *node)
{
    node_lighting_apply(&node->lighting);
    if (node->vertex_copies) {
        vertex_copies_select(node->vertex_copies);
    }
}

// the bucket of a pass that goes by sort key
int pass_bucket(unsigned char pass)
{
    if (pass == MESH_PASS_MIDDLE) {
        return DRAW_MIDDLE;
    }
    if (pass == MESH_PASS_LAST) {
        return DRAW_LAST;
    }
    return DRAW_FIRST;
}

void mesh_queue_body(Model *model, PassStates *states, int index,
                     const Matrix *matrix, float alpha, int group)
{
    Mesh *mesh = model_file_mesh(model->file, index);
    MeshDraw *draw = &mesh_draws[mesh_draw_count];
    if (steps_left().count) {
        return;
    }
    DrawKey depth;
    if (!sphere_visible(matrix, &mesh->sphere, &depth.depth)) {
        return;
    }
    // @bug logic: incrementing before the limit check wastes the last mesh slot
    mesh_draw_count++;
    if (mesh_draw_count >= MESH_DRAWS) {
        return;
    }
    // @bug memory: if matrix_pool fills, both culling and drawing dereference a
    // null matrix
    draw->matrix = matrix_pool_add(matrix);
    draw->model = model;
    draw->mesh = mesh;
    draw->index = index;
    draw->alpha = alpha;
    draw->states = states;
    if (mesh->passes == MESH_PASS_NEAR && !(alpha < 1.0F)) {
        DrawItem item;
        item.key.order = depth.order;
        item.argument = (DrawArgument)draw;
        item.function = DRAW_CALLBACK(mesh_draw_queued);
        draw_queue_add(group, &item, DRAW_NEAR_FIRST);
        return;
    }
    if (!mesh->queued_by_part) {
        DrawItem item;
        item.key.depth = depth.depth;
        item.argument = (DrawArgument)draw;
        if (alpha < 1.0F) {
            item.function = DRAW_CALLBACK(mesh_draw_queued);
            draw_queue_add(group, &item, DRAW_FAR_FIRST);
            return;
        }
        if (mesh->passes & MESH_PASS_NEAR) {
            item.function = DRAW_CALLBACK(mesh_near_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_NEAR_FIRST);
        }
        if (mesh->passes & MESH_PASS_FAR) {
            if (mesh->has_far_depth) {
                item.function =
                    DRAW_CALLBACK(mesh_far_parts_draw_queued_writing_depth);
                draw_queue_add(group, &item, DRAW_FAR_FIRST);
                item.key.depth = (camera.view_far + item.key.depth) * 0.5F;
            }
            item.function = DRAW_CALLBACK(mesh_far_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_FAR_FIRST);
        }
        if (mesh->passes & MESH_PASS_FIRST) {
            MeshPart *part = mesh->parts;
            while (part->pass != MESH_PASS_FIRST) {
                part++;
            }
            item.key.order = part->sort_key;
            item.function = DRAW_CALLBACK(mesh_first_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_FIRST);
        }
        if (mesh->passes & MESH_PASS_MIDDLE) {
            MeshPart *part = mesh->parts;
            while (part->pass != MESH_PASS_MIDDLE) {
                part++;
            }
            item.key.order = part->sort_key;
            item.function = DRAW_CALLBACK(mesh_middle_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_MIDDLE);
        }
        if (mesh->passes & MESH_PASS_LAST) {
            MeshPart *part = mesh->parts;
            while (part->pass != MESH_PASS_LAST) {
                part++;
            }
            item.key.order = part->sort_key;
            item.function = DRAW_CALLBACK(mesh_last_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_LAST);
        }
    } else {
        DrawItem item;
        MeshPart *part = mesh->parts;
        if ((mesh->passes & MESH_PASS_NEAR) && !(alpha < 1.0F)) {
            item.key.order = depth.order;
            item.argument = (DrawArgument)draw;
            item.function = DRAW_CALLBACK(mesh_near_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_NEAR_FIRST);
        }
        for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
            if ((part->word & MESH_PASS_NEAR << 8) && !(alpha < 1.0F)) {
                continue;
            }
            if (!sphere_visible(draw->matrix, &part->sphere, &item.key.depth)) {
                continue;
            }
            // @bug logic: incrementing before the limit check wastes the last
            // part slot
            PartDraw *part_draw = &part_draws[part_draw_count++];
            if (part_draw_count >= PART_DRAWS) {
                continue;
            }
            part_draw->kind = PART_DRAW_MESH;
            part_draw->mesh = draw;
            part_draw->part = i;
            part_draw->alpha = alpha;
            item.argument = (DrawArgument)part_draw;
            item.function = DRAW_CALLBACK(part_draw_queued);
            int bucket;
            if (!(part->pass & MESH_PASS_FAR) && !(alpha < 1.0F)) {
                item.key.order = part->sort_key;
                bucket = pass_bucket(part->pass);
            } else {
                bucket = DRAW_FAR_FIRST;
                if (mesh->has_far_depth) {
                    item.function =
                        DRAW_CALLBACK(part_draw_queued_writing_depth);
                    draw_queue_add(group, &item, DRAW_FAR_FIRST);
                    item.key.depth = (camera.view_far + item.key.depth) * 0.5F;
                    item.function = DRAW_CALLBACK(part_draw_queued);
                }
            }
            draw_queue_add(group, &item, bucket);
        }
    }
}

void node_mesh_queue(Model *model, ModelNode *node, int group)
{
    Mesh *mesh = model_file_mesh(model->file, node->mesh_index);
    if (steps_left().count) {
        return;
    }
    if (!node->shown) {
        return;
    }
    Vector sphere;
    DrawKey depth;
    vector_scale_all(&sphere, &mesh->sphere, node->scale);
    if (!sphere_visible(node->matrix, &sphere, &depth.depth)) {
        return;
    }
    if (mesh->passes == MESH_PASS_NEAR && !(node->alpha < 1.0F)) {
        DrawItem item;
        item.key.order = depth.order;
        item.argument = (DrawArgument)node;
        item.function = DRAW_CALLBACK(node_draw_queued);
        draw_queue_add(group, &item, DRAW_NEAR_FIRST);
        return;
    }
    if (!mesh->queued_by_part) {
        DrawItem item;
        item.key.depth = depth.depth;
        item.argument = (DrawArgument)node;
        if (node->alpha < 1.0F) {
            item.function = DRAW_CALLBACK(node_draw_queued);
            draw_queue_add(group, &item, DRAW_FAR_FIRST);
            return;
        }
        if (mesh->passes & MESH_PASS_NEAR) {
            item.function = DRAW_CALLBACK(node_near_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_NEAR_FIRST);
        }
        if (mesh->passes & MESH_PASS_FAR) {
            if (mesh->has_far_depth) {
                item.function =
                    DRAW_CALLBACK(node_far_parts_draw_queued_writing_depth);
                draw_queue_add(group, &item, DRAW_FAR_FIRST);
                item.key.depth = (camera.view_far + item.key.depth) * 0.5F;
            }
            item.function = DRAW_CALLBACK(node_far_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_FAR_FIRST);
        }
        if (mesh->passes & MESH_PASS_FIRST) {
            MeshPart *part = mesh->parts;
            while (part->pass != MESH_PASS_FIRST) {
                part++;
            }
            item.key.order = part->sort_key;
            item.function = DRAW_CALLBACK(node_first_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_FIRST);
        }
        if (mesh->passes & MESH_PASS_MIDDLE) {
            MeshPart *part = mesh->parts;
            while (part->pass != MESH_PASS_MIDDLE) {
                part++;
            }
            item.key.order = part->sort_key;
            item.function = DRAW_CALLBACK(node_middle_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_MIDDLE);
        }
        if (mesh->passes & MESH_PASS_LAST) {
            MeshPart *part = mesh->parts;
            while (part->pass != MESH_PASS_LAST) {
                part++;
            }
            item.function = DRAW_CALLBACK(node_last_parts_draw_queued);
            item.key.order = part->sort_key;
            draw_queue_add(group, &item, DRAW_LAST);
        }
    } else {
        DrawItem item;
        MeshPart *part = mesh->parts;
        if ((mesh->passes & MESH_PASS_NEAR) && !(node->alpha < 1.0F)) {
            item.key.order = depth.order;
            item.argument = (DrawArgument)node;
            item.function = DRAW_CALLBACK(node_near_parts_draw_queued);
            draw_queue_add(group, &item, DRAW_NEAR_FIRST);
        }
        for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
            if ((part->word & MESH_PASS_NEAR << 8) && !(node->alpha < 1.0F)) {
                continue;
            }
            vector_scale_all(&sphere, &part->sphere, node->scale);
            if (!sphere_visible(node->matrix, &sphere, &item.key.depth)) {
                continue;
            }
            // @bug logic: incrementing before the limit check wastes the last
            // part slot
            PartDraw *part_draw = &part_draws[part_draw_count++];
            if (part_draw_count >= PART_DRAWS) {
                continue;
            }
            part_draw->kind = PART_DRAW_NODE;
            part_draw->node = node;
            part_draw->part = i;
            part_draw->alpha = node->alpha;
            item.argument = (DrawArgument)part_draw;
            item.function = DRAW_CALLBACK(part_draw_queued);
            int bucket;
            if (!(part->pass & MESH_PASS_FAR) && !(node->alpha < 1.0F)) {
                item.key.order = part->sort_key;
                bucket = pass_bucket(part->pass);
            } else {
                bucket = DRAW_FAR_FIRST;
                if (mesh->has_far_depth) {
                    item.function =
                        DRAW_CALLBACK(part_draw_queued_writing_depth);
                    draw_queue_add(group, &item, DRAW_FAR_FIRST);
                    item.key.depth = (camera.view_far + item.key.depth) * 0.5F;
                    item.function = DRAW_CALLBACK(part_draw_queued);
                }
            }
            draw_queue_add(group, &item, bucket);
        }
    }
}

int node_part_item_make(Model *model, ModelNode *node, DrawItem *item,
                        int *bucket, unsigned int index)
{
    Mesh *mesh = model_file_mesh(model->file, node->mesh_index);
    MeshPart *part = &mesh->parts[index];
    item->argument = 0;
    item->function = 0;
    *bucket = DRAW_BUCKETS;
    if (!node->shown) {
        return 0;
    }
    Vector sphere;
    vector_scale_all(&sphere, &part->sphere, node->scale);
    // @bug logic: this tests the original sphere and ignores the scaled copy,
    // so a visible part of an enlarged node can disappear
    if (!sphere_visible(node->matrix, &part->sphere, &item->key.depth)) {
        return 0;
    }
    // @bug logic: incrementing before the limit check wastes the last part slot
    PartDraw *part_draw = &part_draws[part_draw_count++];
    if (part_draw_count >= PART_DRAWS) {
        return 0;
    }
    part_draw->kind = PART_DRAW_NODE;
    part_draw->node = node;
    part_draw->part = index;
    part_draw->alpha = node->alpha;
    item->argument = (DrawArgument)part_draw;
    item->function = DRAW_CALLBACK(part_draw_queued);
    if ((mesh->passes & MESH_PASS_NEAR) && !(node->alpha < 1.0F)) {
        *bucket = DRAW_NEAR_FIRST;
        return 1;
    }
    if (!(part->pass & MESH_PASS_FAR) && !(node->alpha < 1.0F)) {
        item->key.order = part->sort_key;
        *bucket = pass_bucket(part->pass);
    } else {
        *bucket = DRAW_FAR_FIRST;
    }
    return 1;
}

// enabling depth writes changes the shared PassStates for the rest of the
// frame. if the pool is full, skip the draw that requested the change

void mesh_draw_queued(MeshDraw *draw)
{
    mesh_draw(draw->mesh, draw->matrix, draw->states, draw->alpha);
}

void mesh_near_parts_draw_queued(MeshDraw *draw)
{
    mesh_draw_pass(draw->matrix, draw->mesh, draw->states, MESH_PASS_NEAR,
                   draw->alpha);
}

void mesh_far_parts_draw_queued(MeshDraw *draw)
{
    mesh_draw_pass(draw->matrix, draw->mesh, draw->states, MESH_PASS_FAR,
                   draw->alpha);
}

void mesh_far_parts_draw_queued_writing_depth(MeshDraw *draw)
{
    PassStates *mesh_states =
        pass_states_find_or_add(&draw->states, PASS_STATES_MESH);
    StateCommand *command = state_commands_take(1);
    if (!mesh_states || !command) {
        return;
    }
    STATE_COMMAND_PUSH(mesh_states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_ZWRITEENABLE, TRUE);
    mesh_draw_pass(draw->matrix, draw->mesh, draw->states, MESH_PASS_FAR,
                   draw->alpha);
}

void mesh_first_parts_draw_queued(MeshDraw *draw)
{
    mesh_draw_pass(draw->matrix, draw->mesh, draw->states, MESH_PASS_FIRST,
                   draw->alpha);
}

void mesh_middle_parts_draw_queued(MeshDraw *draw)
{
    mesh_draw_pass(draw->matrix, draw->mesh, draw->states, MESH_PASS_MIDDLE,
                   draw->alpha);
}

void mesh_last_parts_draw_queued(MeshDraw *draw)
{
    mesh_draw_pass(draw->matrix, draw->mesh, draw->states, MESH_PASS_LAST,
                   draw->alpha);
}

void part_draw_queued(PartDraw *part_draw)
{
    switch (part_draw->kind) {
    case PART_DRAW_MESH: {
        MeshDraw *draw = part_draw->mesh;
        mesh_part_draw(draw->mesh, draw->matrix, draw->states, part_draw->part,
                       part_draw->alpha);
        break;
    }
    case PART_DRAW_NODE: {
        ModelNode *node = part_draw->node;
        node_draw_prepare(node);
        mesh_part_draw(node->mesh, node->matrix, node->states, part_draw->part,
                       node->alpha);
        break;
    }
    }
}

void part_draw_queued_writing_depth(PartDraw *part_draw)
{
    Mesh *mesh = 0;
    const Matrix *matrix;
    float alpha;
    PassStates **states = 0;
    unsigned int index = 0;
    switch (part_draw->kind) {
    case PART_DRAW_MESH: {
        MeshDraw *draw = part_draw->mesh;
        mesh = draw->mesh;
        matrix = draw->matrix;
        states = &draw->states;
        index = part_draw->part;
        alpha = part_draw->alpha;
        break;
    }
    case PART_DRAW_NODE: {
        ModelNode *node = part_draw->node;
        node_draw_prepare(node);
        mesh = node->mesh;
        matrix = node->matrix;
        states = &node->states;
        index = part_draw->part;
        alpha = node->alpha;
        break;
    }
    }
    PassStates *part_states = pass_states_find_or_add(states, index);
    StateCommand *command = state_commands_take(1);
    if (!part_states || !command) {
        return;
    }
    STATE_COMMAND_PUSH(part_states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_ZWRITEENABLE, TRUE);
    mesh_part_draw(mesh, matrix, *states, index, alpha);
}

void node_draw_queued(ModelNode *node)
{
    node_draw_prepare(node);
    mesh_draw(node->mesh, node->matrix, node->states, node->alpha);
}

void node_near_parts_draw_queued(ModelNode *node)
{
    node_draw_prepare(node);
    mesh_draw_pass(node->matrix, node->mesh, node->states, MESH_PASS_NEAR,
                   node->alpha);
}

void node_far_parts_draw_queued(ModelNode *node)
{
    node_draw_prepare(node);
    mesh_draw_pass(node->matrix, node->mesh, node->states, MESH_PASS_FAR,
                   node->alpha);
}

void node_far_parts_draw_queued_writing_depth(ModelNode *node)
{
    PassStates *mesh_states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    StateCommand *command = state_commands_take(1);
    if (!mesh_states || !command) {
        return;
    }
    STATE_COMMAND_PUSH(mesh_states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_ZWRITEENABLE, TRUE);
    node_draw_prepare(node);
    mesh_draw_pass(node->matrix, node->mesh, node->states, MESH_PASS_FAR,
                   node->alpha);
}

void node_first_parts_draw_queued(ModelNode *node)
{
    node_draw_prepare(node);
    mesh_draw_pass(node->matrix, node->mesh, node->states, MESH_PASS_FIRST,
                   node->alpha);
}

void node_middle_parts_draw_queued(ModelNode *node)
{
    node_draw_prepare(node);
    mesh_draw_pass(node->matrix, node->mesh, node->states, MESH_PASS_MIDDLE,
                   node->alpha);
}

void node_last_parts_draw_queued(ModelNode *node)
{
    node_draw_prepare(node);
    mesh_draw_pass(node->matrix, node->mesh, node->states, MESH_PASS_LAST,
                   node->alpha);
}

int sphere_visible(const Matrix *matrix, const Vector *sphere, float *depth)
{
    Vector view;
    float radius = sphere->w;
    matrix_transform_point(matrix, &view.x, &sphere->x);
    matrix_transform_point(&camera_matrices.view, &view.x, &view.x);
    if (depth) {
        *depth = view.z;
    }
    if (radius < 0.0F) {
        return 1;
    }
    if (view.z + radius < camera.view_near) {
        return 0;
    }
    if (view.z - radius > camera.view_far) {
        return 0;
    }
    // test at the depth where the sphere would touch the view boundary.
    // if that lies behind the eye, both view axes must cross the sphere
    float half_angle = camera.view_angle * 0.5F;
    float ahead = sin(half_angle) * radius;
    float half_width = cos(half_angle) * radius;
    if (ahead + view.z < 0.0F) {
        radius *= radius;
        if (view.x * view.x + view.z * view.z > radius) {
            return 0;
        }
        if (view.y * view.y + view.z * view.z > radius) {
            return 0;
        }
        return 1;
    }
    view.z += ahead;
    Vector low;
    Vector high;
    vector_copy(&low, &view);
    vector_copy(&high, &view);
    low.x -= half_width;
    low.y -= half_width;
    high.x += half_width;
    high.y += half_width;
    point_transform(&low.x, &low.x, &camera_matrices.projection);
    point_transform(&high.x, &high.x, &camera_matrices.projection);
    // low and high lie at one depth, so they share a w
    float inverse = 1.0F / low.w;
    low.x *= inverse;
    low.y *= inverse;
    high.x *= inverse;
    high.y *= inverse;
    if (high.x < -1.0F || low.x > 1.0F || high.y < -1.0F || low.y > 1.0F) {
        return 0;
    } else {
        return 1;
    }
}

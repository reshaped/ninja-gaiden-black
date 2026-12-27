#include <d3d8types.h>
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_command.h"
#include "render/draw_queue.h"
#include "render/pass_states.h"
#include "scene/scene.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define JOINT_OFFSETS 7

// hide each CHAR_KASEK joint when scene_clock reaches its step
#define KASEK_FIRST_MESH 0x49
#define KASEK_FIRST_STEP 0x75
#define KASEK_SECOND_MESH 0x4a
#define KASEK_SECOND_STEP 0x185
// hide both CHAR_KOT_W joints for the entire scene
#define KOT_W_FIRST_MESH 0xb
#define KOT_W_SECOND_MESH 0x10
// the scale of the joints of CHAR_HYU_L and CHAR_HYU_R
#define HYU_SCALE 3.0F

void joint_offset(Vector *to, const Matrix *first, const Matrix *second,
                  float scale, int joint, const Vector *point);

// @hack spelling: a helper that takes z, y and x in that order and names the y
// products, not matrix_translate_xyz_inline
static inline void matrix_translate_zyx(float z, float y, float x)
{
    float dy = matrix_current._21 * y;
    matrix_current._41 = matrix_current._11 * x + dy + matrix_current._31 * z +
                         matrix_current._41;
    dy = matrix_current._22 * y;
    matrix_current._42 = matrix_current._12 * x + dy + matrix_current._32 * z +
                         matrix_current._42;
    dy = matrix_current._23 * y;
    matrix_current._43 = matrix_current._13 * x + dy + matrix_current._33 * z +
                         matrix_current._43;
}

// by MeshCommand.joint_offset_index
Vector joint_offsets[JOINT_OFFSETS] = {
#include "model/joint/joint_offsets.inc"
};

void node_joint_place(Unit *unit, ModelNode *node, float alpha)
{
    PassStates *states = node->states;
    PassStates *mesh_states =
        pass_states_find_or_add(&states, PASS_STATES_MESH);
    StateCommand *command = state_commands_take(2);
    Model *model = unit->model;
    MeshCommand *mesh_command = &model_mesh(model, node->mesh_index)->command;
    // @bug memory: if either allocation fails, the other stays reserved for the
    // rest of the frame
    if (!mesh_states || !command) {
        return;
    }
    Matrix saved;
    matrix_current_get(&saved);
    PartTreeEntry *entry = model_tree_entry_inline(model, node->mesh_index);
    PartTreeEntry *parent_entry = model_tree_entry_inline(model, entry->parent);
    // the parent part's offset, turned by the part above it
    Vector direction;
    direction_transform(
        &direction.x, model_mesh(unit->model, entry->parent)->offset,
        &unit->matrices[UNIT_OWN_MATRICES + parent_entry->parent]);
    matrix_load(&saved);
    matrix_product(&matrix_current,
                   &unit->matrices[UNIT_OWN_MATRICES + entry->parent],
                   &matrix_current);
    // @bug memory: a full matrix pool leaves null pointers in the draw commands
    Matrix *pooled = matrix_pool_add(&matrix_current);
    Matrix by_parent;
    matrix_current_get(&by_parent);
    command->kind = STATE_TRANSFORM;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DTS_WORLD1;
    command->second = (StateWord)pooled;
    command->next = mesh_states->before;
    mesh_states->before = command;
    command++;
    matrix_load(&saved);
    const float *position =
        &unit->matrices[UNIT_OWN_MATRICES + parent_entry->parent]._41;
    matrix_translate_zyx(position[2], position[1], position[0]);
    matrix_translate(&direction.x);
    matrix_multiply_rotation(
        matrix_current.m, matrix_current.m,
        unit->matrices[UNIT_OWN_MATRICES + parent_entry->parent].m);
    matrix_current_get(&saved);
    Matrix blended;
    matrix_blend(&blended, &by_parent, &saved, 0.5F);
    Vector middle;
    middle.x = (by_parent._41 + saved._41) * 0.5F;
    middle.y = (by_parent._42 + saved._42) * 0.5F;
    middle.z = (by_parent._43 + saved._43) * 0.5F;
    middle.w = 1.0F;
    Vector moved;
    joint_offset(&moved, &by_parent, &saved, mesh_command->scale,
                 mesh_command->joint_offset_index, &middle);
    matrix_copy_inline(&matrix_current, &blended);
    matrix_translate(&moved.x);
    command->kind = STATE_TRANSFORM;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DTS_WORLD2;
    command->second = (StateWord)matrix_pool_add(&matrix_current);
    command->next = mesh_states->before;
    mesh_states->before = command;
    matrix_load(&saved);
    float opacity = alpha;
    node->states = states;
    // @hack spelling: keep the kind and family checks in both branches
    if (scene_current == SCENE_TOMB_KASEK &&
        ((unit->kind == CHAR_KASEK && unit->family == UNIT_CHARACTER &&
          scene_clock >= KASEK_FIRST_STEP &&
          node->mesh_index == KASEK_FIRST_MESH) ||
         (unit->kind == CHAR_KASEK && unit->family == UNIT_CHARACTER &&
          scene_clock >= KASEK_SECOND_STEP &&
          node->mesh_index == KASEK_SECOND_MESH))) {
        // @hack redundant: the later opacity assignment overwrites this zero
        node->alpha = 0.0F;
        node->shown = 0;
    } else {
        // @hack redundant: the assignment after the test repeats this store
        node->alpha = opacity;
        if (scene_current == SCENE_MAKAI_21_SPRAYS &&
            unit->kind == CHAR_KOT_W && unit->family == UNIT_CHARACTER &&
            (node->mesh_index == KOT_W_FIRST_MESH ||
             node->mesh_index == KOT_W_SECOND_MESH)) {
            opacity = 0.0F;
            node->shown = 0;
        }
    }
    node->alpha = opacity;
    if (unit->kind == CHAR_HYU_L && unit->family == UNIT_CHARACTER) {
        node->scale = HYU_SCALE;
    }
    if (unit->kind == CHAR_HYU_R && unit->family == UNIT_CHARACTER) {
        node->scale = HYU_SCALE;
    }
}

// scale the joint offset by the distance from point to the midpoint of the two
// transformed offsets. the second transform uses the negated offset and becomes
// the current matrix
void joint_offset(Vector *to, const Matrix *first, const Matrix *second,
                  float scale, int joint, const Vector *point)
{
    Vector scaled;
    vector_copy3(&scaled, &joint_offsets[joint]);
    vector_scale(&scaled, &scaled, scale);
    Vector unplaced;
    vector_copy3(&unplaced, &scaled);
    Vector opposite;
    vector_scale(&opposite, &scaled, -1.0F);
    matrix_load(first);
    matrix_current_transform_point_in_place(&scaled.x);
    matrix_load(second);
    matrix_current_transform_point_in_place(&opposite.x);
    Vector middle;
    vector_add(&middle, &opposite, &scaled);
    middle.x *= 0.5F;
    middle.y *= 0.5F;
    middle.z *= 0.5F;
    Vector difference;
    // @hack redundant: a w that nothing reads
    difference.w = 1.0F;
    vector_subtract(&difference, point, &middle);
    float length = vector_length(&difference);
    vector_scale(to, &unplaced, length);
}

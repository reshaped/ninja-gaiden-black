#include <math.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/morph.h"
#include "model/node.h"
#include "object/command.h"
#include "object/feature.h"
#include "object/state.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "unit/unit.h"
#include "object/mesh_set/values.inc"

#define MESH_SETS 16
#define MESH_SET_SLOTS 32
#define PLACE_PART 2 // anchor for pulse and billboard nodes

struct MeshSlot {
    Matrix matrix; // world transform
    int has_node; // set after allocation
    ModelNode *node;
    char pad_48[8];
};

struct MeshSet {
    MeshSlot slots[MESH_SET_SLOTS];
    int used;
    ObjectState *state; // owner
    char pad_a08[8];
};

inline bool mesh_set_has_slot(MeshSet *set, unsigned int slot)
{
    return set && slot < MESH_SET_SLOTS;
}

// shared by the alpha and morph commands
struct MeshSlotFeature {
    int kind;
    unsigned int slot;
    float value;
    int steps;
};

struct MeshSlotPlaceFeature {
    int kind;
    unsigned int slot;
    int place; // MeshSlotPlace offset in section 1
    int pad_c;
};

struct MeshSlotPlace {
    float position[3];
    float degrees[3]; // about x, y and z
};

MeshSet *mesh_set_take(ObjectState *state);
MeshSet *mesh_set_find(ObjectState *state);
void mesh_set_release(ObjectState *state);

// return null for a missing set, invalid index or empty slot
static inline MeshSlot *mesh_set_slot(MeshSet *set, unsigned int slot)
{
    if (!mesh_set_has_slot(set, slot)) {
        return 0;
    }
    MeshSlot *found = &set->slots[slot];
    if (found->has_node != 1) {
        return 0;
    }
    return found;
}

// stretch pivot on the object's local z axis
float mesh_slot_stretch_pivot = MESH_SLOT_STRETCH_PIVOT_INITIAL;

// pulse period in steps and alpha limits
unsigned int mesh_slot_pulse_period = MESH_SLOT_PULSE_PERIOD_INITIAL;
float mesh_slot_pulse_low = MESH_SLOT_PULSE_LOW_INITIAL;
float mesh_slot_pulse_high = MESH_SLOT_PULSE_HIGH_INITIAL;

MeshSet mesh_sets[MESH_SETS] = {0};

void mesh_sets_reset(void)
{
    MeshSet *set = mesh_sets;
    for (unsigned int i = 0; i < MESH_SETS; i++, set++) {
        set->used = 0;
        set->state = 0;
        MeshSlot *slot = set->slots;
        for (unsigned int j = 0; j < MESH_SET_SLOTS; j++, slot++) {
            matrix_copy_inline(&slot->matrix, &matrix_base);
            slot->has_node = 0;
            slot->node = 0;
        }
    }
}

int *mesh_set_feature_take(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    Model *model = units[index].model;
    ModelFile *file = units[index].file;
    unsigned int count = feature[1];
    int *meshes;
    if (file->pack.count >= 2) {
        char *section = (char *)pack_entry(&file->pack, 1);
        if (section) {
            meshes = (int *)(section + feature[2]);
        } else {
            meshes = WORD_AS_POINTER(int *, feature[2]);
        }
    } else {
        meshes = WORD_AS_POINTER(int *, feature[2]);
    }
    MeshSet *set = mesh_set_take(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = set->slots;
    unsigned int i;
    // @bug memory: count is unchecked. the first excess slot clears the owner,
    // hiding this set from mesh_set_find. the second marks the next set's first
    // slot occupied with a null node, which the update and draw handlers
    // dereference
    for (i = 0; i < count; i++, slot++, meshes++) {
        // @bug memory: node_add returns null for a missing mesh or full pool.
        // the following stores assume it succeeded
        ModelNode *node = node_add(model->file, &model->nodes, *meshes);
        node->states = 0;
        node->matrix = &slot->matrix;
        node->alpha = 1.0F;
        matrix_copy_inline(&slot->matrix, &matrix_base);
        slot->has_node = 1;
        slot->node = node;
    }
    for (; i < MESH_SET_SLOTS; i++, slot++) {
        slot->has_node = 0;
    }
    return feature + FEATURE_WORDS;
}

int *mesh_set_feature_release(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    Model *model = units[index].model;
    MeshSet *set = mesh_set_find(state);
    if (set) {
        MeshSlot *slot = set->slots;
        for (unsigned int i = 0; i < MESH_SET_SLOTS; i++, slot++) {
            if (slot->node) {
                model_node_remove(model, slot->node);
                slot->node = 0;
            }
            slot->has_node = 0;
        }
        mesh_set_release(state);
    }
    return feature + FEATURE_WORDS;
}

int *mesh_set_feature_step(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int count = feature[1];
    MeshSet *set = mesh_set_find(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    // @bug memory: past MESH_SET_SLOTS, the loop reads has_node and node from
    // the next set's matrices
    for (unsigned int i = 0; i < count; i++) {
        MeshSlot *slot = &set->slots[i];
        if (slot->has_node) {
            ModelNode *node = slot->node;
            Model *model = set->state->unit->model;
            if (node->shown) {
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
                model_node_light_at_mesh(model, node);
            }
        }
    }
    return feature + FEATURE_WORDS;
}

int *mesh_set_feature_queue(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int count = feature[1];
    MeshSet *set = mesh_set_find(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    // @bug memory: count can exceed MESH_SET_SLOTS here too
    for (unsigned int i = 0; i < count; i++) {
        MeshSlot *slot = &set->slots[i];
        if (slot->has_node) {
            ModelNode *node = slot->node;
            Model *model = set->state->unit->model;
            if (node->shown) {
                texture_animations_queue(&node->states, node->animations);
                node->states = node_morphs_queue(node, node->states);
                node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            }
        }
    }
    return feature + FEATURE_WORDS;
}

MeshSet *mesh_set_take(ObjectState *state)
{
    MeshSet *set = mesh_sets;
    for (unsigned int i = 0; i < MESH_SETS; i++, set++) {
        if (!set->used) {
            set->used = 1;
            set->state = state;
            return set;
        }
    }
    return 0;
}

MeshSet *mesh_set_find(ObjectState *state)
{
    MeshSet *set = mesh_sets;
    for (unsigned int i = 0; i < MESH_SETS; i++, set++) {
        if (set->used && set->state == state) {
            return set;
        }
    }
    return 0;
}

void mesh_set_release(ObjectState *state)
{
    MeshSet *set = mesh_sets;
    for (unsigned int i = 0; i < MESH_SETS; i++, set++) {
        if (set->used && set->state == state) {
            set->used = 0;
            return;
        }
    }
}

int *mesh_slot_feature_place(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    MeshSlotPlaceFeature *place_feature = (MeshSlotPlaceFeature *)feature;
    unsigned int slot_index = place_feature->slot;
    ModelFile *file = units[index].file;
    MeshSlotPlace *place =
        (MeshSlotPlace *)model_file_section_1_at(file, place_feature->place);
    MeshSet *set = mesh_set_find(state);
    MeshSlot *slot = mesh_set_slot(set, slot_index);
    if (!slot) {
        return feature + FEATURE_WORDS;
    }
    Matrix *matrix = slot->node->matrix;
    matrix_copy_inline(matrix, &matrix_current);
    float z = place->position[2];
    float y = place->position[1];
    float x = place->position[0];
    float *m = matrix->m;
    m[12] = m[0] * x + m[4] * y + m[8] * z + m[12];
    m++;
    m[12] = m[0] * x + m[4] * y + m[8] * z + m[12];
    m++;
    m[12] = m[0] * x + m[4] * y + m[8] * z + m[12];
    matrix_rotate_z_angle_in_inline(
        matrix, angle_from_degrees_by_reciprocal(place->degrees[2]));
    matrix_rotate_y_angle_in(
        matrix, angle_from_degrees_by_reciprocal(place->degrees[1]));
    matrix_rotate_x_angle_in(
        matrix, angle_from_degrees_by_reciprocal(place->degrees[0]));
    return feature + FEATURE_WORDS;
}

int *mesh_slot_feature_place_on_base(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    MeshSlotPlaceFeature *place_feature = (MeshSlotPlaceFeature *)feature;
    unsigned int slot_index = place_feature->slot;
    ModelFile *file = units[index].file;
    MeshSlotPlace *place =
        (MeshSlotPlace *)model_file_section_1_at(file, place_feature->place);
    MeshSet *set = mesh_set_find(state);
    MeshSlot *slot = mesh_set_slot(set, slot_index);
    if (!slot) {
        return feature + FEATURE_WORDS;
    }
    Matrix *matrix = slot->node->matrix;
    matrix_copy_inline(matrix, &matrix_base);
    float z = place->position[2];
    float y = place->position[1];
    float x = place->position[0];
    float *m = matrix->m;
    m[12] = m[0] * x + m[4] * y + m[8] * z + m[12];
    m++;
    m[12] = m[0] * x + m[4] * y + m[8] * z + m[12];
    m++;
    m[12] = m[0] * x + m[4] * y + m[8] * z + m[12];
    matrix_rotate_z_angle_in_inline(
        matrix, angle_from_degrees_by_reciprocal(place->degrees[2]));
    matrix_rotate_y_angle_in(
        matrix, angle_from_degrees_by_reciprocal(place->degrees[1]));
    matrix_rotate_x_angle_in(
        matrix, angle_from_degrees_by_reciprocal(place->degrees[0]));
    return feature + FEATURE_WORDS;
}

int *mesh_slot_feature_alpha(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    MeshSlotFeature *alpha_feature = (MeshSlotFeature *)feature;
    unsigned int slot_index = alpha_feature->slot;
    float value = alpha_feature->value;
    MeshSet *set = mesh_set_find(state);
    if (!mesh_set_has_slot(set, slot_index)) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node == 1) {
        slot->node->alpha = value;
    }
    return feature + FEATURE_WORDS;
}

// both fade commands rotate by zero and scale by one about the mesh centre. the
// node retains the object's transform
//
// @hack spelling: inline the translation by -centre, reading z by reference and
// using constant ternaries for two terms
int *mesh_slot_feature_fade_in(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int slot_index = feature[1];
    unsigned int steps = feature[2];
    MeshSet *set = mesh_set_find(state);
    if (!mesh_set_has_slot(set, slot_index)) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node != 1) {
        return feature + FEATURE_WORDS;
    }
    ModelNode *node = slot->node;
    Matrix *matrix = node->matrix;
    __declspec(align(16)) Matrix kept;
    matrix_copy_inline(&kept, &matrix_current);
    Vector centre;
    vector_copy3(&centre, &node->mesh->sphere);
    matrix_translate_xyz_inline(centre.x, centre.y, centre.z);
    matrix_rotate_z_radians(0.0F);
    float scale = 1.0F;
    matrix_scale_xy_in(&matrix_current, scale, scale);
    const float &z = centre.z;
    matrix_current.m[12] =
        (matrix_current.m[8] * (float)(true ? (0.0F - z) : 0.0) +
         matrix_current.m[0] * (0.0F - centre.x)) +
        matrix_current.m[4] * (float)(true ? (0.0F - centre.y) : 0.0) +
        matrix_current.m[12];
    matrix_current.m[13] = (matrix_current.m[9] * (0.0F - z) +
                            matrix_current.m[1] * (0.0F - centre.x)) +
                           matrix_current.m[5] * (0.0F - centre.y) +
                           matrix_current.m[13];
    matrix_current.m[14] = (matrix_current.m[10] * (0.0F - z) +
                            matrix_current.m[2] * (0.0F - centre.x)) +
                           matrix_current.m[6] * (0.0F - centre.y) +
                           matrix_current.m[14];
    matrix_copy_inline(matrix, &matrix_current);
    matrix_copy_inline(&matrix_current, &kept);
    float share = (float)state->move_steps / (float)steps;
    node->alpha = share * share;
    return feature + FEATURE_WORDS;
}

int *mesh_slot_feature_fade_out(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int slot_index = feature[1];
    unsigned int steps = feature[2];
    MeshSet *set = mesh_set_find(state);
    if (!mesh_set_has_slot(set, slot_index)) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node != 1) {
        return feature + FEATURE_WORDS;
    }
    ModelNode *node = slot->node;
    Matrix *matrix = node->matrix;
    __declspec(align(16)) Matrix kept;
    matrix_copy_inline(&kept, &matrix_current);
    Vector centre;
    vector_copy3(&centre, &node->mesh->sphere);
    matrix_translate_xyz_inline(centre.x, centre.y, centre.z);
    matrix_rotate_z_radians(0.0F);
    float scale = 1.0F;
    matrix_scale_xy_in(&matrix_current, scale, scale);
    const float &z = centre.z;
    matrix_current.m[12] =
        (matrix_current.m[8] * (float)(true ? (0.0F - z) : 0.0) +
         matrix_current.m[0] * (0.0F - centre.x)) +
        matrix_current.m[4] * (float)(true ? (0.0F - centre.y) : 0.0) +
        matrix_current.m[12];
    matrix_current.m[13] = (matrix_current.m[9] * (0.0F - z) +
                            matrix_current.m[1] * (0.0F - centre.x)) +
                           matrix_current.m[5] * (0.0F - centre.y) +
                           matrix_current.m[13];
    matrix_current.m[14] = (matrix_current.m[10] * (0.0F - z) +
                            matrix_current.m[2] * (0.0F - centre.x)) +
                           matrix_current.m[6] * (0.0F - centre.y) +
                           matrix_current.m[14];
    matrix_copy_inline(matrix, &matrix_current);
    matrix_copy_inline(&matrix_current, &kept);
    // @bug arithmetic: after the fade, the unsigned step count wraps and
    // restores full opacity
    float share = (float)(steps - state->move_steps) / (float)steps;
    node->alpha = share * share;
    return feature + FEATURE_WORDS;
}

int *mesh_slot_feature_morph_aim(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    MeshSlotFeature *aim = (MeshSlotFeature *)feature;
    float value = aim->value;
    int steps = aim->steps;
    unsigned int slot_index = aim->slot;
    MeshSet *set = mesh_set_find(state);
    if (!mesh_set_has_slot(set, slot_index)) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node == 1) {
        node_morph_select(slot->node, 0, 0, value, steps);
    }
    return feature + FEATURE_WORDS;
}

int *mesh_slot_feature_morphs_fade(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int slot_index = feature[1];
    MeshSet *set = mesh_set_find(state);
    if (!mesh_set_has_slot(set, slot_index)) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node == 1) {
        node_morphs_fade(slot->node);
    }
    return feature + FEATURE_WORDS;
}

#define ENVELOPE_RISE_STEPS 10
#define ENVELOPE_FALL_START 20

int *mesh_slot_feature_alpha_envelope(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int slot_index = feature[1];
    unsigned int fall = feature[2] - ENVELOPE_FALL_START;
    unsigned int end = feature[2];
    MeshSet *set = mesh_set_find(state);
    if (!set || slot_index >= MESH_SET_SLOTS) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node == 1) {
        ModelNode *node = slot->node;
        unsigned int step = state->move_steps;
        if (step < ENVELOPE_RISE_STEPS) {
            float left = (float)(ENVELOPE_RISE_STEPS - step) *
                         (1.0F / ENVELOPE_RISE_STEPS);
            node->alpha = 1.0F - left * left;
        } else if (step <= ENVELOPE_FALL_START) {
            node->alpha = 1.0F;
        } else if (step < end) {
            node->alpha = (cos((float)(step - ENVELOPE_FALL_START) /
                               (float)fall * HALF_TURN_RADIANS) +
                           1.0F) *
                          0.5F;
        } else {
            node->alpha = 0.0F;
        }
    }
    return feature + FEATURE_WORDS;
}

int *mesh_slot_feature_alpha_rise(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int slot_index = feature[1];
    float alpha = FIXED_FLOAT(feature[2]);
    unsigned int steps = feature[3];
    MeshSet *set = mesh_set_find(state);
    if (!set || slot_index >= MESH_SET_SLOTS) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node == 1) {
        ModelNode *node = slot->node;
        if (state->move_steps < steps) {
            node->alpha = (float)state->move_steps * alpha / (float)steps;
        } else {
            node->alpha = alpha;
        }
    }
    return feature + FEATURE_WORDS;
}

// @hack spelling: both z translations expand the matrix products with different
// groupings of the zero terms
int *mesh_slot_feature_stretch(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    float stretch = FIXED_FLOAT(feature[2]);
    unsigned int slot_index = feature[1];
    unsigned int steps = feature[3];
    MeshSet *set = mesh_set_find(state);
    if (set && slot_index < MESH_SET_SLOTS) {
        MeshSlot *slot = &set->slots[slot_index];
        if (slot->has_node == 1) {
            Matrix *matrix = slot->node->matrix;
            matrix_copy_inline(matrix, &matrix_current);
            {
                float *m = matrix->m;
                m[12] = (m[0] * 0.0F +
                         (m[4] * 0.0F + m[8] * mesh_slot_stretch_pivot)) +
                        m[12];
                m++;
                m[12] = (m[0] * 0.0F +
                         (m[4] * 0.0F + m[8] * mesh_slot_stretch_pivot)) +
                        m[12];
                m++;
                m[12] = (m[0] * 0.0F +
                         (m[4] * 0.0F + m[8] * mesh_slot_stretch_pivot)) +
                        m[12];
            }
            if (state->move_steps < steps) {
                float reached =
                    (float)state->move_steps * stretch / (float)steps;
                matrix->m[8] *= reached;
                matrix->m[9] *= reached;
                matrix->m[10] *= reached;
            } else {
                matrix->m[8] *= stretch;
                matrix->m[9] *= stretch;
                matrix->m[10] *= stretch;
            }
            float s, c;
            sin_cos_single(HALF_TURN_RADIANS, &s, &c);
            float x = matrix->m[8];
            float y = matrix->m[9];
            float z = matrix->m[10];
            matrix->m[8] = matrix->m[0] * s + x * c;
            matrix->m[9] = matrix->m[1] * s + y * c;
            matrix->m[10] = matrix->m[2] * s + z * c;
            float negative = -s;
            x = negative * x;
            y = negative * y;
            z = negative * z;
            matrix->m[0] = x + matrix->m[0] * c;
            matrix->m[1] = y + matrix->m[1] * c;
            matrix->m[2] = z + matrix->m[2] * c;
            float *m = matrix->m;
            m[12] = (m[8] * mesh_slot_stretch_pivot + m[0] * 0.0F) +
                    m[4] * 0.0F + m[12];
            m++;
            m[12] = (m[8] * mesh_slot_stretch_pivot + m[4] * 0.0F) +
                    m[0] * 0.0F + m[12];
            m++;
            m[12] = (m[8] * mesh_slot_stretch_pivot + m[4] * 0.0F) +
                    m[0] * 0.0F + m[12];
        }
    }
    return feature + FEATURE_WORDS;
}

// below this squared horizontal distance the camera counts as directly above or
// below the node. use world axes in that case
#define FACE_CAMERA_LEAST_SQUARED 1e-8

int *mesh_slot_feature_face_camera(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    unsigned int slot_index = feature[1];
    MeshSet *set = mesh_set_find(state);
    if (!set) {
        return feature + FEATURE_WORDS;
    }
    if (slot_index >= MESH_SET_SLOTS) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node != 1) {
        return feature + FEATURE_WORDS;
    }
    Vector position;
    Vector toward;
    Vector x;
    Vector z;
    Matrix *top = --matrix_top;
    matrix_copy_inline(top, &matrix_current);
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_transform_point(
        &matrix_current, &position.x,
        &unit->matrices[UNIT_OWN_MATRICES + PLACE_PART].m[12]);
    matrix_pop(1);
    toward.x = camera.position.x - position.x;
    toward.z = camera.position.z - position.z;
    toward.y = 0.0F;
    if (vector_dot_inline(&toward, &toward) > FACE_CAMERA_LEAST_SQUARED) {
        vector_normalize(&z, &toward);
        vector_cross_inline(&x, &axis_y, &z);
        vector_normalize(&x, &x);
    } else {
        vector_copy3(&x, &axis_x);
        vector_copy3(&z, &axis_z);
    }
    Matrix *matrix = slot->node->matrix;
    matrix->m[0] = x.x;
    matrix->m[1] = x.y;
    matrix->m[2] = x.z;
    matrix->m[4] = axis_y.x;
    matrix->m[5] = axis_y.y;
    matrix->m[6] = axis_y.z;
    matrix->m[8] = z.x;
    matrix->m[9] = z.y;
    matrix->m[10] = z.z;
    matrix->m[12] = position.x;
    matrix->m[13] = position.y;
    matrix->m[14] = position.z;
    ModelNode *part = unit->part_nodes[0];
    if (part) {
        slot->node->alpha = part->fade_level;
    }
    return feature + FEATURE_WORDS;
}

int *mesh_slot_feature_pulse(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    unsigned int slot_index = feature[1];
    MeshSet *set = mesh_set_find(state);
    if (!set || slot_index >= MESH_SET_SLOTS) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node == 1) {
        slot->node->alpha = (sin((float)state->move_steps /
                                 (float)mesh_slot_pulse_period * TURN_RADIANS) +
                             1.0F) *
                                (mesh_slot_pulse_high - mesh_slot_pulse_low) *
                                0.5F +
                            mesh_slot_pulse_low;
        ModelNode *part = unit->part_nodes[0];
        if (part) {
            slot->node->alpha *= part->fade_level;
        }
        Matrix *matrix = slot->node->matrix;
        matrix_copy_inline(matrix, &matrix_base);
        matrix_translate_xyz_in(unit->position[0], unit->position[1],
                                unit->position[2], matrix);
        matrix_multiply_rotation(matrix->m, matrix->m, unit->matrices[0].m);
        matrix_product(matrix, &unit->matrices[UNIT_OWN_MATRICES + PLACE_PART],
                       matrix);
    }
    return feature + FEATURE_WORDS;
}

int *mesh_slot_feature_alpha_fall(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int slot_index = feature[1];
    MeshSet *set = mesh_set_find(state);
    if (!set || slot_index >= MESH_SET_SLOTS) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node == 1) {
        float ends[2] = {FIXED_FLOAT((unsigned int)feature[2]), 0.0F};
        float share = level_clamp((float)state->move_steps /
                                  (float)(unsigned int)feature[3]);
        slot->node->alpha = lerp(ends[0], ends[1], share);
    }
    return feature + FEATURE_WORDS;
}

#define DECAY_KEPT 0.75F

int *mesh_slot_feature_alpha_decay(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    unsigned int slot_index = feature[1];
    MeshSet *set = mesh_set_find(state);
    if (!set || slot_index >= MESH_SET_SLOTS) {
        return feature + FEATURE_WORDS;
    }
    MeshSlot *slot = &set->slots[slot_index];
    if (slot->has_node == 1) {
        if (state->move_steps == 0) {
            slot->node->alpha = FIXED_FLOAT((unsigned int)feature[2]);
        }
        slot->node->alpha *= DECAY_KEPT;
    }
    return feature + FEATURE_WORDS;
}

// all objects share the same dial wheel, growing mesh and four flipbooks

#include <stdlib.h>
#include <string.h>
#include "camera/view.h"
#include "file/loaded.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/request.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "object/feature.h"
#include "object/state.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "stage/dock.h"
#include "stage/set/hori.h"
#include "unit/unit.h"
#include "object/mesh_features/values.inc"

#define DIAL_WHEEL_DIALS HORI_DIAL_DIGITS

#define FLIPBOOKS 4

// animate meshes first through last of LOADED_MODEL in place
struct Flipbook {
    float position[4]; // in the world
    int first;
    unsigned int last;
    unsigned int mesh; // current mesh. values above last mark completion
    unsigned int steps; // elapsed steps
    float alpha;
    float scale;
    char pad_28[8];
};

// growth transform for the draw pass
struct MeshGrowth {
    float scale;
    float alpha;
};

// dial positions relative to part 0
Vector dial_wheel_offsets[DIAL_WHEEL_DIALS] = {
#include "object/mesh_features/dial_wheel_offsets.inc"
};

// flipbook scale limits
float flipbook_scale_range[2] = {
#include "object/mesh_features/flipbook_scale_range.inc"
};

float flipbook_alpha_scale = FLIPBOOK_ALPHA_SCALE_INITIAL;

Flipbook flipbooks[FLIPBOOKS];

MeshGrowth mesh_growth;

ModelNode *dial_wheel_nodes[DIAL_WHEEL_DIALS];

// frames remaining before the dials clear
unsigned int dial_wheel_digits_frames;

int *dial_wheel_feature_step(int index, int *feature)
{
    // @hack redundant: both branches of the pause test return the same value
    if (world_paused) {
        return feature + FEATURE_WORDS;
    }
    return feature + FEATURE_WORDS;
}

// the first frame after the puzzle consumes one tick immediately
#define DIAL_WHEEL_DIGITS_FRAMES 10
#define DIAL_WHEEL_ANSWER_MOVE 1
#define DIAL_DIGITS 10

int *dial_wheel_feature_queue(int index, int *feature)
{
    Unit *unit = &units[index];
    int result = puzzle_results[PUZZLE_HORI_DIAL];
    Model *model = unit->model;
    ModelNode **node = dial_wheel_nodes;
    if (result == PUZZLE_RUNNING) {
        dial_wheel_digits_frames = DIAL_WHEEL_DIGITS_FRAMES;
        return feature + FEATURE_WORDS;
    }
    if (dial_wheel_digits_frames > 0) {
        dial_wheel_digits_frames--;
    }
    // @hack spelling: cache the first dial's lighting before the loop when
    // unpaused
    NodeLighting *lighting;
    if (!world_paused) {
        lighting = &dial_wheel_nodes[0]->lighting;
    }
    __declspec(align(16)) Matrix kept;
    matrix_current_get(&kept);
    matrix_stack_push();
    unsigned char shown[DIAL_WHEEL_DIALS];
    if (result == PUZZLE_SOLVED || unit->move == DIAL_WHEEL_ANSWER_MOVE) {
        unsigned int i = 0;
        while (i < DIAL_WHEEL_DIALS) {
            shown[i] = hori_dial_answer[i];
            i++;
        }
    } else if (dial_wheel_digits_frames > 0) {
        memcpy(shown, hori_dial_digits, sizeof(shown));
    } else {
        memset(shown, 0, sizeof(shown));
    }
    for (unsigned int i = 0; i < DIAL_WHEEL_DIALS; i++, node++) {
        matrix_load(&kept);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        matrix_translate_inline(&dial_wheel_offsets[i].x);
        matrix_rotate_x((DIAL_DIGITS - shown[i]) * (ANGLE_TURN / DIAL_DIGITS));
        (*node)->matrix = matrix_pool_add(&matrix_current);
        if (!world_paused) {
            if (i == 0) {
                model_node_light_at_mesh(model, *node);
            } else {
                (*node)->lighting = *lighting;
            }
        }
        node_mesh_queue(model, *node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    return feature + FEATURE_WORDS;
}

#define DIAL_WHEEL_MESH 1

int *dial_wheel_feature_take(int index, int *feature)
{
    Model *model = units[index].model;
    ModelNode **node = dial_wheel_nodes;
    for (unsigned int i = 0; i < DIAL_WHEEL_DIALS; i++, node++) {
        // @bug memory: a missing mesh or full node pool causes a null write
        *node = model_node_add(model, DIAL_WHEEL_MESH);
        (*node)->states = 0;
        (*node)->alpha = 1.0F;
    }
    return feature + FEATURE_WORDS;
}

int *dial_wheel_feature_release(int index, int *feature)
{
    Model *model = units[index].model;
    ModelNode **node = dial_wheel_nodes;
    for (unsigned int i = 0; i < DIAL_WHEEL_DIALS; i++, node++) {
        model_node_remove(model, *node);
    }
    return feature + FEATURE_WORDS;
}

#define MESH_GROWTH_STEPS 90
#define MESH_GROWTH_SCALE 10.0F
#define MESH_GROWTH_ALPHA 0.5F

int *mesh_growth_feature_step(int index, int *feature)
{
    float share =
        level_clamp((float)object_states[units[index].record].move_steps *
                    (1.0F / MESH_GROWTH_STEPS));
    mesh_growth.scale = share * MESH_GROWTH_SCALE;
    mesh_growth.alpha = MESH_GROWTH_ALPHA;
    return feature + FEATURE_WORDS;
}

#define MESH_GROWTH_MESH 0x35
#define MESH_GROWTH_AHEAD 0.3F // offset along local z

int *mesh_growth_feature_queue(int index, int *feature)
{
    Unit *unit = &units[index];
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    matrix_push_base();
    Vector toward;
    float &y = toward.y;
    toward.x = camera.position.x - unit->positions[0].x;
    y = camera.position.y - unit->positions[0].y;
    toward.z = camera.position.z - unit->positions[0].z;
    vector_set_length(&toward, &toward, 1.0F);
    matrix_translate_xyz(toward.x, toward.y, toward.z);
    matrix_translate_xyz(unit->positions[0].x, unit->positions[0].y,
                         unit->positions[0].z);
    matrix_product(&matrix_current, &unit->matrices[0], &matrix_current);
    matrix_rotate_y(ANGLE_HALF_TURN);
    matrix_translate_xyz(0.0F, 0.0F, MESH_GROWTH_AHEAD);
    matrix_scale(mesh_growth.scale, mesh_growth.scale, mesh_growth.scale);
    mesh_queue(model, 0, MESH_GROWTH_MESH, &matrix_current, mesh_growth.alpha,
               DRAW_GROUP_FRAME);
    matrix_pop(1);
    return feature + FEATURE_WORDS;
}

#define FLIPBOOK_PUFFS 100
#define FLIPBOOK_PUFF_SPREAD 2.0F
#define FLIPBOOK_SPREAD 1.2F
#define FLIPBOOK_FIRST_MESH 0x4d
#define FLIPBOOK_LAST_MESH 0x60
#define FLIPBOOK_MESH_STEPS 2

int *flipbooks_feature_step(int index, int *feature)
{
    Unit *unit = &units[index];
    if (object_states[units[index].record].move_steps == feature[1]) {
        matrix_stack_push();
        matrix_load_at(unit->matrices, unit->position);
        Vector point;
        for (int i = 0; i < FLIPBOOK_PUFFS; i++) {
            float x = RANDOM_FRACTION();
            float y = RANDOM_FRACTION();
            point.x = (x - 0.5F) * FLIPBOOK_PUFF_SPREAD;
            point.y = (y - 0.5F) * FLIPBOOK_PUFF_SPREAD;
            point.z = 0.0F;
            point_transform_inline(&point.x, &point.x, &matrix_current);
            dock_puff_start(&point.x);
        }
        Flipbook *flipbook = flipbooks;
        for (int i = 0; i < FLIPBOOKS; i++, flipbook++) {
            float *position = flipbook->position;
            float x = RANDOM_FRACTION();
            float y = RANDOM_FRACTION();
            position[0] = (x - 0.5F) * FLIPBOOK_SPREAD;
            position[1] = (y - 0.5F) * FLIPBOOK_SPREAD;
            position[2] = 0.0F;
            point_transform_inline(position, position, &matrix_current);
            flipbook->first = FLIPBOOK_FIRST_MESH;
            flipbook->last = FLIPBOOK_LAST_MESH;
            flipbook->mesh = FLIPBOOK_FIRST_MESH;
            flipbook->scale =
                (flipbook_scale_range[1] - flipbook_scale_range[0]) *
                    RANDOM_FRACTION() +
                flipbook_scale_range[0];
            flipbook->steps = 0;
        }
        matrix_stack_pop();
    }
    for (int i = 0; i < FLIPBOOKS; i++) {
        Flipbook *flipbook = &flipbooks[i];
        if (flipbook->mesh <= flipbook->last) {
            flipbook->steps++;
            if (flipbook->steps % FLIPBOOK_MESH_STEPS == 0) {
                flipbook->mesh++;
            }
            unsigned int life =
                (flipbook->last - flipbook->first) * FLIPBOOK_MESH_STEPS +
                FLIPBOOK_MESH_STEPS;
            flipbook->alpha = (float)(life - flipbook->steps) / (float)life;
        }
    }
    return feature + FEATURE_WORDS;
}

int *flipbooks_feature_queue(int index, int *feature)
{
    matrix_stack_push();
    Flipbook *flipbook = flipbooks;
    for (int i = 0; i < FLIPBOOKS; i++, flipbook++) {
        if (flipbook->mesh <= flipbook->last) {
            // @hack redundant: matrix_load_at overwrites this load
            matrix_load_base();
            matrix_load_at(&camera_matrices.rotation, flipbook->position);
            matrix_scale(flipbook->scale, flipbook->scale, flipbook->scale);
            mesh_queue((Model *)loaded_files[LOADED_MODEL].data, 0,
                       flipbook->mesh, &matrix_current,
                       flipbook->alpha * flipbook_alpha_scale,
                       DRAW_GROUP_FRAME);
        }
    }
    matrix_stack_pop();
    return feature + FEATURE_WORDS;
}

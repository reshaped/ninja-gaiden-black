// STG_RM_TLA03's nodes and glow in WP01_SCENE

#include "camera/view.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "stage/set/tailon_a.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define LATE_NODES 11
#define EARLY_NODES 7
#define GLOWS 3

// a node that stands at a unit: an early one at the SOBJ_TLA_WP01, and a late
// one at the player
struct PlacedNode {
    short mesh;
    char pad_2[2];
    ModelNode *node;
    float alpha;
    // how far toward the camera an early node stands, on the level
    float toward_camera;
};

// a node that faces the camera, drawn while scale and alpha are both above 0
struct FacingGlowNode {
    Vector position; // in the world
    Vector turn; // in radians, on top of the camera's own. it stays 0
    float scale;
    float alpha;
    float toward_camera; // how far from position it is drawn
    ModelNode *node;
};

PlacedNode rm_tailon_a_03_late_nodes[LATE_NODES] = {
#include "stage/set/rm_tailon_a_03/rm_tailon_a_03_late_nodes.inc"
};

PlacedNode rm_tailon_a_03_early_nodes[EARLY_NODES] = {
#include "stage/set/rm_tailon_a_03/rm_tailon_a_03_early_nodes.inc"
};

// only the first is ever drawn
FacingGlowNode rm_tailon_a_03_glows[GLOWS];

int rm_tailon_a_03_start(Stage *stage)
{
    // @bug memory: if model_node_add fails, the draw writes through a null
    // early or late node. model_node_remove reads through it at the end
    for (unsigned int i = 0; i < LATE_NODES; i++) {
        rm_tailon_a_03_late_nodes[i].node =
            model_node_add(stage->model, rm_tailon_a_03_late_nodes[i].mesh);
        rm_tailon_a_03_late_nodes[i].alpha = 1.0F;
        rm_tailon_a_03_late_nodes[i].toward_camera = 0.0F;
    }
    for (unsigned int i = 0; i < EARLY_NODES; i++) {
        rm_tailon_a_03_early_nodes[i].node =
            model_node_add(stage->model, rm_tailon_a_03_early_nodes[i].mesh);
        rm_tailon_a_03_early_nodes[i].alpha = 1.0F;
        rm_tailon_a_03_early_nodes[i].toward_camera = 0.0F;
    }
    for (unsigned int i = 0; i < GLOWS; i++) {
        Vector *position = &rm_tailon_a_03_glows[i].position;
        unsigned short mesh;
        switch (i) {
        case 0:
            mesh = 8;
            break;
        case 1:
            mesh = 3;
            break;
        default:
            mesh = 2;
            break;
        }
        rm_tailon_a_03_glows[i].node = model_node_add(stage->model, mesh);
        vector_set(position, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&rm_tailon_a_03_glows[i].turn, 0.0F, 0.0F, 0.0F, 0.0F);
        rm_tailon_a_03_glows[i].scale = 0.0F;
        rm_tailon_a_03_glows[i].alpha = 0.0F;
        rm_tailon_a_03_glows[i].toward_camera = 0.0F;
    }
    return 0;
}

int rm_tailon_a_03_end(Stage *stage)
{
    for (unsigned int i = 0; i < LATE_NODES; i++) {
        model_node_remove(stage->model, rm_tailon_a_03_late_nodes[i].node);
        rm_tailon_a_03_late_nodes[i].node = 0;
    }
    for (unsigned int i = 0; i < EARLY_NODES; i++) {
        model_node_remove(stage->model, rm_tailon_a_03_early_nodes[i].node);
        rm_tailon_a_03_early_nodes[i].node = 0;
    }
    for (unsigned int i = 0; i < GLOWS; i++) {
        if (rm_tailon_a_03_glows[i].node) {
            model_node_remove(stage->model, rm_tailon_a_03_glows[i].node);
            rm_tailon_a_03_glows[i].node = 0;
        }
    }
    return 0;
}

// the glow and early nodes 2 to 6 start fading in at this scene step
#define FIRST_FADE_CLOCK 300
// early nodes 0 and 1 start here
#define SECOND_FADE_CLOCK 360
// the steps a fade takes
#define EARLY_FADE_STEPS 180.0F
#define GLOW_FADE_STEPS 240.0F
#define GLOW_END_CLOCK 600
// how far beyond the SOBJ_TLA_WP01 early nodes 0 and 1 stand
#define EARLY_AWAY_FROM_CAMERA 4.0F
#define GLOW_HEIGHT 3.4F // in the SOBJ_TLA_WP01's space
#define GLOW_TOWARD_CAMERA 5.0F
#define GLOW_SCALE 2.0F
#define GLOW_FLICKER 0.25F // the share of its alpha that is random

int rm_tailon_a_03_step(Stage *stage)
{
    if (scene_current != WP01_SCENE) {
        return 1;
    }
    float clock = (float)scene_clock;
    // early node alpha is unclamped. it can fall below 0 before the fade and
    // exceed 1 afterward
    rm_tailon_a_03_early_nodes[0].alpha = rm_tailon_a_03_early_nodes[1].alpha =
        FLOAT_QUOTIENT((clock - SECOND_FADE_CLOCK), EARLY_FADE_STEPS);
    rm_tailon_a_03_early_nodes[2].alpha = rm_tailon_a_03_early_nodes[3].alpha =
        rm_tailon_a_03_early_nodes[4].alpha =
            rm_tailon_a_03_early_nodes[5].alpha =
                rm_tailon_a_03_early_nodes[6].alpha = FLOAT_QUOTIENT(
                    (clock - FIRST_FADE_CLOCK), EARLY_FADE_STEPS);
    rm_tailon_a_03_early_nodes[0].toward_camera =
        rm_tailon_a_03_early_nodes[1].toward_camera = -EARLY_AWAY_FROM_CAMERA;
    int i;
    for (i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_OBJECT && units[i].kind == SOBJ_TLA_WP01) {
            break;
        }
    }
    if (i < UNITS) {
        matrix_stack_push();
        matrix_load_at(&units[i].matrices[0], units[i].position);
        Vector point = {0.0F, GLOW_HEIGHT, 0.0F, 0.0F};
        matrix_current_transform_point_in_place(&point.x);
        vector_copy3(&rm_tailon_a_03_glows[0].position, &point);
        matrix_stack_pop();
    }
    if (scene_clock <= GLOW_END_CLOCK) {
        rm_tailon_a_03_glows[0].toward_camera = GLOW_TOWARD_CAMERA;
        rm_tailon_a_03_glows[0].scale = GLOW_SCALE;
        rm_tailon_a_03_glows[0].alpha =
            FLOAT_QUOTIENT((clock - FIRST_FADE_CLOCK), GLOW_FADE_STEPS);
        level_clamp_in_place(&rm_tailon_a_03_glows[0].alpha);
        if (!world_paused) {
            // @hack spelling: extra parentheses around the first product
            rm_tailon_a_03_glows[0].alpha =
                (rm_tailon_a_03_glows[0].alpha * random_fraction()) *
                    GLOW_FLICKER +
                rm_tailon_a_03_glows[0].alpha * (1.0F - GLOW_FLICKER);
        }
    } else {
        rm_tailon_a_03_glows[0].alpha = 0.0F;
    }
    return 0;
}

// @hack spelling: arguments in x, z, y order, where matrix_translate_xyz_in
// would take x, y, z
static inline void matrix_translate_xzy(float x, float z, float y)
{
    matrix_translate_xyz_in(x, y, z, &matrix_current);
}
static inline void matrix_translate_xzy_by(const Vector *offset)
{
    // @hack redundant: z held in a local nothing reads
    float z = offset->z;
    (void)z;
    matrix_translate_xzy(offset->x, offset->z, offset->y);
}

// last scene step with early nodes. late nodes start on the following step
#define LAST_EARLY_CLOCK 840
#define LATE_TURN (3 * ANGLE_QUARTER_TURN) // about y
// late mesh with extra scaling
#define SCALED_MESH 0x10
#define SCALED_MESH_SCALE 1.8F

int rm_tailon_a_03_draw(Stage *stage)
{
    if (scene_current != WP01_SCENE) {
        return 1;
    }
    if (scene_clock > LAST_EARLY_CLOCK) {
        matrix_stack_push();
        for (unsigned int i = 0; i < LATE_NODES; i++) {
            ModelNode *node = rm_tailon_a_03_late_nodes[i].node;
            matrix_load_base();
            matrix_translate_xzy_by(&units[0].positions[0]);
            matrix_rotate_y(LATE_TURN);
            if (rm_tailon_a_03_late_nodes[i].mesh == SCALED_MESH) {
                matrix_scale(SCALED_MESH_SCALE, SCALED_MESH_SCALE,
                             SCALED_MESH_SCALE);
            }
            __declspec(align(16)) Matrix placed;
            matrix_current_get(&placed);
            // @bug memory: a full matrix_pool leaves a null matrix here and
            // below. model_node_light and node_mesh_queue read through it
            node->matrix = matrix_pool_add(&placed);
            node->alpha = rm_tailon_a_03_late_nodes[i].alpha;
            if (!world_paused) {
                model_node_light(stage->model, node);
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
            }
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        }
        matrix_stack_pop();
        return 0;
    }
    int i;
    for (i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_OBJECT && units[i].kind == SOBJ_TLA_WP01) {
            break;
        }
    }
    if (i < UNITS) {
        // @hack spelling: x is read through units[i] before unit_position is
        // declared. unit_position could serve all three coordinates
        Vector to_camera;
        to_camera.x = camera.position.x - units[i].position[0];
        float *unit_position = units[i].position;
        to_camera.z = camera.position.z - unit_position[2];
        to_camera.y = 0.0F;
        matrix_stack_push();
        for (unsigned int j = 0; j < EARLY_NODES; j++) {
            ModelNode *node = rm_tailon_a_03_early_nodes[j].node;
            Vector toward;
            vector_set_length(&toward, &to_camera,
                              rm_tailon_a_03_early_nodes[j].toward_camera);
            matrix_load_base();
            matrix_translate_xzy(unit_position[0], unit_position[2],
                                 unit_position[1]);
            matrix_translate_xzy_by(&toward);
            matrix_rotate_y(camera.angle_y);
            __declspec(align(16)) Matrix placed;
            matrix_current_get(&placed);
            node->matrix = matrix_pool_add(&placed);
            node->alpha = rm_tailon_a_03_early_nodes[j].alpha;
            if (!world_paused) {
                model_node_light(stage->model, node);
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
            }
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        }
        for (unsigned int j = 0; j < GLOWS; j++) {
            if (rm_tailon_a_03_glows[j].node &&
                rm_tailon_a_03_glows[j].alpha > 0.0F &&
                rm_tailon_a_03_glows[j].scale > 0.0F) {
                ModelNode **glow_node = &rm_tailon_a_03_glows[j].node;
                const float *scale = &rm_tailon_a_03_glows[j].scale;
                matrix_load_base();
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_y_radians(rm_tailon_a_03_glows[j].turn.y);
                matrix_rotate_x(-camera.angle_x);
                matrix_rotate_x_radians(rm_tailon_a_03_glows[j].turn.x);
                matrix_rotate_z_radians(rm_tailon_a_03_glows[j].turn.z);
                matrix_scale(*scale, *scale, *scale);
                // @hack redundant: matrix_base.m[0] read for nothing
                (void)matrix_base.m[0];
                Vector toward;
                const Vector *position = &rm_tailon_a_03_glows[j].position;
                float camera_x = camera.position.x;
                float glow_x = position->x;
                toward.x = camera_x - glow_x;
                toward.y = camera.position.y - position->y;
                toward.z = camera.position.z - position->z;
                vector_set_length(&toward, &toward,
                                  rm_tailon_a_03_glows[j].toward_camera);
                Vector point;
                vector_add(&point, &rm_tailon_a_03_glows[j].position, &toward);
                matrix_move(&point.x);
                __declspec(align(16)) Matrix placed;
                matrix_current_get(&placed);
                ModelNode *node = *glow_node;
                node->matrix = matrix_pool_add(&placed);
                node->alpha = rm_tailon_a_03_glows[j].alpha;
                if (!world_paused) {
                    model_node_light(stage->model, node);
                    if (node->animations) {
                        texture_animations_tick(node->animations);
                    }
                    // @bug logic: only the glow skips queuing texture
                    // animations on pause. its scrolling textures draw
                    // unscrolled
                    texture_animations_queue(&node->states, node->animations);
                }
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
            }
        }
        matrix_stack_pop();
    }
    return 0;
}

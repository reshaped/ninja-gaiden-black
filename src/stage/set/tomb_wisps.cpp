// the nodes and the draw of the wisps of STG_RM_TMB01, STG_RM_TMB02 and
// STG_TOMB_14, and the particles of CHAR_RAT

#include "camera/view.h"
#include "game/play.h"
#include "map/frame.h"
#include "map/link.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/dock.h"
#include "stage/ids.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/tomb_wisps/values.inc"

void rm_tomb_01_wisps_start(void);

// @hack link: __forceinline in place of inline keeps this call inside
// tomb_wisps_draw
static __forceinline void wisp_camera_turn_y(int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    float *row = &matrix_current.m[MATRIX_ROW_Z];
    float *other = &matrix_current.m[MATRIX_ROW_X];
    float x = row[0];
    float y = row[1];
    float z = row[2];
    row[0] = (x * c) + other[0] * s;
    row[1] = (y * c) + other[1] * s;
    row[2] = (z * c) + other[2] * s;
    float negative = -s;
    x = negative * x;
    y = negative * y;
    z = negative * z;
    other[0] = x + other[0] * c;
    other[1] = y + other[1] * c;
    other[2] = z + other[2] * c;
}

// the meshes that tomb_wisp_nodes, tomb_wisp_trail_nodes and
// tomb_slow_wisp_nodes take in each stage
#define RM_TOMB_01_WISP_MESH 9
#define RM_TOMB_01_TRAIL_MESH 10
#define RM_TOMB_01_SLOW_MESH 11
#define TOMB_14_WISP_MESH 0x47 // and its trail's
#define TOMB_14_SLOW_MESH 0x48
#define SCATTERED_WISP_MESH 0x42
#define SCATTERED_TRAIL_MESH 0x43
// first of three meshes. at TOMB_14_SCATTER_END, each third of tomb_wisp_nodes
// changes to one of them
#define THIRDS_FIRST_MESH 0x3f

// what the large wisps' nodes take in turn
#define LARGE_WISP_MESHES 4
unsigned int tomb_large_wisp_meshes[LARGE_WISP_MESHES] = {
#include "stage/set/tomb_wisps/tomb_large_wisp_meshes.inc"
};

Vector rm_tomb_01_wisp_places[2] = {
#include "stage/set/tomb_wisps/rm_tomb_01_wisp_places.inc"
};

// the particles' red, green, blue and alpha, from 0 to 255
float tomb_rat_color[4] = {
#include "stage/set/tomb_wisps/tomb_rat_color.inc"
};

// scene_current as STG_TOMB_14's draw last found it
int tomb_wisps_previous_scene = TOMB_WISPS_PREVIOUS_SCENE_INITIAL;

ModelNode *tomb_wisp_trail_nodes[TOMB_WISPS];

Wisp tomb_slow_wisps[TOMB_SLOW_WISPS];

ModelNode *tomb_wisps_mesh_38_node;

ModelNode *rm_tomb_02_place_nodes[RM_TOMB_02_PLACE_NODES];

ModelNode *tomb_wisps_mesh_46_node;

ModelNode *tomb_wisps_mesh_3b_node;

ModelNode *tomb_wisp_nodes[TOMB_WISPS];

ModelNode *tomb_wisps_mesh_39_node;

ModelNode *tomb_large_wisp_nodes[TOMB_LARGE_WISPS];

ModelNode *rm_tomb_01_place_nodes[RM_TOMB_01_PLACE_NODES];

ModelNode *tomb_wisps_mesh_0_node;

ModelNode *tomb_slow_wisp_nodes[TOMB_SLOW_WISPS];

ModelNode *tomb_wisps_mesh_1_node;

ModelNode *tomb_wisps_mesh_37_node;

Wisp tomb_wisps[TOMB_WISPS];

ModelNode *tomb_wisps_mesh_3a_node;

ModelNode *tomb_wisps_mesh_45_node;

void tomb_wisps_start(Model *model, StageMessage *message)
{
    if (message->id == STG_RM_TMB02) {
        // @bug memory: allocation here or in tomb_wisps_draw can fail. both
        // draws write through the null node
        node_slot_take(model, &tomb_wisps_mesh_0_node, 0);
        node_slot_take(model, &tomb_wisps_mesh_1_node, 1);
        node_slot_take(model, &rm_tomb_01_place_nodes[0], 8);
        node_slot_take(model, &rm_tomb_01_place_nodes[1], 9);
        node_slot_take(model, &rm_tomb_01_place_nodes[2], 10);
        node_slot_take(model, &rm_tomb_01_place_nodes[3], 11);
        node_slot_take(model, &rm_tomb_01_place_nodes[4], 6);
        node_slot_take(model, &rm_tomb_01_place_nodes[5], 7);
        node_slot_take(model, &rm_tomb_01_place_nodes[6], 12);
        node_slot_take(model, &rm_tomb_01_place_nodes[7], 13);
        node_slot_take(model, &rm_tomb_02_place_nodes[0], 8);
        node_slot_take(model, &rm_tomb_02_place_nodes[1], 9);
        node_slot_take(model, &rm_tomb_02_place_nodes[2], 10);
        node_slot_take(model, &rm_tomb_02_place_nodes[3], 11);
        for (unsigned int i = 0; i < TOMB_WISPS; i++) {
            node_slot_take(model, &tomb_wisp_nodes[i], RM_TOMB_02_WISP_MESH);
            node_slot_take(model, &tomb_wisp_trail_nodes[i],
                           RM_TOMB_02_TRAIL_MESH);
        }
        for (unsigned int i = 0; i < TOMB_SLOW_WISPS; i++) {
            node_slot_take(model, &tomb_slow_wisp_nodes[i],
                           RM_TOMB_02_SLOW_MESH);
        }
        for (unsigned int i = 0; i < TOMB_LARGE_WISPS; i++) {
            node_slot_take(model, &tomb_large_wisp_nodes[i],
                           tomb_large_wisp_meshes[i % LARGE_WISP_MESHES]);
        }
        rm_tomb_02_wisps_start();
    } else if (message->id == STG_TOMB_14) {
        node_slot_take(model, &tomb_wisps_mesh_37_node, 0x37);
        node_slot_take(model, &tomb_wisps_mesh_38_node, 0x38);
        node_slot_take(model, &tomb_wisps_mesh_39_node, 0x39);
        node_slot_take(model, &tomb_wisps_mesh_3a_node, 0x3a);
        node_slot_take(model, &tomb_wisps_mesh_3b_node, 0x3b);
        node_slot_take(model, &tomb_wisps_mesh_45_node, 0x45);
        node_slot_take(model, &tomb_wisps_mesh_46_node, 0x46);
        if (scene_current == SCENE_NONE) {
            for (unsigned int i = 0; i < TOMB_WISPS; i++) {
                node_slot_take(model, &tomb_wisp_nodes[i], TOMB_14_WISP_MESH);
                node_slot_take(model, &tomb_wisp_trail_nodes[i],
                               TOMB_14_WISP_MESH);
            }
            for (unsigned int i = 0; i < TOMB_SLOW_WISPS; i++) {
                node_slot_take(model, &tomb_slow_wisp_nodes[i],
                               TOMB_14_SLOW_MESH);
            }
            // @bug logic: these wisps start near the first drift point here and
            // after RESTART_SCENE. tomb_wisps_second_draw moves each to the
            // second point only at the end of its life
            for (unsigned int i = 0; i < TOMB_WISPS; i++) {
                wisp_start(&tomb_wisps[i]);
            }
            for (unsigned int i = 0; i < TOMB_SLOW_WISPS; i++) {
                slow_wisp_start(&tomb_slow_wisps[i]);
            }
        }
    } else {
        node_slot_take(model, &rm_tomb_01_place_nodes[0], 3);
        node_slot_take(model, &rm_tomb_01_place_nodes[1], 4);
        node_slot_take(model, &rm_tomb_01_place_nodes[2], 5);
        node_slot_take(model, &rm_tomb_01_place_nodes[3], 6);
        for (unsigned int i = 0; i < TOMB_WISPS; i++) {
            node_slot_take(model, &tomb_wisp_nodes[i], RM_TOMB_01_WISP_MESH);
            node_slot_take(model, &tomb_wisp_trail_nodes[i],
                           RM_TOMB_01_TRAIL_MESH);
        }
        for (unsigned int i = 0; i < TOMB_SLOW_WISPS; i++) {
            node_slot_take(model, &tomb_slow_wisp_nodes[i],
                           RM_TOMB_01_SLOW_MESH);
        }
        rm_tomb_01_wisps_start();
    }
}

#define RAT_EMIT_PERIOD 6
#define RAT_PARTICLE_SIZE 1.2F
#define RAT_PARTICLE_STEPS 20
#define RAT_PARTICLE_RISE 0.05F

void tomb_rats_emit(void)
{
    if (world_paused) {
        return;
    }
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (i % RAT_EMIT_PERIOD != scene_clock % RAT_EMIT_PERIOD ||
            unit->family != UNIT_CHARACTER || unit->kind != CHAR_RAT) {
            continue;
        }
        Particle particle;
        particle_reset(&particle);
        particle.size.x = RAT_PARTICLE_SIZE;
        particle.size.y = RAT_PARTICLE_SIZE;
        particle.size.z = RAT_PARTICLE_SIZE;
        particle.trail_count = 0;
        particle.life = RAT_PARTICLE_STEPS;
        particle.fall = 0.0F;
        particle.kind = EFFECT_RISING_PUFFS;
        particle.blend = BLEND_MODE_ALPHA;
        particle.color = color_pack(tomb_rat_color);
        particle.sets_states = 1;
        particle.tinted = 1;
        floats3_copy(&particle.position.x, unit->position);
        particle.position.y += RAT_PARTICLE_RISE;
        particle.model = fade_drag_particles->model;
        particle.meshes = fade_drag_particles->meshes;
        particle.mesh = fade_drag_particles->meshes->first;
        particle.unit = unit;
        // @hack redundant: four stores of what particle_reset left
        particle.velocity.x = 0.0F;
        particle.velocity.y = 0.0F;
        particle.velocity.z = 0.0F;
        particle.tied_to_unit = 1;
        particle.fades_near = 0;
        Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
        particle_emit(fade_drag_particles, &particle, &spread.x);
    }
}

#define RESTART_SCENE 0x28 // STG_TOMB_14's wisps start again as it ends
#define SECOND_DRAW_CHAPTER 7
#define SECOND_DRAW_ROOM 0x10
// the steps of STG_RM_TMB02's scene, by scene_clock. the wisps last fall at
// RM_TOMB_02_FALL_LAST, and drift after it
#define SECOND_MESH_CLOCK 0x78 // mesh 1 takes the place of mesh 0
#define DRAW_END 0xf0
#define PLACED_NODES 4 // nodes placed at the wisp origins
// what the last of rm_tomb_02_place_nodes adds to its y scale at each step
// after RM_TOMB_02_FALL_LAST
#define RM_TOMB_02_PLACE_GROWTH 0.025F
// when each set of place nodes starts to fade, and the steps it takes
#define PLACES_FADE_CLOCK 0x96
#define PLACES_FADE 30
#define RM_TOMB_02_PLACES_FADE_CLOCK 0x8c
#define RM_TOMB_02_PLACES_FADE 10
// the steps of STG_TOMB_14's scene. two nodes stand before the camera after
// TOMB_14_SCATTER_END, and three others after CAMERA_NODES_SWAP
#define SCATTER_CLOCK 0xf1
#define CAMERA_NODES_SWAP 0x438
#define CAMERA_NODES_END 0x523
#define CAMERA_NODES_ALPHA 0.7F
#define CAMERA_PAIR_TURN 22.5F // degrees past the way the camera faces
#define CAMERA_PAIR_SCROLL_U 0.02F // of the dock's pass (stage/dock.h)
// how far ahead of the camera, toward its target, the three stand
#define CAMERA_TRIO_REACH 0.3F

void tomb_wisps_draw(Stage *stage, StageMessage *message)
{
    Model *model = stage->model;
    unsigned int i;
    ModelNode *node;
    if (message->id == STG_TOMB_14) {
        if (tomb_wisps_previous_scene != scene_current &&
            tomb_wisps_previous_scene == RESTART_SCENE) {
            node_slots_release(model);
            for (i = 0; i < TOMB_WISPS; i++) {
                node_slot_take(model, &tomb_wisp_nodes[i], TOMB_14_WISP_MESH);
                node_slot_take(model, &tomb_wisp_trail_nodes[i],
                               TOMB_14_WISP_MESH);
            }
            for (i = 0; i < TOMB_SLOW_WISPS; i++) {
                node_slot_take(model, &tomb_slow_wisp_nodes[i],
                               TOMB_14_SLOW_MESH);
            }
            node_slot_take(model, &tomb_wisps_mesh_45_node, 0x45);
            node_slot_take(model, &tomb_wisps_mesh_46_node, 0x46);
            i = 0;
            while (i < TOMB_WISPS) {
                wisp_start(&tomb_wisps[i]);
                i++;
            }
            i = 0;
            while (i < TOMB_SLOW_WISPS) {
                slow_wisp_start(&tomb_slow_wisps[i]);
                i++;
            }
        }
        tomb_wisps_previous_scene = scene_current;
    }
    if (scene_current == SCENE_NONE) {
        if (message->id == STG_TOMB_14 && chapter == SECOND_DRAW_CHAPTER &&
            units[0].room == SECOND_DRAW_ROOM) {
            tomb_wisps_second_draw(stage);
        }
        return;
    }
    if (message->id == STG_RM_TMB02) {
        if (!world_paused && scene_clock == DRAW_END - 1) {
            node_slots_release(model);
            return;
        }
        matrix_stack_push();
        if (scene_clock < DRAW_END) {
            node = tomb_wisps_mesh_0_node;
            if (scene_clock >= SECOND_MESH_CLOCK) {
                node = tomb_wisps_mesh_1_node;
            }
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            // @bug memory: here and below, a full matrix_pool leaves the node
            // with a null matrix, and node_mesh_queue reads through it
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = 1.0F;
            node->states = NULL;
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            for (unsigned int i = 0; i < RM_TOMB_01_PLACE_NODES; i++) {
                node = rm_tomb_01_place_nodes[i];
                matrix_copy_inline(&matrix_current,
                                   &map_frames[map_frame_current].to_world);
                if (i < PLACED_NODES) {
                    matrix_translate(&rm_tomb_01_wisp_places[1 - i / 2].x);
                    matrix_rotate_y_degrees(
                        rm_tomb_01_wisp_places[1 - i / 2].w);
                }
                node->matrix = matrix_pool_add(&matrix_current);
                // @bug logic: the fade counts up, here and below. the alpha
                // drops to 0 as the fade starts, climbs back toward 1, and
                // drops to 0 again as it ends
                if (scene_clock < PLACES_FADE_CLOCK) {
                    node->alpha = 1.0F;
                } else if (scene_clock < PLACES_FADE_CLOCK + PLACES_FADE) {
                    node->alpha = (scene_clock - PLACES_FADE_CLOCK) *
                                  (1.0F / PLACES_FADE);
                } else {
                    node->alpha = 0.0F;
                }
                node->states = NULL;
                if (node->shown && node->animations) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
                node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            }
            if (scene_clock > RM_TOMB_02_FALL_LAST) {
                for (unsigned int i = 0; i < RM_TOMB_02_PLACE_NODES; i++) {
                    node = rm_tomb_02_place_nodes[i];
                    matrix_copy_inline(&matrix_current,
                                       &map_frames[map_frame_current].to_world);
                    // @hack implicit: reads past the end of
                    // rm_tomb_01_wisp_places into rm_tomb_02_wisp_places, which
                    // the link lays after it. the direct spelling is
                    // rm_tomb_02_wisp_places[i / 2]
#ifdef NGB_ARM64
                    matrix_translate(&rm_tomb_02_wisp_places[i / 2].x);
                    matrix_rotate_y_degrees(rm_tomb_02_wisp_places[i / 2].w);
#else
                    matrix_translate(&rm_tomb_01_wisp_places[2 + i / 2].x);
                    matrix_rotate_y_degrees(
                        rm_tomb_01_wisp_places[2 + i / 2].w);
#endif
                    if (i > 2) {
                        matrix_scale(
                            1.0F,
                            (scene_clock - (float)RM_TOMB_02_FALL_LAST) *
                                    RM_TOMB_02_PLACE_GROWTH +
                                1.0F,
                            1.0F);
                    }
                    node->matrix = matrix_pool_add(&matrix_current);
                    if (scene_clock < RM_TOMB_02_PLACES_FADE_CLOCK) {
                        node->alpha = 1.0F;
                    } else if (scene_clock < RM_TOMB_02_PLACES_FADE_CLOCK +
                                                 RM_TOMB_02_PLACES_FADE) {
                        node->alpha =
                            (scene_clock - RM_TOMB_02_PLACES_FADE_CLOCK) *
                            (1.0F / RM_TOMB_02_PLACES_FADE);
                    } else {
                        node->alpha = 0.0F;
                    }
                    node->states = NULL;
                    if (node->shown && node->animations) {
                        texture_animations_tick(node->animations);
                    }
                    texture_animations_queue(&node->states, node->animations);
                    node_mesh_queue(model, node, DRAW_GROUP_FRAME);
                }
                tomb_wisps_drift_draw(stage);
            } else {
                rm_tomb_02_wisps_draw(stage);
            }
        }
        matrix_stack_pop();
        return;
    }
    if (message->id == STG_TOMB_14) {
        if (!world_paused && scene_clock == SCATTER_CLOCK) {
            for (i = 0; i < TOMB_WISPS; i++) {
                node_slot_take(model, &tomb_wisp_nodes[i], SCATTERED_WISP_MESH);
                node_slot_take(model, &tomb_wisp_trail_nodes[i],
                               SCATTERED_TRAIL_MESH);
            }
            tomb_wisps_scatter();
        }
        if (!world_paused && scene_clock == TOMB_14_SCATTER_END) {
            for (i = 0; i < TOMB_WISPS / 3; i++) {
                node_slot_change(model, &tomb_wisp_nodes[i], THIRDS_FIRST_MESH);
            }
            for (i = TOMB_WISPS / 3; i < TOMB_WISPS * 2 / 3; i++) {
                node_slot_change(model, &tomb_wisp_nodes[i],
                                 THIRDS_FIRST_MESH + 1);
            }
            for (i = TOMB_WISPS * 2 / 3; i < TOMB_WISPS; i++) {
                node_slot_change(model, &tomb_wisp_nodes[i],
                                 THIRDS_FIRST_MESH + 2);
            }
        }
        matrix_stack_push();
        if (scene_clock > TOMB_14_SCATTER_END &&
            scene_clock <= CAMERA_NODES_SWAP) {
            Vector toward;
            node = tomb_wisps_mesh_37_node;
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_translate(&camera.position.x);
            vector_subtract(&toward, &camera.target, &camera.position);
            vector_normalize(&toward, &toward);
            matrix_translate(&toward.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_y_degrees(CAMERA_PAIR_TURN);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = CAMERA_NODES_ALPHA;
            node->states = NULL;
            if (node->shown && node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            node = tomb_wisps_mesh_38_node;
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_translate(&camera.position.x);
            // @hack redundant: recompute toward instead of reusing its
            // earlier value
            vector_subtract(&toward, &camera.target, &camera.position);
            vector_normalize(&toward, &toward);
            matrix_translate(&toward.x);
            wisp_camera_turn_y(camera.angle_y);
            matrix_rotate_y_degrees(CAMERA_PAIR_TURN);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = CAMERA_NODES_ALPHA;
            node->states = NULL;
            if (node->shown && node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            dock_draw_again = 1;
            dock_pass_scroll_set(stage, 0, CAMERA_PAIR_SCROLL_U, 0.0F);
        } else if (scene_clock > CAMERA_NODES_SWAP &&
                   scene_clock <= CAMERA_NODES_END) {
            Vector toward;
            node = tomb_wisps_mesh_39_node;
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_translate(&camera.position.x);
            vector_subtract(&toward, &camera.target, &camera.position);
            vector_set_length(&toward, &toward, CAMERA_TRIO_REACH);
            matrix_translate(&toward.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = CAMERA_NODES_ALPHA;
            node->states = NULL;
            if (node->shown && node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            node = tomb_wisps_mesh_3a_node;
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_translate(&camera.position.x);
            matrix_translate(&toward.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = CAMERA_NODES_ALPHA;
            node->states = NULL;
            if (node->shown && node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            node = tomb_wisps_mesh_3b_node;
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_translate(&camera.position.x);
            matrix_translate(&toward.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = CAMERA_NODES_ALPHA;
            node->states = NULL;
            if (node->shown && node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
            dock_draw_again = 1;
            dock_pass_scroll_set(stage, 0, 0.0F, 0.0F);
        }
        tomb_wisps_scattered_draw(stage);
        matrix_stack_pop();
    } else {
        rm_tomb_01_wisps_draw(stage);
    }
}

// have STG_RM_TMB01's wisps rest at their places
void rm_tomb_01_wisps_start(void)
{
    Wisp *wisp = tomb_wisps;
    for (int i = 0; i < RM_TOMB_01_FIRST_WISPS; wisp++, i++) {
        wisp->position.x = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->position.y = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->position.z = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->alpha = 0.5F;
        // @hack redundant: zero velocity.x before the test here and below. only
        // the first arm needs the zero
        wisp->velocity.x = 0.0F;
        if (i < STRAIGHT_WISPS) {
            wisp->velocity.y = -FALLING_WISP_STRAIGHT_FALL;
        } else {
            wisp->velocity.x = random_fraction() * FALLING_WISP_SIDE_SPREAD -
                               FALLING_WISP_SIDE_SPREAD / 2;
            wisp->velocity.y = random_fraction() * -0.1F - 0.05F;
        }
        wisp->velocity.z = !(i & 1) ? 0.05F : 0.06F;
        wisp->frames_left = WISP_RESTING;
        wisp->frames = 0;
        wisp->size = 0.7F;
    }
    for (int i = 0; i < RM_TOMB_01_SECOND_WISPS; wisp++, i++) {
        wisp->position.x = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->position.y = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->position.z = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->alpha = 0.99999F;
        wisp->velocity.x = 0.0F;
        if (i < STRAIGHT_WISPS) {
            wisp->velocity.y = -FALLING_WISP_STRAIGHT_FALL;
        } else {
            wisp->velocity.x = random_fraction() * FALLING_WISP_SIDE_SPREAD -
                               FALLING_WISP_SIDE_SPREAD / 2;
            wisp->velocity.y = random_fraction() * -0.08F - 0.07F;
        }
        wisp->velocity.z = !(i & 1) ? 0.04F : 0.06F;
        wisp->frames_left = WISP_RESTING;
        wisp->frames = 0;
        wisp->size = 0.3F;
    }
}

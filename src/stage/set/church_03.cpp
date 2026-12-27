// lights and sparks for scene 0xe of STG_CHRCH_03, plus the wind switch

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/wind.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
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
#include "stage/set/church.h"
#include "stage/set/falling_piece.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define SPARKS 60
#define SPARK_MESHES 6
#define SPARK_BOUNCES 2 // off the ground, from each start

// a spark falls from a box above the world's origin and bounces on y = 0. it
// starts again each time its steps run out
struct FallingSpark {
    Vector position; // in the world
    Vector velocity;
    float size;
    unsigned short life; // what steps_left started from. nothing reads it
    unsigned short steps_left;
    // its node's mesh, from its first start. nothing reads a later start's
    unsigned char mesh;
    unsigned char bounces_left;
    unsigned short shown; // 0 until its first steps have run out, then 1
    // angles, which turn by their speeds. nothing reads them
    unsigned short turn_x;
    unsigned short turn_y;
    unsigned short turn_x_speed;
    unsigned short turn_y_speed;
    char pad_34[0xc];
};

void church_03_sparks_start(Model *model);
void church_03_sparks_step(Stage *stage);
static inline void church_03_frame_load(int index)
{
    const MapFrame *frame = &map_frames[index];
    matrix_load(&frame->to_world);
}

// the points the lights stand at, in the space of CHAR_ARUMA's ARUMA_PART. the
// glows and the rays stand at the near point, and meshes 0x26 to 0x28 at the
// grow point. mesh 0x29 stands at the far point
Vector church_03_near_offset = {
#include "stage/set/church_03/church_03_near_offset.inc"
};

Vector church_03_grow_offset = {
#include "stage/set/church_03/church_03_grow_offset.inc"
};

Vector church_03_far_offset = {
#include "stage/set/church_03/church_03_far_offset.inc"
};

unsigned char falling_spark_meshes[SPARK_MESHES] = {
#include "stage/set/church_03/falling_spark_meshes.inc"
};

float falling_spark_puff_color[4] = {
#include "stage/set/church_03/falling_spark_puff_color.inc"
};

WindSettings church_wind = {
#include "stage/set/church_03/church_wind.inc"
};

ModelNode *church_03_mesh_1c_node;

ModelNode *church_03_mesh_17_node;

ModelNode *church_03_mesh_1f_node;

ModelNode *church_03_mesh_10_node;

ModelNode *church_03_mesh_27_node;

ModelNode *church_03_mesh_26_node;

ModelNode *church_03_mesh_1b_node;

FallingSpark church_03_sparks[SPARKS];

ModelNode *church_03_mesh_1a_node;

ModelNode *church_03_mesh_14_node;

ModelNode *church_03_mesh_19_node;

ModelNode *church_03_spark_nodes[SPARKS];

ModelNode *church_03_mesh_18_node;

ModelNode *church_03_mesh_11_node;

ModelNode *church_03_mesh_12_node;

ModelNode *church_03_mesh_1e_node;

ModelNode *church_03_mesh_29_node;

ModelNode *church_03_mesh_e_node;

ModelNode *church_03_mesh_15_node;

ModelNode *church_03_mesh_1d_node;

ModelNode *church_03_mesh_16_node;

ModelNode *church_03_mesh_13_node;

ModelNode *church_03_mesh_28_node;

ModelNode *church_03_mesh_f_node;

void church_03_scene_e_start(Stage *stage)
{
    Model *model = stage->model;
    node_slot_take(model, &church_03_mesh_13_node, 0x13);
    node_slot_take(model, &church_03_mesh_14_node, 0x14);
    node_slot_take(model, &church_03_mesh_15_node, 0x15);
    node_slot_take(model, &church_03_mesh_16_node, 0x16);
    node_slot_take(model, &church_03_mesh_f_node, 0xf);
    node_slot_take(model, &church_03_mesh_10_node, 0x10);
    node_slot_take(model, &church_03_mesh_11_node, 0x11);
    node_slot_take(model, &church_03_mesh_12_node, 0x12);
    node_slot_take(model, &church_03_mesh_1a_node, 0x1a);
    node_slot_take(model, &church_03_mesh_1b_node, 0x1b);
    node_slot_take(model, &church_03_mesh_1f_node, 0x1f);
    node_slot_take(model, &church_03_mesh_17_node, 0x17);
    node_slot_take(model, &church_03_mesh_1c_node, 0x1c);
    node_slot_take(model, &church_03_mesh_1d_node, 0x1d);
    node_slot_take(model, &church_03_mesh_1e_node, 0x1e);
    node_slot_take(model, &church_03_mesh_e_node, 0xe);
    node_slot_take(model, &church_03_mesh_18_node, 0x18);
    node_slot_take(model, &church_03_mesh_19_node, 0x19);
    node_slot_take(model, &church_03_mesh_26_node, 0x26);
    node_slot_take(model, &church_03_mesh_27_node, 0x27);
    node_slot_take(model, &church_03_mesh_28_node, 0x28);
    node_slot_take(model, &church_03_mesh_29_node, 0x29);
    church_03_sparks_start(model);
}

#define ARUMA_PART 2

// the scene_clock of each change. meshes 0x26 to 0x29 grow from GROW_START, and
// the glows take their place at GLOW_START. the risers come after RISERS_AFTER,
// and the lights keep one size and alpha after STEADY_AFTER
#define GROW_START 60
#define GLOW_START 420
#define RISERS_AFTER 600
#define RISERS_SHOWN 620 // the first risers have faded in
#define FLARE_FADE_FROM 635 // mesh 0xf fades out
#define GLOWS_FADE_FROM 650 // meshes 0x13 and 0x14 fade out
#define RISE_FASTER_FROM 660
#define RISERS_CHANGE_FROM 675 // second group of risers fades in
#define RAYS_SHOWN 680 // the rays have faded in
#define RISERS_CHANGED 695
#define SPARKS_AFTER 715 // the sparks fall
#define STEADY_AFTER 720

// the growing meshes fade in over GROW_FADE_STEPS, and grow to full size over
// GROW_STEPS. three swells follow, each of SWELL_STEPS
#define GROW_FADE_STEPS 90
#define GROW_STEPS 180
#define SWELL_STEPS 60

#define PULSE_STEPS 4 // the glows' pulse. a power of two
// the tilt of the rays about x
#define RAY_TILT (3 * ANGLE_TURN / 4)

// the steps from the clock value to now
#define STEPS_SINCE(clock)                                                     \
    ((float)scene_clock - ((clock) - GROW_START) - GROW_START)

// step node's texture animations and queue them on its states, unless the world
// is paused
#define NODE_ANIMATE(node)                                                     \
    if (!world_paused) {                                                       \
        if (node->animations) {                                                \
            texture_animations_tick(node->animations);                         \
        }                                                                      \
        texture_animations_queue(&node->states, node->animations);             \
    }

// the risers, meshes 0x1f and 0x1a to 0x1e, rise from the near point toward
// top. the rays are meshes 0xe, 0x18 and 0x19
void church_03_scene_e_draw(Stage *stage)
{
    Vector near_point = {0.0F, 0.0F, 0.0F, 1.0F};
    Vector far_point = {0.0F, 0.0F, 0.0F, 1.0F};
    Vector top = {0.0F, 30.62F, 0.0F, 1.0F};
    Unit *unit = units;
    unsigned int i;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_ARUMA) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current,
                   &unit->matrices[UNIT_OWN_MATRICES + ARUMA_PART],
                   &matrix_current);
    matrix_translate(&church_03_near_offset.x);
    matrix_current_transform_point_in_place(&near_point.x);
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current,
                   &unit->matrices[UNIT_OWN_MATRICES + ARUMA_PART],
                   &matrix_current);
    matrix_translate(&church_03_far_offset.x);
    matrix_current_transform_point_in_place(&far_point.x);
    matrix_stack_pop();
    Vector to_camera;
    vector_subtract(&to_camera, &camera.position, &near_point);
    vector_normalize(&to_camera, &to_camera);
    Vector up;
    vector_subtract(&up, &top, &near_point);
    vector_normalize(&up, &up);
    // node_mesh_queue uses these scales only for visibility tests
    //
    // @bug memory: a failed allocation leaves a null node here. if the matrix
    // pool fills, node_mesh_queue dereferences a null matrix
    church_03_mesh_e_node->scale = 3.0F;
    church_03_mesh_18_node->scale = 3.0F;
    church_03_mesh_19_node->scale = 3.0F;
    matrix_stack_push();
    ModelNode *node;
    if (scene_clock >= GROW_START) {
        if (scene_clock < GLOW_START) {
            float alpha;
            if (scene_clock < GROW_START + GROW_FADE_STEPS) {
                // alpha rises from 0.3 to 1 over half a cosine wave
                alpha = 0.65F - cos(((float)scene_clock - GROW_START) *
                                    (HALF_TURN_RADIANS / GROW_FADE_STEPS)) *
                                    0.35F;
            } else {
                alpha = 1.0F;
            }
            float scale;
            if (scene_clock < GROW_START + GROW_STEPS) {
                scale = (FLOAT_QUOTIENT(((float)scene_clock - GROW_START),
                                        GROW_STEPS) +
                         1.0F) *
                        0.5F;
            } else if (scene_clock < GROW_START + GROW_STEPS + SWELL_STEPS) {
                float fraction = FLOAT_QUOTIENT(
                    ((float)scene_clock - GROW_START - GROW_STEPS),
                    SWELL_STEPS);
                scale = fraction * 0.15F + 1.0F;
            } else if (scene_clock <
                       GROW_START + GROW_STEPS + 2 * SWELL_STEPS) {
                float fraction =
                    FLOAT_QUOTIENT(((float)scene_clock - GROW_START -
                                    GROW_STEPS - SWELL_STEPS),
                                   SWELL_STEPS);
                scale = fraction * 0.1F + 1.15F;
            } else {
                float fraction =
                    FLOAT_QUOTIENT(((float)scene_clock - GROW_START -
                                    GROW_STEPS - 2 * SWELL_STEPS),
                                   SWELL_STEPS);
                scale = fraction * 0.05F + 1.25F;
            }

            node = church_03_mesh_26_node;
            matrix_load_at(unit->matrices, unit->position);
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + ARUMA_PART],
                           &matrix_current);
            matrix_translate(&church_03_grow_offset.x);
            matrix_scale(scale, scale, scale);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = alpha;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_27_node;
            church_03_mesh_27_node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = alpha;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_28_node;
            church_03_mesh_28_node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = alpha;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            Vector toward;
            vector_scale(&toward, &to_camera, 0.25F);
            node = church_03_mesh_29_node;
            church_03_frame_load(map_frame_current);
            matrix_translate(&far_point.x);
            matrix_translate(&toward.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            matrix_scale(scale, scale, scale);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = alpha;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        } else if (scene_clock <= STEADY_AFTER) {
            float alpha;
            if (scene_clock < RISERS_AFTER) {
                alpha = sqrt(FLOAT_QUOTIENT(STEPS_SINCE(GLOW_START),
                                            (RISERS_AFTER - GLOW_START))) *
                            0.45F +
                        0.35F;
            } else {
                alpha = 0.8F;
            }

            node = church_03_mesh_15_node;
            church_03_frame_load(map_frame_current);
            matrix_translate(&near_point.x);
            matrix_translate(&to_camera.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = alpha;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_13_node;
            matrix_translate_xyz(to_camera.x * 0.1F, to_camera.y * 0.1F,
                                 to_camera.z * 0.1F);
            church_03_mesh_13_node->matrix = matrix_pool_add(&matrix_current);
            // @hack spelling: both arms of the scene_clock test compute glow.
            // one computation before the test serves either arm
            float glow;
            if (scene_clock < GLOWS_FADE_FROM) {
                glow = (sin(angle_radians((scene_clock & (PULSE_STEPS - 1)) *
                                          (ANGLE_TURN / PULSE_STEPS))) +
                        1.0F) *
                           0.25F +
                       0.5F;
                node->alpha = glow * alpha;
            } else {
                glow = (sin(angle_radians((scene_clock & (PULSE_STEPS - 1)) *
                                          (ANGLE_TURN / PULSE_STEPS))) +
                        1.0F) *
                           0.25F +
                       0.5F;
                node->alpha =
                    (1.0F - FLOAT_QUOTIENT(STEPS_SINCE(GLOWS_FADE_FROM),
                                           (STEADY_AFTER - GLOWS_FADE_FROM))) *
                    glow * alpha;
            }
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_14_node;
            matrix_translate_xyz(to_camera.x * 0.1F, to_camera.y * 0.1F,
                                 to_camera.z * 0.1F);
            church_03_mesh_14_node->matrix = matrix_pool_add(&matrix_current);
            if (scene_clock < GLOWS_FADE_FROM) {
                node->alpha = glow * alpha;
            } else {
                node->alpha =
                    (1.0F - FLOAT_QUOTIENT(STEPS_SINCE(GLOWS_FADE_FROM),
                                           (STEADY_AFTER - GLOWS_FADE_FROM))) *
                    glow * alpha;
            }
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_f_node;
            church_03_frame_load(map_frame_current);
            matrix_translate(&near_point.x);
            matrix_translate(&to_camera.x);
            matrix_translate_xyz(to_camera.x * 0.5F, to_camera.y * 0.5F,
                                 to_camera.z * 0.5F);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            if (scene_clock < RISERS_AFTER) {
                node->alpha = glow * alpha;
            } else if (scene_clock < FLARE_FADE_FROM) {
                node->alpha = 1.0F;
            } else if (scene_clock < GLOWS_FADE_FROM) {
                node->alpha =
                    1.0F - FLOAT_QUOTIENT(STEPS_SINCE(FLARE_FADE_FROM), 75.0F);
            } else {
                // below 0 from 661 on, where material_draw draws nothing
                node->alpha =
                    (1.0F - STEPS_SINCE(GLOWS_FADE_FROM) * 0.1F) * 0.8F;
            }
            if (scene_clock < RISERS_AFTER) {
                matrix_scale(node->alpha, node->alpha, 1.0F);
            } else if (scene_clock < RISERS_SHOWN) {
                float widening = STEPS_SINCE(RISERS_AFTER) * 0.025F;
                matrix_scale(widening + 1.0F, widening + 1.0F, 1.0F);
            } else {
                matrix_scale(1.5F, 1.5F, 1.0F);
            }
            node->matrix = matrix_pool_add(&matrix_current);
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_10_node;
            matrix_translate_xyz(to_camera.x * 0.1F, to_camera.y * 0.1F,
                                 to_camera.z * 0.1F);
            church_03_mesh_10_node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = glow * alpha;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            if (scene_clock > RISERS_AFTER) {
                float rise;
                if (scene_clock < RISE_FASTER_FROM) {
                    rise = STEPS_SINCE(RISERS_AFTER) * 0.04F;
                } else {
                    rise = STEPS_SINCE(RISE_FASTER_FROM) * 0.2F + 2.4F;
                }

                node = church_03_mesh_16_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_rotate_x(RAY_TILT);
                node->matrix = matrix_pool_add(&matrix_current);
                node->alpha = alpha;
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_1f_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_translate_xyz(to_camera.x * 0.18F, to_camera.y * 0.18F,
                                     to_camera.z * 0.18F);
                matrix_translate_xyz(up.x * rise, up.y * rise, up.z * rise);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                node->matrix = matrix_pool_add(&matrix_current);
                node->alpha = alpha;
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_1a_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_translate_xyz(to_camera.x * 0.19F, to_camera.y * 0.19F,
                                     to_camera.z * 0.19F);
                matrix_translate_xyz(up.x * rise, up.y * rise, up.z * rise);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                node->matrix = matrix_pool_add(&matrix_current);
                if (scene_clock < RISERS_SHOWN) {
                    node->alpha = STEPS_SINCE(RISERS_AFTER) * alpha * 0.05F;
                } else if (scene_clock < RISERS_CHANGE_FROM) {
                    node->alpha = alpha;
                } else if (scene_clock < RISERS_CHANGED) {
                    node->alpha =
                        (1.0F - STEPS_SINCE(RISERS_CHANGE_FROM) * 0.05F) *
                        alpha;
                } else {
                    node->alpha = 0.0F;
                }
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_1b_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_translate_xyz(to_camera.x * 0.2F, to_camera.y * 0.2F,
                                     to_camera.z * 0.2F);
                matrix_translate_xyz(up.x * rise, up.y * rise, up.z * rise);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                node->matrix = matrix_pool_add(&matrix_current);
                if (scene_clock < RISERS_SHOWN) {
                    node->alpha = STEPS_SINCE(RISERS_AFTER) * alpha * 0.05F;
                } else if (scene_clock < RISERS_CHANGE_FROM) {
                    node->alpha = alpha;
                } else if (scene_clock < RISERS_CHANGED) {
                    node->alpha =
                        (1.0F - STEPS_SINCE(RISERS_CHANGE_FROM) * 0.05F) *
                        alpha;
                } else {
                    node->alpha = 0.0F;
                }
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_1c_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_translate_xyz(to_camera.x * 0.19F, to_camera.y * 0.19F,
                                     to_camera.z * 0.19F);
                matrix_translate_xyz(up.x * rise, up.y * rise, up.z * rise);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                node->matrix = matrix_pool_add(&matrix_current);
                if (scene_clock < RISERS_CHANGE_FROM) {
                    node->alpha = 0.0F;
                } else if (scene_clock < RISERS_CHANGED) {
                    node->alpha =
                        STEPS_SINCE(RISERS_CHANGE_FROM) * alpha * 0.05F;
                } else {
                    node->alpha = alpha;
                }
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_1d_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_translate_xyz(to_camera.x * 0.19F, to_camera.y * 0.19F,
                                     to_camera.z * 0.19F);
                matrix_translate_xyz(up.x * rise, up.y * rise, up.z * rise);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                node->matrix = matrix_pool_add(&matrix_current);
                if (scene_clock < RISERS_CHANGE_FROM) {
                    node->alpha = 0.0F;
                } else if (scene_clock < RISERS_CHANGED) {
                    node->alpha =
                        STEPS_SINCE(RISERS_CHANGE_FROM) * alpha * 0.05F;
                } else {
                    node->alpha = alpha;
                }
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_1e_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_translate_xyz(to_camera.x * 0.19F, to_camera.y * 0.19F,
                                     to_camera.z * 0.19F);
                matrix_translate_xyz(up.x * rise, up.y * rise, up.z * rise);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                node->matrix = matrix_pool_add(&matrix_current);
                if (scene_clock < RISERS_CHANGE_FROM) {
                    node->alpha = 0.0F;
                } else if (scene_clock < RISERS_CHANGED) {
                    node->alpha =
                        STEPS_SINCE(RISERS_CHANGE_FROM) * alpha * 0.05F;
                } else {
                    node->alpha = alpha;
                }
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_17_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                float width = STEPS_SINCE(RISERS_AFTER) * 0.05F;
                matrix_scale(width, width, 1.0F);
                node->matrix = matrix_pool_add(&matrix_current);
                node->alpha = 1.0F;
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_e_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_rotate_x(RAY_TILT);
                matrix_rotate_z(camera.angle_y);
                float length = FLOAT_QUOTIENT(rise, 15.5F);
                matrix_scale(1.0F, 1.0F, length);
                node->matrix = matrix_pool_add(&matrix_current);
                if (scene_clock < GLOWS_FADE_FROM) {
                    node->alpha = 0.0F;
                } else if (scene_clock < RAYS_SHOWN) {
                    node->alpha = FLOAT_QUOTIENT(
                        STEPS_SINCE(GLOWS_FADE_FROM) * alpha, 30.0F);
                } else {
                    node->alpha = alpha;
                }
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_18_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_translate(&to_camera.x);
                matrix_rotate_x(RAY_TILT);
                matrix_rotate_z(camera.angle_y);
                matrix_scale(1.0F, 1.0F, length);
                node->matrix = matrix_pool_add(&matrix_current);
                if (scene_clock < RISE_FASTER_FROM) {
                    node->alpha = 0.0F;
                } else if (scene_clock < RAYS_SHOWN) {
                    node->alpha = STEPS_SINCE(RISE_FASTER_FROM) * alpha * 0.05F;
                } else {
                    node->alpha = alpha;
                }
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

                node = church_03_mesh_19_node;
                church_03_frame_load(map_frame_current);
                matrix_translate(&near_point.x);
                matrix_rotate_x(RAY_TILT);
                matrix_rotate_z(camera.angle_y);
                matrix_scale(1.0F, 1.0F, length);
                node->matrix = matrix_pool_add(&matrix_current);
                if (scene_clock < RISE_FASTER_FROM) {
                    node->alpha = 0.0F;
                } else if (scene_clock < RAYS_SHOWN) {
                    node->alpha = STEPS_SINCE(RISE_FASTER_FROM) * alpha * 0.05F;
                } else {
                    node->alpha = alpha;
                }
                NODE_ANIMATE(node)
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
            }
        } else {
            node = church_03_mesh_15_node;
            church_03_frame_load(map_frame_current);
            matrix_translate(&near_point.x);
            matrix_translate(&to_camera.x);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = 1.0F;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_e_node;
            church_03_frame_load(map_frame_current);
            matrix_translate(&near_point.x);
            matrix_rotate_x(RAY_TILT);
            matrix_rotate_z(camera.angle_y);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = 1.0F;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_18_node;
            church_03_frame_load(map_frame_current);
            matrix_translate(&near_point.x);
            matrix_rotate_x(RAY_TILT);
            matrix_rotate_z(camera.angle_y);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = 1.0F;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_19_node;
            church_03_frame_load(map_frame_current);
            matrix_translate(&near_point.x);
            matrix_rotate_x(RAY_TILT);
            matrix_rotate_z(camera.angle_y);
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = 1.0F;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_11_node;
            church_03_frame_load(map_frame_current);
            matrix_translate(&near_point.x);
            matrix_rotate_x(RAY_TILT);
            node->alpha = 1.0F;
            node->matrix = matrix_pool_add(&matrix_current);
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);

            node = church_03_mesh_12_node;
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = 1.0F;
            NODE_ANIMATE(node)
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        }
    }
    matrix_stack_pop();
    if (scene_clock > SPARKS_AFTER) {
        church_03_sparks_step(stage);
    }
}

// the box the sparks start in, centred at SPARK_BOX_Y above the world's origin.
// its width is along both x and z
#define SPARK_BOX_WIDTH 8.0F
#define SPARK_BOX_HEIGHT 2.0F
#define SPARK_BOX_Y 32.0F
// initial velocity is SPARK_FALL downward and up to half SPARK_DRIFT in
// either direction on x and z
#define SPARK_FALL 0.3F
#define SPARK_DRIFT 0.05F
#define SPARK_SIZE_LEAST 0.5F
#define SPARK_STEPS 150
// the bits of rand() a turn's speed keeps
#define SPARK_TURN_SPEED_MASK 0x3ff

// random lifetimes stagger the sparks. church_03_sparks_step sets shown after
// the second start, so both starts get a random lifetime
void falling_spark_start(FallingSpark *spark)
{
    spark->position.x = (random_fraction() - 0.5F) * SPARK_BOX_WIDTH;
    spark->position.y = random_around(SPARK_BOX_Y, SPARK_BOX_HEIGHT);
    spark->position.z = (random_fraction() - 0.5F) * SPARK_BOX_WIDTH;
    spark->velocity.x = (random_fraction() - 0.5F) * SPARK_DRIFT;
    spark->velocity.y = -SPARK_FALL;
    spark->velocity.z = (random_fraction() - 0.5F) * SPARK_DRIFT;
    spark->size = random_fraction() + SPARK_SIZE_LEAST;
    if (spark->shown) {
        spark->life = spark->steps_left = SPARK_STEPS;
    } else {
        spark->life = spark->steps_left = rand() % SPARK_STEPS;
    }
    spark->mesh = falling_spark_meshes[rand() % SPARK_MESHES];
    spark->bounces_left = SPARK_BOUNCES;
    spark->turn_x = rand();
    spark->turn_y = rand();
    spark->turn_x_speed = rand() & SPARK_TURN_SPEED_MASK;
    spark->turn_y_speed = rand() & SPARK_TURN_SPEED_MASK;
}

void falling_spark_draw(FallingSpark *spark, int index, Stage *stage)
{
    Model *model = stage->model;
    matrix_load_base();
    matrix_translate(&spark->position.x);
    matrix_scale(spark->size, spark->size, spark->size);
    matrix_rotate_y(camera.angle_y & (ANGLE_TURN - 1));
    matrix_rotate_x(-camera.angle_x & (ANGLE_TURN - 1));
    // @bug memory: a failed allocation leaves a null node here. if the matrix
    // pool fills, node_mesh_queue dereferences a null matrix
    church_03_spark_nodes[index]->alpha = 1.0F;
    church_03_spark_nodes[index]->matrix = matrix_pool_add(&matrix_current);
    if (!world_paused) {
        stage_node_light(stage, church_03_spark_nodes[index]);
    }
    node_mesh_queue(model, church_03_spark_nodes[index], DRAW_GROUP_FRAME);
}

void church_03_sparks_start(Model *model)
{
    FallingSpark *spark = church_03_sparks;
    for (unsigned int i = 0; i < SPARKS; i++, spark++) {
        spark->shown = 0;
        falling_spark_start(spark);
        node_slot_take(model, &church_03_spark_nodes[i], spark->mesh);
    }
}

#define SPARK_BOUNCE 0.06F // the share of its fall that a bounce sends up
// the first bounce also scatters the spark: its drift becomes its drift along
// x, SPARK_SCATTER times over, turned about y
#define SPARK_SCATTER 5.0F
// rand() supplies 15 bits. the angle is even and below a half-turn.
// the sign of the x drift selects the half
#define SCATTER_ANGLE_MASK 0xfffe
// a spark higher than AIR_HEIGHT sheds a puff at one step in AIR_PUFF_ODDS,
// and one lower at one step in GROUND_PUFF_ODDS
#define AIR_HEIGHT 0.1F
#define AIR_PUFF_ODDS 20
#define GROUND_PUFF_ODDS 10
#define AIR_PUFF_SIZE 5.0F
#define GROUND_PUFF_SIZE 10.0F
#define PUFF_STEPS 30
#define PUFF_RISE 0.1F

// draw the sparks that are shown. while the world runs, every spark moves and
// sheds puffs, shown or not
void church_03_sparks_step(Stage *stage)
{
    matrix_stack_push();
    FallingSpark *spark = church_03_sparks;
    for (unsigned int i = 0; i < SPARKS; i++, spark++) {
        int draw = 1;
        if (!world_paused) {
            vector_add(&spark->position, &spark->position, &spark->velocity);
            spark->turn_x += spark->turn_x_speed;
            spark->turn_y += spark->turn_y_speed;
            spark->velocity.y -= FALLING_PIECE_FALL;
            if (spark->steps_left == 0) {
                falling_spark_start(spark);
                if (!spark->shown) {
                    spark->shown = 1;
                    draw = 0;
                }
            } else {
                spark->steps_left--;
                if (spark->position.y < 0.0F && spark->bounces_left) {
                    spark->velocity.y *= -SPARK_BOUNCE;
                    spark->position.y = 0.0F;
                    if (spark->bounces_left == SPARK_BOUNCES) {
                        spark->turn_x_speed *= 10;
                        spark->turn_y_speed *= 8;
                        Vector way;
                        way.x = spark->velocity.x;
                        way.y = 0.0F;
                        way.z = spark->velocity.z;
                        matrix_push_base();
                        matrix_rotate_y(rand() & SCATTER_ANGLE_MASK);
                        matrix_scale(SPARK_SCATTER, 0.0F, 0.0F);
                        matrix_current_transform_direction_in_place(&way.x);
                        matrix_pop(1);
                        spark->velocity.x = way.x;
                        spark->velocity.z = way.z;
                    }
                    spark->bounces_left--;
                }
            }
        }
        if (spark->shown && draw) {
            falling_spark_draw(spark, i, stage);
        }
    }
    matrix_stack_pop();
    if (world_paused) {
        return;
    }
    for (unsigned int i = 0; i < SPARKS; i++) {
        FallingSpark *spark = &church_03_sparks[i];
        float size;
        Particle puff;
        if (spark->position.y > AIR_HEIGHT) {
            if (i % AIR_PUFF_ODDS != rand() % AIR_PUFF_ODDS) {
                continue;
            }
            particle_reset(&puff);
            size = AIR_PUFF_SIZE;
        } else {
            if (rand() % GROUND_PUFF_ODDS) {
                continue;
            }
            particle_reset(&puff);
            size = GROUND_PUFF_SIZE;
        }
        puff.size_floats[1] = size;
        puff.size_floats[0] = size;
        // @hack redundant: the size's z stored as particle_reset leaves it
        puff.size_floats[2] = 1.0F;
        puff.trail_count = 0;
        puff.life = PUFF_STEPS;
        puff.fall = -PUFF_RISE;
        puff.kind = EFFECT_RISING_PUFFS;
        puff.blend = BLEND_MODE_ALPHA;
        puff.color = color_pack(falling_spark_puff_color);
        puff.position.x = spark->position.x;
        puff.position.y = spark->position.y;
        puff.position.z = spark->position.z;
        puff.sets_states = 1;
        puff.tinted = 1;
        puff.model = fade_drag_particles->model;
        puff.meshes = fade_drag_particles->meshes;
        puff.mesh = fade_drag_particles->meshes->first;
        Vector spread = {0.0F, 0.0F, 0.0F, 1.0F};
        // @hack redundant: velocity stored as particle_reset leaves it
        puff.velocity.x = 0.0F;
        puff.velocity.y = 0.0F;
        puff.velocity.z = 0.0F;
        particle_emit(fade_drag_particles, &puff, &spread.x);
    }
}

// the keys of the signals that start and stop the wind
#define WIND_START_KEY 2
#define WIND_STOP_KEY 3

void church_wind_switch(short id)
{
    StageSignal *start = stage_signal_find(id, WIND_START_KEY);
    StageSignal *stop = stage_signal_find(id, WIND_STOP_KEY);
    if (start) {
        wind_start(&church_wind);
    }
    if (stop) {
        wind_start(NULL);
    }
}

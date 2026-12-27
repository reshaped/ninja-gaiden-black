// STG_RM_TMB02's falling wisps and STG_TOMB_14's scattered ones: one group
// steers and two are thrown up

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"

// the scattered wisps' groups, one after another in tomb_wisps. the second and
// the third are thrown up, and a pull slows their rise
#define STEERED_GROUP_WISPS 133
#define SECOND_GROUP_WISPS 33
#define THIRD_GROUP_WISPS 34
#define STEER_SPEED 0.15F
#define THROWN_ALPHA 0.7F

// a point that wisps steer toward
//
// @hack type: give the target its own struct instead of using Vector
struct WispTarget {
    float x;
    float y;
    float z;
    int pad_c;
};

// even indices spawn at the first point and odd indices at the second.
// w stores rotation about y in degrees
Vector rm_tomb_02_wisp_places[2] = {
#include "stage/set/tomb_wisps_steered/rm_tomb_02_wisp_places.inc"
};

#define RM_TOMB_02_WISPS 150

void rm_tomb_02_wisps_start(void)
{
    Wisp *wisp = tomb_wisps;
    for (int i = 0; i < RM_TOMB_02_WISPS; wisp++, i++) {
        wisp->position.x = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->position.y = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->position.z = random_fraction() * FALLING_WISP_PLACE_SPREAD -
                           FALLING_WISP_PLACE_SPREAD / 2;
        wisp->alpha = 0.99999F;
        // @hack redundant: zero velocity.x before the test. only the first arm
        // needs the zero
        wisp->velocity.x = 0.0F;
        if (i < STRAIGHT_WISPS) {
            wisp->velocity.y = -FALLING_WISP_STRAIGHT_FALL;
        } else {
            wisp->velocity.x = random_fraction() * FALLING_WISP_SIDE_SPREAD -
                               FALLING_WISP_SIDE_SPREAD / 2;
            wisp->velocity.y = random_fraction() * -0.08F - 0.07F;
        }
        float z = 0.04F;
        if (i & 1) {
            z = 0.06F;
        }
        wisp->velocity.z = z;
        wisp->frames_left = WISP_RESTING;
        wisp->frames = 0;
        wisp->size = 0.3F;
    }
}

// the scene_clock that sets the even wisps falling, and the odd ones
#define EVEN_START 50
#define ODD_START 70
#define RM_TOMB_02_FRAMES 40
#define RM_TOMB_02_FADE_FRAMES 20
#define RM_TOMB_02_ALPHA 0.3F
#define RM_TOMB_02_GROWTH 0.008F
// the scene_clock at which each place's nodes start to grow. their height grows
// evenly, and their width and depth by the square root
#define FIRST_PLACE_GROWS 50
#define SECOND_PLACE_GROWS 65
#define PLACE_GROW_STEPS 40
// only the first RM_TOMB_02_DRAWN wisps draw. the rest still move
#define RM_TOMB_02_DRAWN 100
// straight wisps use tomb_wisp_nodes. from SLOW_FROM onward use
// tomb_slow_wisp_nodes starting at SLOW_NODE. the intervening wisps use
// tomb_wisp_trail_nodes starting at TRAIL_NODE
#define SLOW_FROM 90
#define SLOW_NODE 16
#define TRAIL_NODE 45

void rm_tomb_02_wisps_draw(Stage *stage)
{
    Model *model = stage->model;
    unsigned short starts[2] = {EVEN_START, ODD_START};
    Vector first_scale;
    Vector second_scale;
    unsigned int clock = scene_clock;
    if (clock < FIRST_PLACE_GROWS) {
        first_scale.x = first_scale.y = first_scale.z = 0.0F;
    } else if (clock < FIRST_PLACE_GROWS + PLACE_GROW_STEPS) {
        float gone = clock - (float)FIRST_PLACE_GROWS;
        first_scale.y = FLOAT_QUOTIENT(gone, PLACE_GROW_STEPS);
        first_scale.x = first_scale.z =
            sqrtf(FLOAT_QUOTIENT(gone, PLACE_GROW_STEPS));
    } else {
        first_scale.x = first_scale.y = first_scale.z = 1.0F;
    }
    if (clock < SECOND_PLACE_GROWS) {
        second_scale.x = second_scale.y = second_scale.z = 0.0F;
    } else if (clock < SECOND_PLACE_GROWS + PLACE_GROW_STEPS) {
        float gone = clock - (float)SECOND_PLACE_GROWS;
        second_scale.y = FLOAT_QUOTIENT(gone, PLACE_GROW_STEPS);
        // @hack spelling: call sqrt instead of sqrtf, as above
        second_scale.x = second_scale.z =
            sqrt(FLOAT_QUOTIENT(gone, PLACE_GROW_STEPS));
    } else {
        second_scale.x = second_scale.y = second_scale.z = 1.0F;
    }
    Wisp *wisp;
    if (!world_paused) {
        wisp = tomb_wisps;
        unsigned int i = 0;
        while (i < RM_TOMB_02_WISPS) {
            if (clock == starts[i & 1]) {
                wisp->frames_left = RM_TOMB_02_FRAMES;
            }
            if (wisp->frames_left != WISP_RESTING) {
                wisp->position.x += wisp->velocity.x;
                wisp->position.y += wisp->velocity.y;
                wisp->position.z += wisp->velocity.z;
                float alpha;
                if (wisp->frames_left > RM_TOMB_02_FADE_FRAMES) {
                    alpha = RM_TOMB_02_ALPHA;
                } else {
                    alpha = (FLOAT_QUOTIENT(wisp->frames_left,
                                            (float)RM_TOMB_02_FADE_FRAMES)) *
                            RM_TOMB_02_ALPHA;
                }
                wisp->frames_left--;
                wisp->alpha = alpha;
                wisp->size += RM_TOMB_02_GROWTH;
                wisp->frames++;
            }
            if (wisp->frames_left == 0) {
                wisp->frames_left = WISP_RESTING;
            }
            wisp++;
            i++;
        }
    }
    matrix_stack_push();
    ModelNode *first_place_node = rm_tomb_02_place_nodes[0];
    matrix_load(&map_frames[map_frame_current].to_world);
    matrix_translate_xyz(rm_tomb_02_wisp_places[0].x,
                         rm_tomb_02_wisp_places[0].y,
                         rm_tomb_02_wisp_places[0].z);
    matrix_rotate_y_radians(radians_from_degrees(rm_tomb_02_wisp_places[0].w));
    matrix_scale_by(&first_scale.x);
    // @bug memory: a full matrix_pool leaves the node's matrix pointer null
    // here and below. node_mesh_queue dereferences it
    first_place_node->matrix = matrix_pool_add(&matrix_current);
    first_place_node->alpha = 1.0F;
    first_place_node->states = NULL;
    if (first_place_node->shown && first_place_node->animations) {
        texture_animations_tick(first_place_node->animations);
    }
    texture_animations_queue(&first_place_node->states,
                             first_place_node->animations);
    node_mesh_queue(model, first_place_node, DRAW_GROUP_FRAME);
    first_place_node = rm_tomb_02_place_nodes[1];
    rm_tomb_02_place_nodes[1]->matrix = matrix_pool_add(&matrix_current);
    first_place_node->alpha = 1.0F;
    first_place_node->states = NULL;
    if (first_place_node->shown && first_place_node->animations) {
        texture_animations_tick(first_place_node->animations);
    }
    texture_animations_queue(&first_place_node->states,
                             first_place_node->animations);
    node_mesh_queue(model, first_place_node, DRAW_GROUP_FRAME);
    // @hack redundant: i's address, taken for nothing
    unsigned int i;
    (void)&i;
    ModelNode *node = rm_tomb_02_place_nodes[2];
    matrix_load(&map_frames[map_frame_current].to_world);
    matrix_translate(&rm_tomb_02_wisp_places[1].x);
    matrix_rotate_y_radians(radians_from_degrees(rm_tomb_02_wisp_places[1].w));
    matrix_scale_by(&second_scale.x);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node->states = NULL;
    if (node->shown && node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
    node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    node = rm_tomb_02_place_nodes[3];
    rm_tomb_02_place_nodes[3]->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node->states = NULL;
    if (node->shown && node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
    node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    wisp = tomb_wisps;
    for (i = 0; i < RM_TOMB_02_DRAWN; wisp++, i++) {
        if (wisp->frames_left == WISP_RESTING) {
            continue;
        }
        if (i < STRAIGHT_WISPS) {
            node = tomb_wisp_nodes[i];
        } else if (i < SLOW_FROM) {
            node = tomb_wisp_trail_nodes[i + (TRAIL_NODE - STRAIGHT_WISPS)];
        } else {
            node = tomb_slow_wisp_nodes[i - (SLOW_FROM - SLOW_NODE)];
        }
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(rm_tomb_02_wisp_places[i & 1].x,
                             rm_tomb_02_wisp_places[i & 1].y,
                             rm_tomb_02_wisp_places[i & 1].z);
        // @hack spelling: place and turn the wisp in each arm instead of once
        // before the test
        if (i < STRAIGHT_WISPS) {
            matrix_rotate_y_radians(
                radians_from_degrees(rm_tomb_02_wisp_places[i & 1].w));
            matrix_translate(&wisp->position.x);
            int heading = angle_from_degrees_by_reciprocal(
                rm_tomb_02_wisp_places[i & 1].w);
            matrix_rotate_y(camera.angle_y - heading);
        } else {
            matrix_rotate_y_radians(
                radians_from_degrees(rm_tomb_02_wisp_places[i & 1].w));
            matrix_translate(&wisp->position.x);
            int heading = angle_from_degrees_by_reciprocal(
                rm_tomb_02_wisp_places[i & 1].w);
            matrix_rotate_y(camera.angle_y - heading);
            matrix_rotate_z(wisp->frames * WISP_ROLL_STEP);
            matrix_scale(wisp->size, wisp->size, 1.0F);
        }
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        node->states = NULL;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

#define AIM_SPREAD 3.0F

// have wisp head for the target of the first box that holds it, give or take
// half of AIM_SPREAD along each axis. in no box, it keeps its way
void wisp_steer(Wisp *wisp)
{
    WispTarget targets[3] = {
        {25.77F, -153.45F, 8.07F, 0},
        {25.12F, -153.26F, 14.78F, 0},
        {23.07F, -152.85F, 9.8F, 0},
    };
    // the last, of a negative size, ends the list
    TurnedBox boxes[4] = {
        {{27.44F, -157.61F, 14.01F},
         {6.09F, 8.13F, 2.99F},
         {0.0F, 5.23F, 0.0F}},
        {{25.04F, -157.61F, 6.55F}, {4.05F, 8.13F, 3.6F}, {0.0F, 0.0F, 0.0F}},
        {{23.42F, -157.61F, 13.81F}, {3.05F, 8.13F, 2.2F}, {0.0F, 0.0F, 0.0F}},
        {{0.0F, 0.0F, 0.0F}, {-1.0F, -1.0F, -1.0F}, {0.0F, 0.0F, 0.0F}},
    };
    Vector point;
    const float *from = &wisp->position.x;
    // @bug logic: position is already in map space. applying from_world
    // again shifts the box tests away from the visible wisp whenever the
    // map and world frames differ
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_invert_rigid();
    matrix_transform_point(&matrix_current, &point.x, from);
    matrix_pop(1);
    int i = 0;
    TurnedBox *box = boxes;
    while (box->size[0] >= 0.0F) {
        float angle_x = box->angles[0];
        float angle_y = box->angles[1];
        float angle_z = box->angles[2];
        Vector size;
        size.x = box->size[0];
        size.y = box->size[1];
        size.z = box->size[2];
        Vector offset;
        offset.x = point.x - box->corner[0];
        offset.y = point.y - box->corner[1];
        offset.z = point.z - box->corner[2];
        // @hack redundant: matrix_transform_direction doesn't read w
        offset.w = 1.0F;
        matrix_push_base();
        matrix_rotate_y(angle_from_degrees(angle_y));
        matrix_rotate_x(angle_from_degrees(angle_x));
        matrix_rotate_z(angle_from_degrees(angle_z));
        matrix_invert_rigid();
        Vector turned;
        matrix_transform_direction(&matrix_current, &turned.x, &offset.x);
        matrix_pop(1);
        // @bug logic: the far faces are tested by offset, where turned is
        // meant. so the first box, the only one with a turn, holds the wrong
        // points
        if (!(offset.x > size.x || 0.0F > turned.x || offset.y > size.y ||
              0.0F > turned.y || offset.z > size.z || 0.0F > turned.z)) {
            Vector aim;
            WispTarget *target = &targets[i];
            aim.x = target->x;
            aim.y = target->y;
            aim.z = target->z;
            aim.x += (random_fraction() - 0.5F) * AIM_SPREAD;
            aim.y += (random_fraction() - 0.5F) * AIM_SPREAD;
            aim.z += (random_fraction() - 0.5F) * AIM_SPREAD;
            aim.x -= wisp->position.x;
            aim.y -= wisp->position.y;
            aim.z -= wisp->position.z;
            vector_set_length(&wisp->velocity, &aim, STEER_SPEED);
            return;
        }
        i++;
        box++;
    }
}

#define SCATTERED_SIZE 4.0F
#define SCATTER_RISE 0.5F // the most a wisp starts above its group's place
#define STEERED_SPREAD 4.0F // of a steered wisp's place along x and z
#define STEERED_BACK 10.0F // the most it then moves back along its way
// a thrown wisp starts at one to two times this speed. its velocity along y is
// then scaled by up to THROW_Y_SCALE
#define THROW_SPEED_LEAST 0.1F
#define THROW_Y_SCALE 1.5F

void tomb_wisps_scatter(void)
{
    Wisp *wisp;
    int i;
    {
        Vector from = {35.52F, -155.0F, 6.24F};
        Vector to = {30.1F, -153.7F, 14.61F};
        wisp = tomb_wisps;
        float dx = to.x - from.x;
        float dy = to.y - from.y;
        float dz = to.z - from.z;
        for (i = 0; i < STEERED_GROUP_WISPS; i++, wisp++) {
            // @hack spelling: copy the starting position here and below, then
            // add random offsets. random_around can give x and z directly
            wisp->position.x = from.x;
            wisp->position.y = from.y;
            wisp->position.z = from.z;
            wisp->position.x += (random_fraction() - 0.5F) * STEERED_SPREAD;
            wisp->position.y += random_fraction() * SCATTER_RISE;
            wisp->position.z += (random_fraction() - 0.5F) * STEERED_SPREAD;
            wisp->velocity.x = dx;
            wisp->velocity.y = dy;
            wisp->velocity.z = dz;
            vector_set_length(&wisp->velocity, &wisp->velocity, STEER_SPEED);
            Vector back;
            vector_set_length(&back, &wisp->velocity,
                              random_fraction() * -STEERED_BACK);
            vector_add(&wisp->position, &wisp->position, &back);
            wisp->alpha = 0.99999F;
            wisp->frames_left = WISP_RESTING;
            wisp->frames = rand() % 255;
            wisp->size = SCATTERED_SIZE;
        }
    }
    {
        Vector from = {29.02F, -153.59F, 13.14F};
        Vector to = {27.37F, -151.71F, 11.17F};
        float dx = to.x - from.x;
        float dy = to.y - from.y;
        float dz = to.z - from.z;
        for (i = 0; i < SECOND_GROUP_WISPS; i++, wisp++) {
            wisp->position.x = from.x;
            wisp->position.y = from.y;
            wisp->position.z = from.z;
            wisp->position.x += random_fraction() - 0.5F;
            wisp->position.y += random_fraction() * SCATTER_RISE;
            wisp->position.z += random_fraction() - 0.5F;
            wisp->velocity.x = dx;
            wisp->velocity.y = dy;
            wisp->velocity.z = dz;
            vector_set_length(&wisp->velocity, &wisp->velocity,
                              (random_fraction() + 1.0F) * THROW_SPEED_LEAST);
            wisp->velocity.y =
                (random_fraction() * THROW_Y_SCALE) * wisp->velocity.y;
            wisp->alpha = THROWN_ALPHA;
            wisp->frames_left = WISP_RESTING;
            wisp->frames = 0;
            wisp->size = SCATTERED_SIZE;
        }
    }
    {
        Vector from = {27.06F, -153.37F, 10.61F};
        Vector to = {26.36F, -151.74F, 12.48F};
        float dx = to.x - from.x;
        float dy = to.y - from.y;
        float dz = to.z - from.z;
        for (i = 0; i < THIRD_GROUP_WISPS; i++, wisp++) {
            wisp->position.x = from.x;
            wisp->position.y = from.y;
            wisp->position.z = from.z;
            wisp->position.x += random_fraction() - 0.5F;
            wisp->position.y += random_fraction() * SCATTER_RISE;
            wisp->position.z += random_fraction() - 0.5F;
            wisp->velocity.x = dx;
            wisp->velocity.y = dy;
            wisp->velocity.z = dz;
            vector_set_length(&wisp->velocity, &wisp->velocity,
                              (random_fraction() + 1.0F) * THROW_SPEED_LEAST);
            wisp->velocity.y =
                (random_fraction() * THROW_Y_SCALE) * wisp->velocity.y;
            wisp->alpha = THROWN_ALPHA;
            wisp->frames_left = WISP_RESTING;
            wisp->frames = 0;
            wisp->size = SCATTERED_SIZE;
        }
    }
}

// the steered wisps move for STEERED_GROUP_FRAMES, which run past
// TOMB_14_SCATTER_END, and then for STEERED_GROUP_REPEAT over and over
#define STEERED_GROUP_START 0x2da
#define STEERED_GROUP_FRAMES 250
#define STEERED_GROUP_REPEAT 60
#define STEERED_GROUP_ALPHA 0.5F
// the wisps of a thrown group start over THROW_STAGGER steps, by their index. a
// wisp's frames_left ends by wrapping from 0 to WISP_RESTING
#define SECOND_GROUP_START 0x312
#define THIRD_GROUP_START 0x337
#define THROW_STAGGER 10
#define THROWN_FRAMES 30
#define THROWN_PULL 0.003F // what velocity along y loses at each frame
// the angle a scattered wisp rolls by each frame
#define SCATTERED_ROLL_STEP (ANGLE_TURN / 8)

void tomb_wisps_scattered_draw(Stage *stage)
{
    Model *model = stage->model;
    if (scene_clock > TOMB_14_SCATTER_END) {
        return;
    }
    Wisp *wisp;
    unsigned int i;
    if (!world_paused) {
        wisp = tomb_wisps;
        for (int n = STEERED_GROUP_WISPS; n; n--, wisp++) {
            if (wisp->frames_left == WISP_RESTING &&
                scene_clock == STEERED_GROUP_START) {
                wisp->frames_left = STEERED_GROUP_FRAMES;
            }
            wisp_steer(wisp);
            if (wisp->frames_left != WISP_RESTING) {
                wisp->position.x += wisp->velocity.x;
                wisp->position.y += wisp->velocity.y;
                wisp->position.z += wisp->velocity.z;
                if (--wisp->frames_left == 0) {
                    wisp->frames_left = STEERED_GROUP_REPEAT;
                }
                wisp->alpha = STEERED_GROUP_ALPHA;
                // @hack redundant: handle the wrap from 0xff to 0 explicitly
                // here and below. frames++ already wraps
                if (wisp->frames != 0xff) {
                    wisp->frames++;
                } else {
                    wisp->frames = 0;
                }
            }
        }
        unsigned int clock = scene_clock;
        for (i = STEERED_GROUP_WISPS;
             i < STEERED_GROUP_WISPS + SECOND_GROUP_WISPS; wisp++, i++) {
            if (wisp->frames_left == WISP_RESTING &&
                clock == i % THROW_STAGGER + SECOND_GROUP_START) {
                wisp->frames_left = THROWN_FRAMES;
            }
            if (wisp->frames_left != WISP_RESTING) {
                wisp->position.x += wisp->velocity.x;
                wisp->position.y += wisp->velocity.y;
                wisp->position.z += wisp->velocity.z;
                wisp->velocity.y -= THROWN_PULL;
                wisp->alpha =
                    wisp->frames_left * (THROWN_ALPHA / THROWN_FRAMES);
                if (wisp->frames != 0xff) {
                    wisp->frames++;
                } else {
                    wisp->frames = 0;
                }
                wisp->frames_left--;
            }
        }
        for (i = STEERED_GROUP_WISPS + SECOND_GROUP_WISPS; i < TOMB_WISPS;
             wisp++, i++) {
            if (wisp->frames_left == WISP_RESTING &&
                clock == i % THROW_STAGGER + THIRD_GROUP_START) {
                wisp->frames_left = THROWN_FRAMES;
            }
            if (wisp->frames_left != WISP_RESTING) {
                wisp->position.x += wisp->velocity.x;
                wisp->position.y += wisp->velocity.y;
                wisp->position.z += wisp->velocity.z;
                wisp->velocity.y -= THROWN_PULL;
                wisp->alpha =
                    wisp->frames_left * (THROWN_ALPHA / THROWN_FRAMES);
                if (wisp->frames != 0xff) {
                    wisp->frames++;
                } else {
                    wisp->frames = 0;
                }
                wisp->frames_left--;
            }
        }
    }
    wisp = tomb_wisps;
    for (i = 0; i < TOMB_WISPS; i++, wisp++) {
        if (wisp->frames_left == WISP_RESTING) {
            continue;
        }
        ModelNode *node = i < STEERED_GROUP_WISPS
                              ? tomb_wisp_nodes[i]
                              : tomb_wisp_trail_nodes[i - STEERED_GROUP_WISPS];
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate(&wisp->position.x);
        matrix_rotate_y(camera.angle_y);
        {
            float s, c;
            sin_cos_single(ANGLE_RADIANS(wisp->frames * SCATTERED_ROLL_STEP),
                           &s, &c);
            rows_rotate(&matrix_current.m[MATRIX_ROW_X],
                        &matrix_current.m[MATRIX_ROW_Y], s, c);
        }
        matrix_scale(wisp->size, wisp->size, 1.0F);
        // @bug memory: a full matrix pool passes a null matrix to
        // node_mesh_queue
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = wisp->alpha;
        node->states = NULL;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
}

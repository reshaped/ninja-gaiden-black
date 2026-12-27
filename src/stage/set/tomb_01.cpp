// STG_TOMB_01's camera waves, and the shards that the ITEM_TM_STONE throws up
// from the ground

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "camera/rig.h"
#include "camera/view.h"
#include "collision/probe.h"
#include "game/frame.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define SHARDS 120
#define SHARD_START_SIZE 0.3F
#define SHARD_START_ALPHA 0.2F
#define SHARD_FADE_IN_STEPS 20
// a shard turns by up to half this either way at each step
#define SHARD_TURN_SPEED (HALF_TURN_RADIANS / 18)
#define SHARD_THROW_SPEED 0.15F // per step
// a shard nearer the stone's tip than this is pushed away
#define TIP_CLEARANCE 2.5F
// the mesh a shard's node is taken with. its first draw changes it
#define SHARD_NODE_MESH 8

// each shard uses the node at the same index in tomb_01_shard_nodes
struct Shard {
    Vector position;
    Vector velocity; // added to position at each step, times frame_step
    int used; // nonzero from its throw until it has shown its last mesh
    short mesh_steps_left; // until its next mesh
    unsigned char fade_in_steps_left;
    unsigned char mesh_index; // into tomb_01_shard_meshes
    float size; // its scale across x and y
    float alpha;
    float turn; // about z, in radians
    float turn_speed; // added to turn at each step
    char pad_38[8];
};

// the meshes a shard takes in turn. it starts at one of the first
// SHARD_FIRST_MESHES, and is spent after the last
#define SHARD_MESHES 21
#define SHARD_FIRST_MESHES 10U
#define SHARD_MESH_STEPS 2
extern const unsigned int tomb_01_shard_meshes[SHARD_MESHES] = {
#include "stage/set/tomb_01/tomb_01_shard_meshes.inc"
};

extern const float unread_shard_factors[8] = {
#include "stage/set/tomb_01/unread_shard_factors.inc"
};

Shard tomb_01_shards[SHARDS];

ModelNode *tomb_01_shard_nodes[SHARDS];

void shard_move(Shard *shard, const Vector *tip, const Vector *motion);
void shard_throw(Shard *shard, const Vector *tip, const Vector *motion,
                 const Vector *ground);
void shard_throw_along(Shard *shard, const Vector *motion, const Vector *tip);
void tomb_01_shards_draw(Stage *stage);

Unit *tomb_tm_stone_find(void)
{
    unsigned int i;
    Unit *unit = units;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_ITEM && unit->kind == ITEM_TM_STONE) {
            break;
        }
    }
    if (i == UNITS) {
        unit = NULL;
    }
    return unit;
}

void tomb_01_shards_start(Model *model)
{
    Shard *shard = tomb_01_shards;
    ModelNode **node = tomb_01_shard_nodes;
    for (unsigned int i = 0; i < SHARDS; i++, shard++, node++) {
        shard->used = 0;
        shard->mesh_steps_left = 0;
        shard->mesh_index = 0;
        // @bug memory: node_slot_change dereferences null after a failed
        // allocation
        node_slot_take(model, node, SHARD_NODE_MESH);
    }
}

// how far below the tip and to each side of its motion the ground is sought
#define TIP_REACH 2.7F
#define SHARD_GROWTH 0.2F // per step, until the shard is spent
#define SHARD_FADE_IN 0.04F // per step, for SHARD_FADE_IN_STEPS

void tomb_01_shards_step(Stage *stage)
{
    if (!world_paused) {
        Vector tip;
        vector_copy3(&tip, &tomb_01_tm_stone->points[0]);
        Vector motion;
        vector_subtract(&motion, &tip, &tomb_01_tip_previous);
        Vector ground;
        unsigned char grounded;
        {
            Vector below;
            vector_copy3(&below, &tip);
            below.y -= TIP_REACH;
            grounded = probe_segment_stage(NULL, &tip.x, &below.x, &ground,
                                           NULL, NULL, NULL);
        }
        // the side probes end level with the tip, square to its motion
        Vector side_ends[2];
        vector_cross_inline(&side_ends[0], &motion, &axis_y);
        vector_set_length(&side_ends[0], &side_ends[0], TIP_REACH);
        vector_scale(&side_ends[1], &side_ends[0], -1.0F);
        vector_add(&side_ends[0], &side_ends[0], &tip);
        vector_add(&side_ends[1], &side_ends[1], &tip);
        Vector side_grounds[2];
        unsigned char side_grounded[2];
        side_grounded[0] = probe_segment_stage(
            NULL, &tip.x, &side_ends[0].x, &side_grounds[0], NULL, NULL, NULL);
        side_grounded[1] = probe_segment_stage(
            NULL, &tip.x, &side_ends[1].x, &side_grounds[1], NULL, NULL, NULL);
        Shard *shard = tomb_01_shards;
        for (int i = 0; i < SHARDS; i++, shard++) {
            if (shard->used) {
                shard_move(shard, &tip, &motion);
                shard->turn += shard->turn_speed;
                shard->size += SHARD_GROWTH;
                if (shard->fade_in_steps_left > 0) {
                    shard->fade_in_steps_left--;
                    shard->alpha += SHARD_FADE_IN;
                }
                if (--shard->mesh_steps_left == 0) {
                    shard->mesh_steps_left = SHARD_MESH_STEPS;
                    shard->mesh_index++;
                }
                if (shard->mesh_index >= SHARD_MESHES) {
                    shard->used = 0;
                }
            } else if (grounded) {
                // one in four shards follows the motion. the rest start where a
                // probe hit the ground
                if (rand() & 3) {
                    int pick = rand() & 3;
                    if (side_grounded[0] && pick == 0) {
                        shard_throw(shard, &tip, &motion, &side_grounds[0]);
                    } else if (side_grounded[1] && pick == 1) {
                        shard_throw(shard, &tip, &motion, &side_grounds[1]);
                    } else {
                        shard_throw(shard, &tip, &motion, &ground);
                    }
                } else {
                    shard_throw_along(shard, &motion, &tip);
                }
            }
        }
        vector_copy3(&tomb_01_tip_previous, &tip);
    }
    tomb_01_shards_draw(stage);
}

#define SHARD_RISE 0.005F
#define SHARD_VELOCITY_KEPT 0.9F
// push a shard away from the tip by this multiple of its clearance deficit
#define TIP_PUSH 1.5F

// the tip carries along the shards ahead of it
void shard_move(Shard *shard, const Vector *tip, const Vector *motion)
{
    Vector offset;
    vector_subtract(&offset, &shard->position, tip);
    if (vector_dot_inline(&offset, motion) > 0.0F) {
        vector_add(&shard->position, &shard->position, motion);
    }
    shard->position.x += shard->velocity.x * frame_step;
    shard->position.y += shard->velocity.y * frame_step;
    shard->position.z += shard->velocity.z * frame_step;
    shard->velocity.y += SHARD_RISE;
    vector_scale(&shard->velocity, &shard->velocity, SHARD_VELOCITY_KEPT);
    float distance = vector_distance(&shard->position, tip);
    if (distance < TIP_CLEARANCE) {
        Vector push;
        vector_subtract(&push, &shard->position, tip);
        vector_set_length(&push, &push, (TIP_CLEARANCE - distance) * TIP_PUSH);
        vector_add(&shard->position, &shard->position, &push);
    }
}

// throw shard from a random offset from the ground, along that same offset, at
// half to full speed
void shard_throw(Shard *shard, const Vector *tip, const Vector *motion,
                 const Vector *ground)
{
    shard->used = 1;
    shard->mesh_steps_left = SHARD_MESH_STEPS;
    shard->mesh_index = rand() % SHARD_FIRST_MESHES;
    Vector ways[3];
    vector_subtract(&ways[0], ground, tip);
    vector_set_length(&ways[1], motion, random_fraction() - 0.3F);
    vector_cross_inline(&ways[2], motion, &ways[0]);
    vector_set_length(&ways[2], &ways[2], random_fraction() - 0.5F);
    vector_add(&shard->velocity, &ways[1], &ways[2]);
    vector_add(&shard->position, &shard->velocity, ground);
    vector_set_length(&shard->velocity, &shard->velocity,
                      ((random_fraction() + 1.0F) * 0.5F) * SHARD_THROW_SPEED);
    shard->size = SHARD_START_SIZE;
    shard->alpha = SHARD_START_ALPHA;
    shard->fade_in_steps_left = SHARD_FADE_IN_STEPS;
    shard->turn = random_fraction() * HALF_TURN_RADIANS;
    shard->turn_speed = (random_fraction() - 0.5F) * SHARD_TURN_SPEED;
}

// the most a shard thrown along the motion strays from it, in radians
#define ALONG_SPREAD (HALF_TURN_RADIANS / 6)

// throw shard about the motion at full speed, from the edge of TIP_CLEARANCE
void shard_throw_along(Shard *shard, const Vector *motion, const Vector *tip)
{
    shard->used = 1;
    shard->mesh_steps_left = SHARD_MESH_STEPS;
    shard->mesh_index = rand() % SHARD_FIRST_MESHES;
    // turn the random direction from the y axis toward the motion
    Vector axis;
    vector_cross_inline(&axis, &axis_y, motion);
    // @bug logic: zero or vertical motion leaves the shard in use with the
    // position, velocity, size, alpha and turn from its previous flight
    if (vector_dot_inline(&axis, &axis) == 0.0F) {
        return;
    }
    vector_normalize(&axis, &axis);
    Vector way;
    vector_random_about_y(&way, ALONG_SPREAD);
    Vector forward;
    vector_normalize(&forward, motion);
    matrix_push_base();
    matrix_rotate_axis_inline(&axis.x, vector_angle_units(&axis_y, &forward));
    matrix_current_transform_direction_in_place(&way.x);
    matrix_pop(1);
    vector_scale(&shard->position, &way, TIP_CLEARANCE);
    vector_add(&shard->position, &shard->position, tip);
    vector_scale(&shard->velocity, &way, SHARD_THROW_SPEED);
    shard->size = SHARD_START_SIZE;
    shard->alpha = SHARD_START_ALPHA;
    shard->fade_in_steps_left = SHARD_FADE_IN_STEPS;
    shard->turn = random_fraction() * HALF_TURN_RADIANS;
    shard->turn_speed = (random_fraction() - 0.5F) * SHARD_TURN_SPEED;
}

void tomb_01_shards_draw(Stage *stage)
{
    ModelNode **node = tomb_01_shard_nodes;
    matrix_stack_push();
    Shard *shard = tomb_01_shards;
    for (unsigned int i = 0; i < SHARDS; i++, shard++, node++) {
        if (!shard->used) {
            continue;
        }
        matrix_load_base();
        float z = shard->position.z;
        float y = shard->position.y;
        float x = shard->position.x;
        float offset = matrix_current.m[0] * x;
        offset += matrix_current.m[8] * z;
        offset += matrix_current.m[4] * y;
        matrix_current.m[12] += offset;
        offset = matrix_current.m[1] * x;
        offset += matrix_current.m[9] * z;
        offset += matrix_current.m[5] * y;
        matrix_current.m[13] += offset;
        offset = matrix_current.m[2] * x;
        offset += matrix_current.m[6] * y;
        offset += matrix_current.m[10] * z;
        matrix_current.m[14] += offset;
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_z_radians(shard->turn);
        matrix_scale(shard->size, shard->size, 1.0F);
        node_slot_change(stage->model, node,
                         tomb_01_shard_meshes[shard->mesh_index]);
        (*node)->states = NULL;
        (*node)->alpha = shard->alpha;
        // @bug memory: a full matrix pool passes a null matrix to
        // node_mesh_queue
        (*node)->matrix = matrix_pool_add(&matrix_current);
        if (!world_paused) {
            stage_node_light(stage, *node);
        }
        node_mesh_queue(stage->model, *node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

void vector_random_about_y(Vector *to, float spread)
{
    float turn = random_fraction() * TURN_RADIANS;
    float tilt = random_fraction() * spread;
    to->x = cos(turn) * sin(tilt);
    to->y = cos(tilt);
    to->z = sin(turn) * sin(tilt);
}

#define WAVES_START_KEY 7
#define WAVES_STOP_KEY 8
// the waves are set again every WAVES_RESET_STEPS steps of the start signal, to
// die away over WAVES_SECONDS. the scale they start at grows from 0 to
// WAVES_SCALE from step WAVES_GROW_FROM to step WAVES_GROW_TO
#define WAVES_RESET_STEPS 20
#define WAVES_SECONDS 5
#define WAVES_GROW_FROM 120
#define WAVES_GROW_TO 240
#define WAVES_SCALE 5.0F
#define WAVES_PERIOD 6
#define WAVES_AMPLITUDE 0.05F
// above CameraWaveSettings.jitter's 0 to 1, so that a cycle can turn over
#define WAVES_JITTER 3.0F

void tomb_01_camera_waves_step(void)
{
    StageSignal *start = stage_signal_find(STG_TOMB_01, WAVES_START_KEY);
    StageSignal *stop = stage_signal_find(STG_TOMB_01, WAVES_STOP_KEY);
    if (start) {
        // @hack type: reads the signal steps as unsigned, though
        // StageSignal.steps is an int
        unsigned int steps = start->steps;
        if (steps % WAVES_RESET_STEPS == 0) {
            Unit *stone = units;
            unsigned int i;
            for (i = 0; i < UNITS; i++, stone++) {
                if (stone->family == UNIT_ITEM &&
                    stone->kind == ITEM_TM_STONE) {
                    break;
                }
            }
            CameraWaveSettings waves;
            memset(&waves, 0, sizeof(waves));
            if (i == UNITS) {
                // @hack redundant: origin.w stored as the memset leaves it
                waves.origin.w = 0.0F;
            } else {
                vector_copy3(&waves.origin, &stone->points[0]);
                waves.origin.w = 1.0F;
            }
            waves.mask = 1 << CAMERA_WAVE_TARGET_UP | 1 << CAMERA_WAVE_EYE_UP;
            waves.period = WAVES_PERIOD;
            waves.steps = steps_per_second * WAVES_SECONDS;
            waves.amplitude = WAVES_AMPLITUDE;
            if (steps < WAVES_GROW_FROM) {
                // @hack redundant: two stores of the 0 that memset left
                waves.scale_from = 0.0F;
                waves.jitter = 0.0F;
            } else {
                if (steps < WAVES_GROW_TO) {
                    waves.scale_from = FLOAT_QUOTIENT(
                        (steps - WAVES_GROW_FROM),
                        ((WAVES_GROW_TO - WAVES_GROW_FROM) / WAVES_SCALE));
                } else {
                    waves.scale_from = WAVES_SCALE;
                }
                waves.jitter = WAVES_JITTER;
            }
            // @hack redundant: scale_to stored as the memset leaves it
            waves.scale_to = 0.0F;
            camera_rig_waves_set(camera_system.current, &waves);
        }
    }
    if (stop && stop->steps == 1) {
        camera_rig_waves_set(camera_system.current, NULL);
    }
}

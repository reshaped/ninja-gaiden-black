// the church stages' room nodes, orbiting rings and proximity fades

#include <d3d8types.h>
#include <math.h>
#include <stddef.h>
#include "game/play.h"
#include "lighting/fog.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "stage/set/church.h"
#include "stage/set/place.h"
#include "stage/set/tailon_a.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

PassStates *church_04_fog_queue(PassStates *list);
void church_04_fog_begin(int argument);
void church_04_fog_end(int argument);
// @hack spelling: matrix_rotate_y could replace this rotation, which holds -s
// before the reads
static inline void ring_rotate_y(Matrix *matrix, int angle)
{
    float radians = ANGLE_RADIANS(angle);
    float c = cosf(radians);
    float s = sinf(radians);
    float negative = -s;
    float x = matrix->m[8];
    float y = matrix->m[9];
    float z = matrix->m[10];
    matrix->m[8] = matrix->m[0] * s + x * c;
    matrix->m[9] = matrix->m[1] * s + y * c;
    matrix->m[10] = matrix->m[2] * s + z * c;
    matrix->m[0] = negative * x + matrix->m[0] * c;
    matrix->m[1] = negative * y + matrix->m[1] * c;
    matrix->m[2] = negative * z + matrix->m[2] * c;
}

// blend the rings' fog color from far's at level 0 to near's at
// PROXIMITY_LEVEL_FULL. nothing reads the other fields of the two
Fog church_04_fog_far = {
#include "stage/set/church_nodes/church_04_fog_far.inc"
};

Fog church_04_fog_near = {
#include "stage/set/church_nodes/church_04_fog_near.inc"
};

ModelNode *church_04_ring_mesh_17_nodes[ORBITERS];

// the fog in force before a ring's mesh is drawn, to put back after it
Fog church_04_fog_saved;

ModelNode *church_04_ring_mesh_1_nodes[ORBITERS];

ModelNode *church_04_ring_mesh_0_nodes[ORBITERS];

TurnedPlace church_04_ring_places[ORBITERS];

// counts the rings' draws while the world runs. it turns them
int church_04_ring_frame = 0;

void church_04_rings_start(Stage *stage)
{
    for (unsigned int i = 0; i < ORBITERS; i++) {
        node_slot_take(stage->model, &church_04_ring_mesh_17_nodes[i], 0x17);
        node_slot_take(stage->model, &church_04_ring_mesh_0_nodes[i], 0);
        node_slot_take(stage->model, &church_04_ring_mesh_1_nodes[i], 1);
    }
    model_file_mesh(stage->model->file, 0x17)->unk_10 = 0;
    model_file_mesh(stage->model->file, 0)->unk_10 = 0;
    model_file_mesh(stage->model->file, 1)->unk_10 = 0;
    church_04_ring_frame = 0;
}

// mesh 0x17's nodes turn to follow the orbit. those of meshes 0 and 1 spin
void church_04_rings_draw(Stage *stage)
{
    if (scene_current != SCENE_NONE ||
        saved_game.event_flags[ORBITERS_HIDDEN_FLAG]) {
        return;
    }
    int angle = church_04_ring_frame * ORBIT_STEP;
    // @hack redundant: turn repeats the multiplication. it could be
    // (short)angle
    short turn = church_04_ring_frame * ORBIT_STEP;
    float radians = angle_radians(angle & (ANGLE_TURN - 1));
    church_04_ring_places[0].position.x = cosf(radians) * ORBIT_X;
    church_04_ring_places[0].position.y = ORBITER_HEIGHT;
    church_04_ring_places[0].position.z = sinf(radians) * ORBIT_Z;
    church_04_ring_places[0].degrees = turn * (TURN_DEGREES / ANGLE_TURN);
    radians = angle_radians((angle + ORBITERS_APART) & (ANGLE_TURN - 1));
    church_04_ring_places[1].position.x = cosf(radians) * ORBIT_X;
    church_04_ring_places[1].position.y = ORBITER_HEIGHT + ORBITER_HEIGHT_STEP;
    church_04_ring_places[1].position.z = sinf(radians) * ORBIT_Z;
    church_04_ring_places[1].degrees =
        (short)(turn + ORBITERS_APART) * (TURN_DEGREES / ANGLE_TURN);
    radians = angle_radians((angle + 2 * ORBITERS_APART) & (ANGLE_TURN - 1));
    church_04_ring_places[2].position.x = cosf(radians) * ORBIT_X;
    church_04_ring_places[2].position.y =
        ORBITER_HEIGHT + 2 * ORBITER_HEIGHT_STEP;
    church_04_ring_places[2].position.z = sinf(radians) * ORBIT_Z;
    church_04_ring_places[2].degrees =
        (short)(turn + 2 * ORBITERS_APART) * (TURN_DEGREES / ANGLE_TURN);
    matrix_stack_push();
    for (unsigned int i = 0; i < ORBITERS; i++) {
        matrix_load_base();
        matrix_translate(&church_04_ring_places[i].position.x);
        matrix_rotate_y(
            angle_from_degrees_negated(church_04_ring_places[i].degrees));
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        church_04_ring_mesh_17_nodes[i]->matrix =
            matrix_pool_add(&matrix_current);
        church_04_ring_mesh_17_nodes[i]->alpha = 1.0F;
        church_04_ring_mesh_17_nodes[i]->states = church_04_fog_queue(NULL);
        if (!world_paused) {
            stage_node_light(stage, church_04_ring_mesh_17_nodes[i]);
        }
        node_mesh_queue(stage->model, church_04_ring_mesh_17_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    for (unsigned int i = 0; i < ORBITERS; i++) {
        matrix_load_base();
        matrix_translate(&church_04_ring_places[i].position.x);
        matrix_rotate_y((church_04_ring_frame * SPIN_STEP) & (ANGLE_TURN - 1));
        church_04_ring_mesh_0_nodes[i]->matrix =
            matrix_pool_add(&matrix_current);
        church_04_ring_mesh_0_nodes[i]->alpha = 1.0F;
        church_04_ring_mesh_0_nodes[i]->states = church_04_fog_queue(NULL);
        if (!world_paused) {
            stage_node_light(stage, church_04_ring_mesh_0_nodes[i]);
        }
        node_mesh_queue(stage->model, church_04_ring_mesh_0_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    for (unsigned int i = 0; i < ORBITERS; i++) {
        matrix_load_base();
        matrix_translate(&church_04_ring_places[i].position.x);
        ring_rotate_y(&matrix_current,
                      (church_04_ring_frame * SPIN_STEP) & (ANGLE_TURN - 1));
        church_04_ring_mesh_1_nodes[i]->matrix =
            matrix_pool_add(&matrix_current);
        church_04_ring_mesh_1_nodes[i]->alpha = 1.0F;
        church_04_ring_mesh_1_nodes[i]->states = church_04_fog_queue(NULL);
        if (!world_paused) {
            stage_node_light(stage, church_04_ring_mesh_1_nodes[i]);
        }
        node_mesh_queue(stage->model, church_04_ring_mesh_1_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        church_04_ring_frame++;
    }
}

// apply the rings' fog while drawing the mesh. store the returned list head in
// the node's states. if either pool is full, the fog stays unchanged
PassStates *church_04_fog_queue(PassStates *list)
{
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return list;
    }
    // @bug memory: the test reserves room for only one of two commands. with
    // one slot left the second overwrites the first PassStates and the count
    // exceeds STATE_COMMANDS
    StateCommand *command = state_command_next();
    if (!command) {
        return list;
    }
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(church_04_fog_begin);
    command->second = 0;
    command->next = states->before;
    states->before = command;
    command++;
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(church_04_fog_end);
    command->second = 0;
    command->next = states->after;
    states->after = command;
    // @hack spelling: state_command_count is computed from the command's
    // address, not with state_command_count += 2
    command++;
    state_command_count = command - state_commands;
    return list;
}

#define RINGS_FOG_START 60.0F
#define RINGS_FOG_END 230.0F

void church_04_fog_begin(int argument)
{
    // @bug uninitialized: fog_apply sends the previous stack contents as fog
    // alpha and density
#ifdef NGB_ARM64
    Fog fog = {}; // a linear fog uses neither
#else
    Fog fog;
#endif
    church_04_fog_saved = fog_state.current;
    float far_share =
        1.0F - saved_game.proximity_level * (1.0F / PROXIMITY_LEVEL_FULL);
    fog.color[0] = lerp_weighted(church_04_fog_near.color[0],
                                 church_04_fog_far.color[0], far_share);
    fog.color[1] = lerp_weighted(church_04_fog_near.color[1],
                                 church_04_fog_far.color[1], far_share);
    fog.color[2] = lerp_weighted(church_04_fog_near.color[2],
                                 church_04_fog_far.color[2], far_share);
    fog.mode = D3DFOG_LINEAR;
    fog.start = RINGS_FOG_START;
    fog.end = RINGS_FOG_END;
    fog_state.current = fog;
    fog_set(&fog_state.current);
    fog_apply();
}

void church_04_fog_end(int argument)
{
    fog_state.current = church_04_fog_saved;
    fog_set(&fog_state.current);
    fog_apply();
}

// the proximity levels below which church_04_proximity_low_node is drawn,
// and above which church_04_proximity_high_node is
#define LOW_LEVEL (PROXIMITY_LEVEL_FULL / 3)
#define HIGH_LEVEL (2 * PROXIMITY_LEVEL_FULL / 3)

void church_04_proximity_nodes_draw(Stage *stage)
{
    // @hack redundant: a push and pop around each copy, where matrix_pool_add
    // could take to_world directly
    matrix_stack_push();
    ModelNode *node = church_04_proximity_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    // @bug memory: a failed allocation leaves a null node here. if the matrix
    // pool fills, node_mesh_queue dereferences a null matrix
    node->states = tailon_a_proximity_fade_queue(NULL);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    matrix_pop(1);
    if (saved_game.proximity_level < LOW_LEVEL) {
        matrix_stack_push();
        ModelNode *low = church_04_proximity_low_node;
        matrix_load(&map_frames[map_frame_current].to_world);
        low->matrix = matrix_pool_add(&matrix_current);
        low->alpha = 1.0F - saved_game.proximity_level * (1.0F / LOW_LEVEL);
        node_mesh_queue(stage->model, low, DRAW_GROUP_FRAME);
        matrix_pop(1);
    } else if (saved_game.proximity_level > HIGH_LEVEL) {
        matrix_stack_push();
        ModelNode *high = church_04_proximity_high_node;
        matrix_load(&map_frames[map_frame_current].to_world);
        high->matrix = matrix_pool_add(&matrix_current);
        high->alpha = (saved_game.proximity_level - HIGH_LEVEL) *
                      (1.0F / (PROXIMITY_LEVEL_FULL - HIGH_LEVEL));
        node_mesh_queue(stage->model, high, DRAW_GROUP_FRAME);
        matrix_pop(1);
    }
}

void church_03_nodes_draw(Stage *stage)
{
    Unit *unit = units;
    unsigned int i;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_ARUMA) {
            break;
        }
    }
    ModelNode *node =
        i == UNITS ? church_03_node_without_aruma : church_03_node_with_aruma;
    // @hack redundant: a push, load and pop around the pool add.
    // matrix_pool_add could take to_world directly
    matrix_stack_push();
    matrix_load(&map_frames[map_frame_current].to_world);
    // @bug memory: a failed allocation leaves a null node here. if the matrix
    // pool fills, node_mesh_queue dereferences a null matrix
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    if (!world_paused) {
        stage_node_light(stage, node);
    }
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    matrix_stack_pop();
}

void church_05_node_draw(Stage *stage)
{
    // @hack redundant: a pool add of to_world needs no push or pop around it
    matrix_stack_push();
    ModelNode *node = church_05_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    // @bug memory: a failed allocation leaves a null node here. if the matrix
    // pool fills, node_mesh_queue dereferences a null matrix
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    if (!world_paused) {
        if (node->animations) {
            texture_animations_tick(node->animations);
        }
        texture_animations_queue(&node->states, node->animations);
    }
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    matrix_pop(1);
}

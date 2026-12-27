// the nodes that the STG_TLNB_ stages draw by room and by scene, with
// STG_TLNB_02's flakes and STG_TLNB_98's orbiters

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/water.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/reflector.h"
#include "render/shader.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/place.h"
#include "stage/set/room_node.h"
#include "stage/set/tailon_a.h"
#include "stage/set/tailon_b.h"
#include "stage/stage.h"
#include "unit/unit.h"

#define RING_FLAKES 20
#define SPINNING_FLAKES 90
#define RISING_FLAKES 20

// a flake waits out its delay, moves for its life and starts again
struct SceneFlake {
    Vector position; // from the flakes' centre
    Vector velocity; // per frame
    float scale;
    float alpha;
    unsigned short life; // the frames left, once the delay is out
    unsigned short delay; // in frames. the flake is drawn only at 0
    char pad_2c[4];
};

PassStates *tailon_b_fog_queue(PassStates *list);
void tailon_b_fog_begin(int argument);
void tailon_b_fog_end(int argument);
void ring_flake_start(SceneFlake *flake);
void spinning_flake_start(SceneFlake *flake, int index);
void rising_flake_start(SceneFlake *flake);

ReflectorDesc tailon_b_14_reflector = {
#include "stage/set/tailon_b_nodes/tailon_b_14_reflector.inc"
};

WaterSurfaceDesc tailon_b_14_water = {
#include "stage/set/tailon_b_nodes/tailon_b_14_water.inc"
};

// the orbiters' fog
Fog tailon_b_fog = {
#include "stage/set/tailon_b_nodes/tailon_b_fog.inc"
};

SceneFlake tailon_b_02_spinning_flakes[SPINNING_FLAKES];

ModelNode *tailon_b_02_ring_flake_nodes[RING_FLAKES];

SceneFlake tailon_b_02_ring_flakes[RING_FLAKES];

ModelNode *tailon_b_02_rising_flake_nodes[RISING_FLAKES];

#define ROOM_NODES 8
ModelNode *tailon_b_room_nodes[ROOM_NODES];

ModelNode *tailon_b_02_spinning_flake_nodes[SPINNING_FLAKES];

// fades in as the proximity level rises
ModelNode *tailon_b_98_mesh_7_node;

// the spinning flakes' turns about the view, as angles
unsigned short tailon_b_02_flake_turns[SPINNING_FLAKES];

// one texture on this node fades out as proximity rises
ModelNode *tailon_b_98_mesh_1_node;

// the orbiters' nodes. mesh 6 turns with the orbit, and meshes 4 and 5 spin
ModelNode *tailon_b_98_mesh_6_nodes[ORBITERS];

// what each spinning flake's turn gains a frame, as an angle
short tailon_b_02_flake_spins[SPINNING_FLAKES];

ModelNode *tailon_b_98_mesh_4_nodes[ORBITERS];

TurnedPlace tailon_b_98_orbiter_places[ORBITERS];

ModelNode *tailon_b_98_mesh_5_nodes[ORBITERS];

Fog tailon_b_fog_saved;

SceneFlake tailon_b_02_rising_flakes[RISING_FLAKES];

// counts the orbiters' draws while the world runs
int tailon_b_98_orbit_frame = 0;

int tailon_b_04_water_end(Stage *stage)
{
    Reflector *reflector =
        reflector_find(stage->model->file, tailon_b_04_reflector.id);
    if (reflector) {
        shader_pair_release(reflector->pair);
        reflector->used = 0;
    }
    water_surface_drop(stage->model->file, tailon_b_04_water.key);
    return 0;
}

int tailon_b_05_water_end(Stage *stage)
{
    Reflector *reflector =
        reflector_find(stage->model->file, tailon_b_05_reflector.id);
    if (reflector) {
        shader_pair_release(reflector->pair);
        reflector->used = 0;
    }
    water_surface_drop(stage->model->file, tailon_b_05_water.key);
    return 0;
}

int tailon_b_14_water_start(Stage *stage, const StageMessage *message)
{
    int stage_index = message->index;
    reflector_start(stage->model->file, &tailon_b_14_reflector);
    water_surface_take(stage, &tailon_b_14_water, stage_index);
    return 0;
}

int tailon_b_14_water_end(Stage *stage)
{
    Reflector *reflector =
        reflector_find(stage->model->file, tailon_b_14_reflector.id);
    if (reflector) {
        shader_pair_release(reflector->pair);
        reflector->used = 0;
    }
    water_surface_drop(stage->model->file, tailon_b_14_water.key);
    return 0;
}

void tailon_b_98_proximity_nodes_start(Model *model)
{
    node_slot_take(model, &tailon_b_98_mesh_1_node, 1);
    node_slot_take(model, &tailon_b_98_mesh_7_node, 7);
}

void tailon_b_98_proximity_nodes_draw(Stage *stage)
{
    if (map_current == MAP_TAILON_B_05) {
        tailon_a_proximity_raise();
    }
    // @hack redundant: push, load and pop move to_world into the pool. a direct
    // copy skips all three
    matrix_stack_push();
    ModelNode *node = tailon_b_98_mesh_1_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    // @bug memory: if node allocation fails, this writes through a null
    // pointer. if matrix_pool is full, node_mesh_queue reads a null matrix
    node->states = tailon_a_proximity_fade_queue(0);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    if (!world_paused) {
        stage_node_light(stage, node);
    }
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    node = tailon_b_98_mesh_7_node;
    // @hack redundant: a second load of to_world, which is still current
    matrix_load(&map_frames[map_frame_current].to_world);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = saved_game.proximity_level * (1.0F / PROXIMITY_LEVEL_FULL);
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    matrix_pop(1);
}

void tailon_b_05_scene_node_draw(Stage *stage)
{
    if (scene_current == SCENE_NONE) {
        return;
    }
    matrix_stack_push();
    ModelNode *node = tailon_b_05_scene_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    room_node_queue(stage, &node);
    matrix_pop(1);
}

void tailon_b_room_7_node_draw(Stage *stage)
{
    if (units[0].room != 7 || !room_is_ready(4)) {
        return;
    }
    matrix_stack_push();
    // @hack link: queue the node directly. room_node_queue changes how
    // tailon_b_draw passes the stage
    //
    // @bug memory: a failed allocation leaves a null node here. if the matrix
    // pool fills, node_mesh_queue dereferences a null matrix
    ModelNode *node = tailon_b_room_7_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    if (!world_paused) {
        stage_node_light(stage, node);
    }
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    matrix_pop(1);
}

void tailon_b_98_orbiters_start(Stage *stage)
{
    for (unsigned int i = 0; i < ORBITERS; i++) {
        node_slot_take(stage->model, &tailon_b_98_mesh_6_nodes[i], 6);
        node_slot_take(stage->model, &tailon_b_98_mesh_4_nodes[i], 4);
        node_slot_take(stage->model, &tailon_b_98_mesh_5_nodes[i], 5);
    }
    model_file_mesh(stage->model->file, 6)->unk_10 = 0;
    model_file_mesh(stage->model->file, 4)->unk_10 = 0;
    model_file_mesh(stage->model->file, 5)->unk_10 = 0;
    tailon_b_98_orbit_frame = 0;
}

static inline void orbiter_rotate_y(Matrix *matrix, int angle)
{
    float radians = ANGLE_RADIANS(angle);
    float c = cosf(radians);
    float s = sinf(radians);
    float x = matrix->m[8];
    float y = matrix->m[9];
    float z = matrix->m[10];
    matrix->m[8] = matrix->m[0] * s + x * c;
    matrix->m[9] = matrix->m[1] * s + y * c;
    matrix->m[10] = matrix->m[2] * s + z * c;
    float negative = -s;
    float xc = matrix->m[0] * c;
    float yc = matrix->m[1] * c;
    float zc = matrix->m[2] * c;
    matrix->m[0] = negative * x + xc;
    matrix->m[1] = negative * y + yc;
    matrix->m[2] = negative * z + zc;
}

void tailon_b_98_orbiters_draw(Stage *stage)
{
    if (scene_current != SCENE_NONE ||
        saved_game.event_flags[ORBITERS_HIDDEN_FLAG]) {
        return;
    }
    int angle = tailon_b_98_orbit_frame * ORBIT_STEP;
    // @hack redundant: turn repeats the calculation for angle. the alternative
    // is (short)angle
    short turn = tailon_b_98_orbit_frame * ORBIT_STEP;
    float radians = angle_radians(angle & (ANGLE_TURN - 1));
    tailon_b_98_orbiter_places[0].position.x = cosf(radians) * ORBIT_X;
    tailon_b_98_orbiter_places[0].position.y = ORBITER_HEIGHT;
    tailon_b_98_orbiter_places[0].position.z = sinf(radians) * ORBIT_Z;
    tailon_b_98_orbiter_places[0].degrees = turn * (TURN_DEGREES / ANGLE_TURN);
    radians = angle_radians((angle + ORBITERS_APART) & (ANGLE_TURN - 1));
    tailon_b_98_orbiter_places[1].position.x = cosf(radians) * ORBIT_X;
    tailon_b_98_orbiter_places[1].position.y =
        ORBITER_HEIGHT + ORBITER_HEIGHT_STEP;
    tailon_b_98_orbiter_places[1].position.z = sinf(radians) * ORBIT_Z;
    tailon_b_98_orbiter_places[1].degrees =
        (short)(turn + ORBITERS_APART) * (TURN_DEGREES / ANGLE_TURN);
    radians = angle_radians((angle + 2 * ORBITERS_APART) & (ANGLE_TURN - 1));
    tailon_b_98_orbiter_places[2].position.x = cosf(radians) * ORBIT_X;
    tailon_b_98_orbiter_places[2].position.y =
        ORBITER_HEIGHT + 2 * ORBITER_HEIGHT_STEP;
    tailon_b_98_orbiter_places[2].position.z = sinf(radians) * ORBIT_Z;
    tailon_b_98_orbiter_places[2].degrees =
        (short)(turn + 2 * ORBITERS_APART) * (TURN_DEGREES / ANGLE_TURN);
    matrix_stack_push();
    for (unsigned int i = 0; i < ORBITERS; i++) {
        matrix_load_base();
        matrix_translate_xyz(units[0].position[0], 0.0F, units[0].position[2]);
        matrix_translate(&tailon_b_98_orbiter_places[i].position.x);
        matrix_rotate_y(
            angle_from_degrees_negated(tailon_b_98_orbiter_places[i].degrees));
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        tailon_b_98_mesh_6_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        tailon_b_98_mesh_6_nodes[i]->alpha = 1.0F;
        tailon_b_98_mesh_6_nodes[i]->states = tailon_b_fog_queue(0);
        if (!world_paused) {
            stage_node_light(stage, tailon_b_98_mesh_6_nodes[i]);
        }
        node_mesh_queue(stage->model, tailon_b_98_mesh_6_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    for (unsigned int i = 0; i < ORBITERS; i++) {
        matrix_load_base();
        matrix_translate_xyz(units[0].position[0], 0.0F, units[0].position[2]);
        matrix_translate(&tailon_b_98_orbiter_places[i].position.x);
        matrix_rotate_y((tailon_b_98_orbit_frame * SPIN_STEP) &
                        (ANGLE_TURN - 1));
        tailon_b_98_mesh_4_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        tailon_b_98_mesh_4_nodes[i]->alpha = 1.0F;
        tailon_b_98_mesh_4_nodes[i]->states = tailon_b_fog_queue(0);
        if (!world_paused) {
            stage_node_light(stage, tailon_b_98_mesh_4_nodes[i]);
        }
        node_mesh_queue(stage->model, tailon_b_98_mesh_4_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    for (unsigned int i = 0; i < ORBITERS; i++) {
        matrix_load_base();
        matrix_translate_xyz(units[0].position[0], 0.0F, units[0].position[2]);
        matrix_translate(&tailon_b_98_orbiter_places[i].position.x);
        orbiter_rotate_y(&matrix_current,
                         (tailon_b_98_orbit_frame * SPIN_STEP) &
                             (ANGLE_TURN - 1));
        tailon_b_98_mesh_5_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        tailon_b_98_mesh_5_nodes[i]->alpha = 1.0F;
        tailon_b_98_mesh_5_nodes[i]->states = tailon_b_fog_queue(0);
        if (!world_paused) {
            stage_node_light(stage, tailon_b_98_mesh_5_nodes[i]);
        }
        node_mesh_queue(stage->model, tailon_b_98_mesh_5_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        tailon_b_98_orbit_frame++;
    }
}

// add the orbiters' fog to a node drawn with list, and return list's head
PassStates *tailon_b_fog_queue(PassStates *list)
{
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return list;
    }
    // @bug memory: this tests for one command and writes two. with one left,
    // the second lies past the end of state_commands
    StateCommand *command = state_command_next();
    if (!command) {
        return list;
    }
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(tailon_b_fog_begin);
    command->second = 0;
    command->next = states->before;
    states->before = command;
    command++;
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(tailon_b_fog_end);
    command->second = 0;
    command->next = states->after;
    states->after = command;
    // @hack spelling: state_command_count is command - state_commands, not
    // state_command_count += 2
    command++;
    state_command_count = command - state_commands;
    return list;
}

void tailon_b_fog_begin(int argument)
{
    tailon_b_fog_saved = fog_state.current;
    fog_state.current = tailon_b_fog;
    fog_set(&fog_state.current);
    fog_apply();
}

void tailon_b_fog_end(int argument)
{
    fog_state.current = tailon_b_fog_saved;
    fog_set(&fog_state.current);
    fog_apply();
}

#define RING_FLAKE_MESH 0xe
#define SPINNING_FLAKE_MESH 0xf
#define RISING_FLAKE_MESH 0x10
#define FLAKE_MESH_SPHERE_SCALE 5.0F

void tailon_b_02_flakes_start(Stage *stage)
{
    for (unsigned int i = 0; i < RING_FLAKES; i++) {
        node_slot_take(stage->model, &tailon_b_02_ring_flake_nodes[i],
                       RING_FLAKE_MESH);
    }
    for (unsigned int i = 0; i < SPINNING_FLAKES; i++) {
        node_slot_take(stage->model, &tailon_b_02_spinning_flake_nodes[i],
                       SPINNING_FLAKE_MESH);
    }
    for (unsigned int i = 0; i < RISING_FLAKES; i++) {
        node_slot_take(stage->model, &tailon_b_02_rising_flake_nodes[i],
                       RISING_FLAKE_MESH);
    }
    model_file_mesh_sphere_scale(stage->model->file, RING_FLAKE_MESH,
                                 FLAKE_MESH_SPHERE_SCALE);
    model_file_mesh_sphere_scale(stage->model->file, SPINNING_FLAKE_MESH,
                                 FLAKE_MESH_SPHERE_SCALE);
    model_file_mesh_sphere_scale(stage->model->file, RISING_FLAKE_MESH,
                                 FLAKE_MESH_SPHERE_SCALE);
    for (unsigned int i = 0; i < RING_FLAKES; i++) {
        ring_flake_start(&tailon_b_02_ring_flakes[i]);
    }
    for (unsigned int i = 0; i < SPINNING_FLAKES; i++) {
        spinning_flake_start(&tailon_b_02_spinning_flakes[i], i);
    }
    for (unsigned int i = 0; i < RISING_FLAKES; i++) {
        rising_flake_start(&tailon_b_02_rising_flakes[i]);
    }
}

// in frames. a ring flake doesn't fade in
#define RING_FLAKE_LIFE 10
#define RING_FLAKE_FADE_OUT 5
// of the spinning and the rising flakes
#define FLAKE_LIFE 40
#define FLAKE_FADE_IN 5
#define FLAKE_FADE_OUT 15

void ring_flake_start(SceneFlake *flake)
{
    flake->position.y = 0.0F;
    // @bug logic: separate random angles for x and z scatter flakes over a
    // square, mostly near the corners. one angle would give a circle
    flake->position.x = sin(angle_radians(rand() * 2)) * 0.2F;
    flake->position.z = cos(angle_radians(rand() * 2)) * 0.2F;
    flake->velocity.x = flake->position.x * 0.05F;
    flake->velocity.y = 0.13F;
    flake->velocity.z = flake->position.z * 0.05F;
    flake->scale = 1.0F;
    flake->life = RING_FLAKE_LIFE;
    flake->delay = rand() % (RING_FLAKE_LIFE - 1) + 1;
}

#define FLAKE_SPIN_MOST 511 // an angle a frame, either way

void spinning_flake_start(SceneFlake *flake, int index)
{
    flake->position.y = random_fraction() * 2.0F + 0.5F;
    // @bug logic: separate random angles for x and z scatter both position
    // and velocity over squares, as in ring_flake_start
    flake->position.x = sin(angle_radians(rand() * 2)) * 0.5F;
    flake->position.z = cos(angle_radians(rand() * 2)) * 0.5F;
    flake->velocity.x = sin(angle_radians(rand() * 2)) * 0.02F;
    flake->velocity.y = 0.07F - flake->position.y * 0.01F;
    flake->velocity.z = cos(angle_radians(rand() * 2)) * 0.02F;
    flake->scale = 1.0F;
    flake->life = FLAKE_LIFE;
    flake->delay = rand() % (FLAKE_LIFE - 1) + 1;
    tailon_b_02_flake_turns[index] = rand() * 2;
    tailon_b_02_flake_spins[index] =
        rand() % (2 * FLAKE_SPIN_MOST + 1) - FLAKE_SPIN_MOST;
}

void rising_flake_start(SceneFlake *flake)
{
    flake->position.y = random_fraction() * 1.5F + 1.0F;
    // @bug logic: separate random angles for x and z scatter both position
    // and velocity over squares, as in ring_flake_start
    flake->position.x = sin(angle_radians(rand() * 2)) * 0.5F;
    flake->position.z = cos(angle_radians(rand() * 2)) * 0.5F;
    flake->velocity.x = sin(angle_radians(rand() * 2)) * 0.02F;
    flake->velocity.y = 0.005F;
    flake->velocity.z = cos(angle_radians(rand() * 2)) * 0.02F;
    flake->scale = random_fraction() + 3.0F;
    flake->life = FLAKE_LIFE;
    flake->delay = rand() % (FLAKE_LIFE - 1) + 1;
}

#define FLAKES_OTHER_SCENE 0x75
#define FLAKES_FROM 60
// a spinning or rising flake's alpha between its fades. a ring flake's is 1
#define FLAKE_ALPHA 0.5F
// y velocity that a flake loses each frame
#define SPINNING_FLAKE_FALL 0.002F
#define RISING_FLAKE_FALL 0.0001F
// each set of flakes also fades out as a whole, between these scene_clocks.
// FLAKE_SET_ is for the spinning and the rising flakes
#define RING_SET_ALPHA 0.3F
#define RING_SET_FADE_FROM 70
#define RING_SET_FADE_UNTIL 80
#define FLAKE_SET_ALPHA 0.2F
#define FLAKE_SET_FADE_FROM 90
#define FLAKE_SET_FADE_UNTIL 120

static inline void flake_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    float *position = &matrix_current.m[12];
    *position = (m[4] * y + m[8] * z) + m[0] * x + *position;
    ++m;
    ++position;
    *position = (m[0] * x + m[4] * y) + m[8] * z + *position;
    ++m;
    ++position;
    *position = (m[0] * x + m[4] * y) + m[8] * z + *position;
}

static inline void flake_translate_offset(const float *offset, bool z_held)
{
    float x = offset[0];
    float y = offset[1];
    float z = offset[2];
    float *m = matrix_current.m;
    if (z_held) {
        float first = m[8] * z;
        m[12] = (first + m[0] * x) + m[4] * y + m[12];
    } else {
        m[12] = (m[8] * z + m[0] * x) + m[4] * y + m[12];
    }
    ++m;
    m[12] = (m[8] * z + m[4] * y) + m[0] * x + m[12];
    ++m;
    m[12] = (m[8] * z + m[4] * y) + m[0] * x + m[12];
}

static inline void flake_face(int angle, bool cosine_first, int row, int other)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    float x = matrix_current.m[row];
    float y = matrix_current.m[row + 1];
    float z = matrix_current.m[row + 2];
    matrix_current.m[row] = matrix_current.m[other] * s + x * c;
    matrix_current.m[row + 1] = matrix_current.m[other + 1] * s + y * c;
    matrix_current.m[row + 2] = matrix_current.m[other + 2] * s + z * c;
    if (cosine_first) {
        float first = matrix_current.m[other] * c;
        matrix_current.m[other] = first + (-s) * x;
    } else {
        float first = (-s) * x;
        matrix_current.m[other] = first + matrix_current.m[other] * c;
    }
    matrix_current.m[other + 1] =
        turned_back(y, matrix_current.m[other + 1], s, c);
    matrix_current.m[other + 2] =
        turned_back(z, matrix_current.m[other + 2], s, c);
}

static inline void flake_queue(Stage *stage, SceneFlake *flake,
                               ModelNode **nodes, unsigned int index,
                               float fade)
{
    nodes[index]->matrix = matrix_pool_add(&matrix_current);
    nodes[index]->alpha = flake->alpha * fade;
    node_mesh_queue(stage->model, nodes[index], DRAW_GROUP_FRAME);
}

void tailon_b_02_flakes_draw(Stage *stage)
{
    // the flakes' centre, in the map frame's space
    Vector centre = {63.78F, 14.36F, 102.76F};
    if (scene_current == SCENE_TLNB_FLAKES) {
        if (scene_clock >= FLAKES_FROM) {
            goto in_scene;
        }
        return;
    }
    if (scene_current != FLAKES_OTHER_SCENE || scene_clock < FLAKES_FROM) {
        return;
    }
in_scene:
    float set_fade;
    if (scene_clock < FLAKE_SET_FADE_FROM) {
        set_fade = FLAKE_SET_ALPHA;
    } else if (scene_clock < FLAKE_SET_FADE_UNTIL) {
        set_fade = (1.0F - FLOAT_QUOTIENT((scene_clock - FLAKE_SET_FADE_FROM),
                                          (float)(FLAKE_SET_FADE_UNTIL -
                                                  FLAKE_SET_FADE_FROM))) *
                   FLAKE_SET_ALPHA;
    } else {
        set_fade = 0.0F;
    }
    float ring_set_fade;
    if (scene_clock < RING_SET_FADE_FROM) {
        ring_set_fade = RING_SET_ALPHA;
    } else if (scene_clock < RING_SET_FADE_UNTIL) {
        ring_set_fade =
            (1.0F - FLOAT_QUOTIENT(
                        (scene_clock - RING_SET_FADE_FROM),
                        (float)(RING_SET_FADE_UNTIL - RING_SET_FADE_FROM))) *
            RING_SET_ALPHA;
    } else {
        ring_set_fade = 0.0F;
    }
    SceneFlake *flake;
    unsigned int i;
    if (!world_paused) {
        for (i = 0; i < RING_FLAKES; i++) {
            SceneFlake *flake = &tailon_b_02_ring_flakes[i];
            if (flake->delay == 0) {
                floats3_add(&flake->position.x, &flake->position.x,
                            &flake->velocity.x);
                if (--flake->life == 0) {
                    ring_flake_start(flake);
                } else if (flake->life < RING_FLAKE_FADE_OUT) {
                    flake->alpha =
                        FLOAT_QUOTIENT(flake->life, (float)RING_FLAKE_FADE_OUT);
                } else {
                    flake->alpha = 1.0F;
                }
            } else {
                flake->delay--;
            }
        }
        flake = tailon_b_02_spinning_flakes;
        for (i = 0; i < SPINNING_FLAKES; i++, flake++) {
            if (flake->delay == 0) {
                floats3_add(&flake->position.x, &flake->position.x,
                            &flake->velocity.x);
                flake->velocity.y -= SPINNING_FLAKE_FALL;
                --flake->life;
                tailon_b_02_flake_turns[i] += tailon_b_02_flake_spins[i];
                if (flake->life == 0) {
                    spinning_flake_start(flake, i);
                } else if (flake->life < FLAKE_FADE_OUT) {
                    flake->alpha =
                        (FLOAT_QUOTIENT(flake->life, (float)FLAKE_FADE_OUT)) *
                        FLAKE_ALPHA;
                } else if (flake->life > FLAKE_LIFE - FLAKE_FADE_IN) {
                    flake->alpha =
                        FLAKE_ALPHA -
                        (FLOAT_QUOTIENT(
                            (flake->life - (FLAKE_LIFE - FLAKE_FADE_IN)),
                            (float)FLAKE_FADE_IN)) *
                            FLAKE_ALPHA;
                    // after fading in, the flake keeps its last scale of 0.4
                    // / 0.7 until it restarts
                    flake->scale = FLOAT_QUOTIENT(flake->alpha, 0.7F);
                } else {
                    flake->alpha = FLAKE_ALPHA;
                }
            } else {
                flake->delay--;
            }
        }
        for (i = 0; i < RISING_FLAKES; i++) {
            SceneFlake *flake = &tailon_b_02_rising_flakes[i];
            if (flake->delay == 0) {
                floats3_add(&flake->position.x, &flake->position.x,
                            &flake->velocity.x);
                flake->velocity.y -= RISING_FLAKE_FALL;
                if (--flake->life == 0) {
                    rising_flake_start(flake);
                } else if (flake->life < FLAKE_FADE_OUT) {
                    flake->alpha = FLOAT_QUOTIENT(
                        flake->life, (FLAKE_FADE_OUT / FLAKE_ALPHA));
                } else if (flake->life > FLAKE_LIFE - FLAKE_FADE_IN) {
                    flake->alpha =
                        (1.0F - FLOAT_QUOTIENT((flake->life -
                                                (FLAKE_LIFE - FLAKE_FADE_IN)),
                                               (float)FLAKE_FADE_IN)) *
                        FLAKE_ALPHA;
                } else {
                    flake->alpha = FLAKE_ALPHA;
                }
            } else {
                flake->delay--;
            }
        }
    }
    matrix_stack_push();
    for (i = 0; i < RING_FLAKES; i++) {
        flake = &tailon_b_02_ring_flakes[i];
        float *position_y = &flake->position.y;
        if (flake->delay == 0) {
            matrix_load(&map_frames[map_frame_current].to_world);
            flake_translate(centre.x, centre.y, centre.z);
            flake_translate(flake->position.x, position_y[0], position_y[1]);
            matrix_scale(2.0F, 3.0F, 1.0F);
            flake_face(camera.angle_y, true, MATRIX_ROW_Z, MATRIX_ROW_X);
            // @bug memory: a failed allocation leaves a null node here. if the
            // matrix pool fills, node_mesh_queue dereferences a null matrix
            tailon_b_02_ring_flake_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_b_02_ring_flake_nodes[i]->alpha =
                flake->alpha * ring_set_fade;
            node_mesh_queue(stage->model, tailon_b_02_ring_flake_nodes[i],
                            DRAW_GROUP_FRAME);
        }
    }
    unsigned int left = SPINNING_FLAKES;
    for (i = 0; left != 0; left--, i++) {
        flake = &tailon_b_02_spinning_flakes[i];
        if (flake->delay == 0) {
            matrix_load(&map_frames[map_frame_current].to_world);
            flake_translate(centre.x, centre.y, centre.z);
            flake_translate_offset(&flake->position.x, true);
            flake_face(camera.angle_y, false, MATRIX_ROW_Z, MATRIX_ROW_X);
            matrix_rotate_z(tailon_b_02_flake_turns[SPINNING_FLAKES - left]);
            matrix_scale(flake->scale, flake->scale, 1.0F);
            tailon_b_02_spinning_flake_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_b_02_spinning_flake_nodes[i]->alpha =
                flake->alpha * set_fade;
            node_mesh_queue(stage->model, tailon_b_02_spinning_flake_nodes[i],
                            DRAW_GROUP_FRAME);
        }
    }
    for (i = 0; i < RISING_FLAKES; i++) {
        flake = &tailon_b_02_rising_flakes[i];
        if (flake->delay == 0) {
            matrix_load(&map_frames[map_frame_current].to_world);
            flake_translate(centre.x, centre.y, centre.z);
            flake_translate_offset(&flake->position.x, false);
            matrix_rotate_y(camera.angle_y);
            matrix_scale(flake->scale, flake->scale * 0.8F, 1.0F);
            flake_queue(stage, flake, tailon_b_02_rising_flake_nodes, i,
                        set_fade);
        }
    }
    matrix_stack_pop();
}

void tailon_b_room_5_nodes_draw(Stage *stage, StageMessage *message)
{
    if (units[0].room != 5) {
        return;
    }
    ModelNode *first;
    ModelNode *second;
    // @hack redundant: two of the four arms are repeats. merging them
    // leaves two arms
    if (message->id == STG_TLNB_02) {
        first = tailon_b_room_5_mesh_2_node;
        second = tailon_b_room_5_mesh_0_node;
    } else if (message->id == STG_TLNB_03) {
        first = tailon_b_room_5_mesh_f_node;
        second = tailon_b_room_5_mesh_10_node;
    } else if (message->id == STG_TLNB_12) {
        first = tailon_b_room_5_mesh_2_node;
        second = tailon_b_room_5_mesh_0_node;
    } else {
        first = tailon_b_room_5_mesh_f_node;
        second = tailon_b_room_5_mesh_10_node;
    }
    matrix_stack_push();
    matrix_load(&map_frames[map_frame_current].to_world);
    room_node_queue(stage, &first);
    room_node_queue(stage, &second);
    matrix_pop(1);
}

void tailon_b_room_2_nodes_draw(Stage *stage)
{
    if (units[0].room != 2) {
        return;
    }
    matrix_stack_push();
    matrix_load(&map_frames[map_frame_current].to_world);
    for (unsigned int i = 0; i < ROOM_2_NODES; i++) {
        ModelNode *node = tailon_b_room_2_nodes[i];
        room_node_queue(stage, &node);
    }
    matrix_pop(1);
}

void tailon_b_room_30_node_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    if (room == 30 ||
        ((room == 9 || room == 45) &&
         (map_current == MAP_TAILON_A_01 || map_current == MAP_TAILON_A_03 ||
          map_current == MAP_TAILON_A_04 || map_current == MAP_TAILON_A_05))) {
        matrix_stack_push();
        matrix_load(&map_frames[map_frame_current].to_world);
        ModelNode *node = tailon_b_room_30_node;
        room_node_queue(stage, &node);
        matrix_pop(1);
    }
}

// unit_sets holds three runs of this many sets: in use, far and then near
#define PROXIMITY_SETS 11

void tailon_b_proximity_lighting_apply(void)
{
    LightingFile *file = (LightingFile *)map_sections[MAP_SECTION_LIGHTING];
    if (!file) {
        return;
    }
    if (units[0].stage == STG_TLNA_13) {
        return;
    }
    if (scene_current != SCENE_NONE) {
        return;
    }
    float far_share =
        1.0F - saved_game.proximity_level * (1.0F / PROXIMITY_LEVEL_FULL);
    for (unsigned int i = 0; i < PROXIMITY_SETS; i++) {
        LightingSet *to = &file->unit_sets[i];
        LightingSet *far_set = &file->unit_sets[i + PROXIMITY_SETS];
        LightingSet *near_set = &file->unit_sets[i + 2 * PROXIMITY_SETS];
        to->ambient[0] =
            lerp_weighted(near_set->ambient[0], far_set->ambient[0], far_share);
        to->ambient[1] =
            lerp_weighted(near_set->ambient[1], far_set->ambient[1], far_share);
        to->ambient[2] =
            lerp_weighted(near_set->ambient[2], far_set->ambient[2], far_share);
        for (int j = 0; j < LIGHTING_SET_LIGHTS; j++) {
            to->lights[j].color[0] =
                lerp_weighted(near_set->lights[j].color[0],
                              far_set->lights[j].color[0], far_share);
            to->lights[j].color[1] =
                lerp_weighted(near_set->lights[j].color[1],
                              far_set->lights[j].color[1], far_share);
            to->lights[j].color[2] =
                lerp_weighted(near_set->lights[j].color[2],
                              far_set->lights[j].color[2], far_share);
            to->lights[j].tilt = far_set->lights[j].tilt;
            to->lights[j].turn = far_set->lights[j].turn;
        }
    }
}

void tailon_b_room_3_node_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_b_room_3_node, 0xc);
}

void tailon_b_room_3_node_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    matrix_stack_push();
    if (room == 3) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_b_room_3_node);
    }
    matrix_pop(1);
}

void tailon_b_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_b_room_nodes[0], 4);
    node_slot_take(stage->model, &tailon_b_room_nodes[1], 0x10);
    node_slot_take(stage->model, &tailon_b_room_nodes[2], 0);
    node_slot_take(stage->model, &tailon_b_room_nodes[3], 1);
    node_slot_take(stage->model, &tailon_b_room_nodes[4], 0x13);
    node_slot_take(stage->model, &tailon_b_room_nodes[5], 3);
    node_slot_take(stage->model, &tailon_b_room_nodes[6], 2);
    node_slot_take(stage->model, &tailon_b_room_nodes[7], 0xe);
}

void tailon_b_room_nodes_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    matrix_stack_push();
    if (room == 7 || room == 3 || room == 4) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_b_room_nodes[0]);
    }
    if (room == 7 || room == 4 || room == 18) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_b_room_nodes[1]);
    }
    if (room == 3 || room == 18 || room == 4) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 2; i < 4; i++) {
            room_node_queue(stage, &tailon_b_room_nodes[i]);
        }
        if (room == 4) {
            // @hack redundant: to_world loaded again for each node, which the
            // load above made current
            matrix_load(&map_frames[map_frame_current].to_world);
            room_node_queue(stage, &tailon_b_room_nodes[4]);
            matrix_load(&map_frames[map_frame_current].to_world);
            room_node_queue(stage, &tailon_b_room_nodes[5]);
        }
    }
    if (room == 3) {
        // @hack redundant: to_world loaded again, which the block for rooms
        // 3, 18 and 4 made current
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_b_room_nodes[6]);
        room_node_queue(stage, &tailon_b_room_nodes[7]);
    }
    matrix_pop(1);
}

void tailon_b_14_rooms_8_9_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_b_04_14_mesh_f_node, 0xf);
    node_slot_take(stage->model, &tailon_b_04_14_mesh_10_node, 0x10);
}

void tailon_b_04_14_rooms_8_9_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    matrix_stack_push();
    // @hack redundant: the room test and load run twice. running them once
    // covers both nodes
    if (room == 9 || room == 8) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_b_04_14_mesh_f_node);
    }
    if (room == 9 || room == 8) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_b_04_14_mesh_10_node);
    }
    matrix_pop(1);
}

void tailon_b_05_rooms_8_9_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    matrix_stack_push();
    if (room == 9 || room == 8) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_b_05_rooms_8_9_node);
    }
    matrix_pop(1);
}

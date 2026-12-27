// orbiters and fog in STG_TLNA_98, the burst in STG_TLNA_08, and particles for
// scene 0x3e and WP01_SCENE

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "game/requests.h"
#include "lighting/fog.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/float_quotient.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/billboard.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "stage/set/falling_piece.h"
#include "stage/set/place.h"
#include "stage/set/screen.h"
#include "stage/set/tailon_a.h"
#include "stage/stage.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// pieces per debris set. consecutive groups of DEBRIS_MESH_RUN share a mesh
#define BURST_PIECES 15
#define DEBRIS_MESH_RUN 5
#define BEAMS 30
#define REI_BURST_PART 7 // the part of CHAR_REI that the burst comes from
#define HELI_EMIT_PART 0 // the part of CHAR_HELI that emits

PassStates *tailon_a_fog_queue(PassStates *list);
void tailon_a_fog_begin(int argument);
void tailon_a_fog_end(int argument);
void tailon_a_08_debris_scatter(void);

static inline void orbiter_rotate_y_rows(int row, float *other, int angle)
{
    float radians = ANGLE_RADIANS(angle);
    float c = cosf(radians);
    float s = sinf(radians);
    float x = matrix_current.m[row];
    float y = matrix_current.m[row + 1];
    float z = matrix_current.m[row + 2];
    float xs = other[0] * s;
    float ys = other[1] * s;
    float zs = other[2] * s;
    matrix_current.m[row] = xs + x * c;
    matrix_current.m[row + 1] = ys + y * c;
    matrix_current.m[row + 2] = zs + z * c;
    float negative = -s;
    float xc = other[0] * c;
    float yc = other[1] * c;
    float zc = other[2] * c;
    other[0] = negative * x + xc;
    other[1] = negative * y + yc;
    other[2] = negative * z + zc;
}

static inline void beam_turn_y_rows(Matrix *matrix, int row, int other, float s,
                                    float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + x * c;
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + (y * c);
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + (z * c);
    matrix->m[other] = (-s) * x + (matrix->m[other] * c);
    matrix->m[other + 1] = ((-s) * y) + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = ((-s) * z) + (matrix->m[other + 2] * c);
}

// @hack spelling: read the z row out of order and its x twice.
// matrix_rows_rotate on y and z performs this turn
static inline void beam_turn_x_rows(Matrix *matrix, float s, float c)
{
    float w = matrix->m[10];
    float x = matrix->m[4];
    float y = matrix->m[5];
    float z = matrix->m[6];
    float u = matrix->m[8];
    matrix->m[4] = (u * s) + x * c;
    float v = matrix->m[9];
    matrix->m[5] = (v * s) + y * c;
    matrix->m[6] = (w * s) + z * c;
    float negative = -s;
    x = negative * x;
    y = negative * y;
    z = negative * z;
    matrix->m[8] = x + (matrix->m[8] * c);
    matrix->m[9] = y + v * c;
    matrix->m[10] = z + w * c;
}

static inline void beam_mix_direction(Vector &v, const float &x, const float &y,
                                      const float &z, float t)
{
    float ax = (1.0F - t) * v.x;
    float bx = t * x;
    v.x = ax + bx;
    float by = t * y;
    v.y = (1.0F - t) * v.y + by;
    float az = (1.0F - t) * v.z;
    float bz = t * z;
    v.z = az + bz;
}

static inline void burst_move_to_point(const Vector *p)
{
    float x = p->x;
    float y = p->y;
    float z = p->z;
    float *m = matrix_current.m;
    float z0 = m[8] * z;
    m[12] = (z0 + m[4] * y) + m[0] * x + m[12];
    float z1 = m[9] * z;
    m[13] = (z1 + m[5] * y) + m[1] * x + m[13];
    float z2 = m[10] * z;
    m[14] = (z2 + m[6] * y) + m[2] * x + m[14];
}

static inline void beam_move_by_step(const float &x, const float &y,
                                     const float &z)
{
    float *m = matrix_current.m;
    float a0 = m[0] * x;
    m[12] = (a0 + m[4] * y) + m[8] * z + m[12];
    ++m;
    float a1 = m[0] * x;
    m[12] = (m[4] * y + m[8] * z) + a1 + m[12];
    ++m;
    float a2 = m[0] * x;
    m[12] = (m[4] * y + m[8] * z) + a2 + m[12];
}

static inline void burst_translate_held(float x, float y, float z)
{
    float *m = matrix_current.m;
    float p, t, u;
    p = m[0] * x;
    t = m[4] * y;
    u = m[8] * z;
    m[12] = (t + u) + p + m[12];
    p = m[1] * x;
    t = m[5] * y;
    u = m[9] * z;
    m[13] = (t + p) + u + m[13];
    p = m[2] * x;
    t = m[6] * y;
    u = m[10] * z;
    m[14] = (t + p) + u + m[14];
}

static inline void burst_node_move_base(float x, float y, float z)
{
    float *m = matrix_current.m;
    float a0 = m[0] * x;
    float b0 = m[4] * y;
    m[12] = (b0 + m[8] * z) + a0 + m[12];
    ++m;
    float a1 = m[0] * x;
    float b1 = m[4] * y;
    m[12] = (b1 + a1) + m[8] * z + m[12];
    ++m;
    float a2 = m[0] * x;
    float b2 = m[4] * y;
    m[12] = (b2 + a2) + m[8] * z + m[12];
}

static inline void debris_second_piece_turn_rows(Matrix *matrix, int row,
                                                 int other, float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + x * c;
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + y * c;
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + z * c;
    matrix->m[other] = ((-s) * x) + (matrix->m[other] * c);
    matrix->m[other + 1] = ((-s) * y) + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = ((-s) * z) + (matrix->m[other + 2] * c);
}

static inline void debris_second_piece_turn(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    debris_second_piece_turn_rows(&matrix_current, MATRIX_ROW_Z, MATRIX_ROW_X,
                                  s, c);
}

static inline void debris_first_set_turn_rows(Matrix *matrix, int row,
                                              int other, float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = matrix->m[other] * s + x * c;
    matrix->m[row + 1] = matrix->m[other + 1] * s + y * c;
    matrix->m[row + 2] = matrix->m[other + 2] * s + z * c;
    matrix->m[other] = ((-s) * x) + matrix->m[other] * c;
    matrix->m[other + 1] = ((-s) * y) + matrix->m[other + 1] * c;
    matrix->m[other + 2] = ((-s) * z) + matrix->m[other + 2] * c;
}

static inline void debris_first_set_turn(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    debris_first_set_turn_rows(&matrix_current, MATRIX_ROW_Z, MATRIX_ROW_X, s,
                               c);
}

static inline void debris_second_piece_tilt_rows(Matrix *matrix, int row,
                                                 int other, float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + x * c;
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + y * c;
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + z * c;
    matrix->m[other] = turned_back(x, matrix->m[other], s, c);
    matrix->m[other + 1] = turned_back(y, matrix->m[other + 1], s, c);
    matrix->m[other + 2] = turned_back(z, matrix->m[other + 2], s, c);
}

static inline void debris_second_piece_tilt(int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    debris_second_piece_tilt_rows(&matrix_current, MATRIX_ROW_Y, MATRIX_ROW_Z,
                                  s, c);
}

static inline void debris_first_piece_turn_rows(Matrix *matrix, int row,
                                                int other, float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = matrix->m[other] * s + (x * c);
    matrix->m[row + 1] = matrix->m[other + 1] * s + y * c;
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + z * c;
    matrix->m[other] = ((-s) * x) + matrix->m[other] * c;
    matrix->m[other + 1] = ((-s) * y) + matrix->m[other + 1] * c;
    matrix->m[other + 2] = ((-s) * z) + matrix->m[other + 2] * c;
}

static inline void debris_first_piece_turn(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    debris_first_piece_turn_rows(&matrix_current, MATRIX_ROW_Z, MATRIX_ROW_X, s,
                                 c);
}

static inline void burst_node_move_view(const float &x, float y, float z)
{
    float *m = matrix_current.m;
    float a, b, c;
    a = m[0] * x;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = (a + b) + c + m[12];
    ++m;
    a = m[0] * x;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = (a + b) + c + m[12];
    ++m;
    a = m[0] * x;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = (a + b) + c + m[12];
}

// @hack spelling: v arrives by reference, and the y products wait until after
// the z products. a matrix_translate call does the same move
static inline void burst_node_move_set(const Vector &v)
{
    float x = v.x;
    float y = v.y;
    float z = v.z;
    float *m = matrix_current.m;
    float b;
    b = m[4] * y;
    m[12] = (m[8] * z + b) + m[0] * x + m[12];
    ++m;
    b = m[4] * y;
    m[12] = (m[8] * z + b) + m[0] * x + m[12];
    ++m;
    b = m[4] * y;
    m[12] = (m[8] * z + b) + m[0] * x + m[12];
}

static inline float &vector_x_ref(Vector &v)
{
    return v.x;
}

// the orbiters' fogs at a proximity level of 0 and of PROXIMITY_LEVEL_FULL.
// only their colours are read
Fog tailon_a_fog_far = {
#include "stage/set/tailon_a_orbiters/tailon_a_fog_far.inc"
};

Fog tailon_a_fog_near = {
#include "stage/set/tailon_a_orbiters/tailon_a_fog_near.inc"
};

// burst origin in REI_BURST_PART coordinates
Vector tailon_a_08_burst_point = {
#include "stage/set/tailon_a_orbiters/tailon_a_08_burst_point.inc"
};

unsigned int tailon_a_08_debris_first_meshes[BURST_PIECES / DEBRIS_MESH_RUN] = {
#include "stage/set/tailon_a_orbiters/tailon_a_08_debris_first_meshes.inc"
};

unsigned int tailon_a_08_debris_second_meshes[BURST_PIECES / DEBRIS_MESH_RUN] =
    {
#include "stage/set/tailon_a_orbiters/tailon_a_08_debris_second_meshes.inc"
};

// the colour of the debris's sparks. each adds a random amount below
// SPARK_TINT_SPREAD to its red, green and blue
float tailon_a_08_debris_color[4] = {
#include "stage/set/tailon_a_orbiters/tailon_a_08_debris_color.inc"
};

// scene 0x3e's particles' colour, and their start in HELI_EMIT_PART's space
float tailon_a_17_heli_color[4] = {
#include "stage/set/tailon_a_orbiters/tailon_a_17_heli_color.inc"
};

Vector tailon_a_17_heli_offset = {
#include "stage/set/tailon_a_orbiters/tailon_a_17_heli_offset.inc"
};

// the colour of WP01_SCENE's particles, and the point they start around in the
// space of the SOBJ_TLA_WP01
Vector tailon_a_01_scene_62_color = {
#include "stage/set/tailon_a_orbiters/tailon_a_01_scene_62_color.inc"
};

Vector tailon_a_01_scene_62_offset = {
#include "stage/set/tailon_a_orbiters/tailon_a_01_scene_62_offset.inc"
};

// the proximity level blends the colours and the ends of the far fog and the
// near. the third takes their place while THIRD_FOG_FLAG is set
#define FAR_FOG 0
#define NEAR_FOG 1
#define THIRD_FOG 2
Fog tailon_a_proximity_fogs[3] = {
#include "stage/set/tailon_a_orbiters/tailon_a_proximity_fogs.inc"
};

ModelNode *tailon_a_08_debris_first_nodes[BURST_PIECES];

FallingPiece tailon_a_08_debris_second[BURST_PIECES];

ModelNode *tailon_a_08_plane_node;

Fog tailon_a_fog_saved;

ModelNode *tailon_a_08_beam_nodes[BEAMS];

ModelNode *tailon_a_98_orbiter_mesh_6_nodes[ORBITERS];

ModelNode *tailon_a_98_plane_node;

// taken by the plane's start. nothing draws it
ModelNode *tailon_a_98_mesh_a_node;

ModelNode *tailon_a_08_flash_node;

ModelNode *tailon_a_98_orbiter_mesh_5_nodes[ORBITERS];

ModelNode *tailon_a_98_orbiter_mesh_7_nodes[ORBITERS];

TurnedPlace tailon_a_98_orbiter_places[ORBITERS];

ModelNode *tailon_a_08_debris_second_nodes[BURST_PIECES];

FallingPiece tailon_a_08_debris_first[BURST_PIECES];

// counts the orbiters' draws while the world runs
int tailon_a_98_orbit_frame = 0;

// past BEAMS_FROM the burst draws FLOAT_WORD(tailon_a_08_beam_length + 1.0F)
// beams, a unit apart
float tailon_a_08_beam_length = 0.0F;

void tailon_a_98_orbiters_start(Stage *stage)
{
    for (unsigned int i = 0; i < ORBITERS; i++) {
        node_slot_take(stage->model, &tailon_a_98_orbiter_mesh_7_nodes[i], 7);
        node_slot_take(stage->model, &tailon_a_98_orbiter_mesh_5_nodes[i], 5);
        node_slot_take(stage->model, &tailon_a_98_orbiter_mesh_6_nodes[i], 6);
    }
    model_file_mesh(stage->model->file, 7)->unk_10 = 0;
    model_file_mesh(stage->model->file, 5)->unk_10 = 0;
    model_file_mesh(stage->model->file, 6)->unk_10 = 0;
    tailon_a_98_orbit_frame = 0;
}

// the nodes of meshes 5 and 6 also spin
//
// @hack spelling: matrix_rotate_y_angle_in_inline for the nodes of mesh 5, not
// matrix_rotate_y. the loops over the nodes of meshes 7 and 6 step a pointer
// beside i rather than only index
void tailon_a_98_orbiters_draw(Stage *stage)
{
    if (scene_current != SCENE_NONE ||
        saved_game.event_flags[ORBITERS_HIDDEN_FLAG] ||
        saved_game.event_flags[THIRD_FOG_FLAG]) {
        return;
    }
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_HELI) {
            return;
        }
    }
    int angle = tailon_a_98_orbit_frame * ORBIT_STEP;
    // @hack redundant: turn recomputes the product behind angle. (short)angle
    // gives the same value
    short turn = tailon_a_98_orbit_frame * ORBIT_STEP;
    float radians = angle_radians(angle & (ANGLE_TURN - 1));
    tailon_a_98_orbiter_places[0].position.x = cosf(radians) * ORBIT_X;
    tailon_a_98_orbiter_places[0].position.y = ORBITER_HEIGHT;
    tailon_a_98_orbiter_places[0].position.z = sinf(radians) * ORBIT_Z;
    tailon_a_98_orbiter_places[0].degrees = turn * (TURN_DEGREES / ANGLE_TURN);
    radians = angle_radians((angle + ORBITERS_APART) & (ANGLE_TURN - 1));
    tailon_a_98_orbiter_places[1].position.x = cosf(radians) * ORBIT_X;
    tailon_a_98_orbiter_places[1].position.y =
        ORBITER_HEIGHT + ORBITER_HEIGHT_STEP;
    tailon_a_98_orbiter_places[1].position.z = sinf(radians) * ORBIT_Z;
    tailon_a_98_orbiter_places[1].degrees =
        (short)(turn + ORBITERS_APART) * (TURN_DEGREES / ANGLE_TURN);
    radians = angle_radians((angle + 2 * ORBITERS_APART) & (ANGLE_TURN - 1));
    tailon_a_98_orbiter_places[2].position.x = cosf(radians) * ORBIT_X;
    tailon_a_98_orbiter_places[2].position.y =
        ORBITER_HEIGHT + 2 * ORBITER_HEIGHT_STEP;
    tailon_a_98_orbiter_places[2].position.z = sinf(radians) * ORBIT_Z;
    tailon_a_98_orbiter_places[2].degrees =
        (short)(turn + 2 * ORBITERS_APART) * (TURN_DEGREES / ANGLE_TURN);
    matrix_stack_push();
    ModelNode **node_at = tailon_a_98_orbiter_mesh_7_nodes;
    for (unsigned int i = 0; i < ORBITERS; i++, node_at++) {
        matrix_load_base();
        matrix_translate_xyz(units[0].position[0], 0.0F, units[0].position[2]);
        matrix_translate(&tailon_a_98_orbiter_places[i].position.x);
        matrix_rotate_y(
            angle_from_degrees_negated(tailon_a_98_orbiter_places[i].degrees));
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        (*node_at)->matrix = matrix_pool_add(&matrix_current);
        (*node_at)->alpha = 1.0F;
        (*node_at)->states = tailon_a_fog_queue(0);
        if (!world_paused) {
            stage_node_light(stage, *node_at);
        }
        node_mesh_queue(stage->model, *node_at, DRAW_GROUP_FRAME);
    }
    int spin = (tailon_a_98_orbit_frame * SPIN_STEP) & (ANGLE_TURN - 1);
    for (unsigned int i = 0; i < ORBITERS; i++) {
        matrix_load_base();
        matrix_translate_xyz(units[0].position[0], 0.0F, units[0].position[2]);
        matrix_translate(&tailon_a_98_orbiter_places[i].position.x);
        matrix_rotate_y_angle_in_inline(&matrix_current, spin);
        tailon_a_98_orbiter_mesh_5_nodes[i]->matrix =
            matrix_pool_add(&matrix_current);
        tailon_a_98_orbiter_mesh_5_nodes[i]->alpha = 1.0F;
        tailon_a_98_orbiter_mesh_5_nodes[i]->states = tailon_a_fog_queue(0);
        if (!world_paused) {
            stage_node_light(stage, tailon_a_98_orbiter_mesh_5_nodes[i]);
        }
        node_mesh_queue(stage->model, tailon_a_98_orbiter_mesh_5_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    node_at = tailon_a_98_orbiter_mesh_6_nodes;
    for (unsigned int i = 0; i < ORBITERS; i++, node_at++) {
        matrix_load_base();
        matrix_translate_xyz(units[0].position[0], 0.0F, units[0].position[2]);
        matrix_translate(&tailon_a_98_orbiter_places[i].position.x);
        orbiter_rotate_y_rows(MATRIX_ROW_Z, &matrix_current.m[MATRIX_ROW_X],
                              spin);
        (*node_at)->matrix = matrix_pool_add(&matrix_current);
        (*node_at)->alpha = 1.0F;
        (*node_at)->states = tailon_a_fog_queue(0);
        if (!world_paused) {
            stage_node_light(stage, *node_at);
        }
        node_mesh_queue(stage->model, *node_at, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        tailon_a_98_orbit_frame++;
    }
}

// add the orbiters' fog to a node drawn with list, and return list's head
PassStates *tailon_a_fog_queue(PassStates *list)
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
    command->first = (StateWord)STATE_CALLBACK(tailon_a_fog_begin);
    command->second = 0;
    command->next = states->before;
    states->before = command;
    command++;
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(tailon_a_fog_end);
    command->second = 0;
    command->next = states->after;
    states->after = command;
    // @hack spelling: state_command_count is command - state_commands, not
    // state_command_count += 2
    command++;
    state_command_count = command - state_commands;
    return list;
}

#define ORBITERS_FOG_START 60.0F
#define ORBITERS_FOG_END 230.0F

// save the current fog and apply a color based on proximity
void tailon_a_fog_begin(int argument)
{
    // @bug uninitialized: fog_apply sends the stack's leftover alpha and
    // density to the device
#ifdef NGB_ARM64
    Fog fog = {}; // a linear fog uses neither
#else
    Fog fog;
#endif
    tailon_a_fog_saved = fog_state.current;
    float far_share =
        1.0F - saved_game.proximity_level * (1.0F / PROXIMITY_LEVEL_FULL);
    fog.color[0] = lerp_weighted(tailon_a_fog_near.color[0],
                                 tailon_a_fog_far.color[0], far_share);
    fog.color[1] = lerp_weighted(tailon_a_fog_near.color[1],
                                 tailon_a_fog_far.color[1], far_share);
    fog.color[2] = lerp_weighted(tailon_a_fog_near.color[2],
                                 tailon_a_fog_far.color[2], far_share);
    fog.mode = D3DFOG_LINEAR;
    fog.start = ORBITERS_FOG_START;
    fog.end = ORBITERS_FOG_END;
    fog_state.current = fog;
    fog_set(&fog_state.current);
    fog_apply();
}

void tailon_a_fog_end(int argument)
{
    fog_state.current = tailon_a_fog_saved;
    fog_set(&fog_state.current);
    fog_apply();
}

void tailon_a_98_plane_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_98_plane_node, 9);
    node_slot_take(stage->model, &tailon_a_98_mesh_a_node, 0xa);
}

#define TLNA_98_PLANE_ALPHA 0.99F
#define TLNA_98_PLANE_SCALE 1.0F
#define TLNA_98_PLANE_DISTANCE 1.0F

// only the plane's texture animations are queued. nothing queues its node
void tailon_a_98_plane_draw(void)
{
    if (scene_current != SCENE_NONE) {
        return;
    }
    // @hack redundant: matrix_load makes plane current first. the pool could
    // take a direct copy of plane
    matrix_stack_push();
    __declspec(align(16)) Matrix plane;
    matrix_camera_plane(&plane, TLNA_98_PLANE_SCALE, TLNA_98_PLANE_SCALE, 0.0F,
                        0.0F, TLNA_98_PLANE_DISTANCE);
    matrix_load(&plane);
    ModelNode *node = tailon_a_98_plane_node;
    // @bug memory: a failed node allocation leaves a null pointer here
    tailon_a_98_plane_node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = TLNA_98_PLANE_ALPHA;
    if (node->shown && node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
    matrix_pop(1);
}

void tailon_a_08_burst_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_08_flash_node, 0x20);
    node_slot_take(stage->model, &tailon_a_08_plane_node, 0x20);
    for (unsigned int i = 0; i < BURST_PIECES; i++) {
        node_slot_take(stage->model, &tailon_a_08_debris_first_nodes[i],
                       tailon_a_08_debris_first_meshes[i / DEBRIS_MESH_RUN]);
        node_slot_take(stage->model, &tailon_a_08_debris_second_nodes[i],
                       tailon_a_08_debris_second_meshes[i / DEBRIS_MESH_RUN]);
    }
    tailon_a_08_debris_scatter();
    for (unsigned int i = 0; i < BEAMS; i++) {
        node_slot_take(stage->model, &tailon_a_08_beam_nodes[i], 0x21);
    }
    tailon_a_08_beam_length = 0.0F;
}

// the fixed place, in the map frame's space. the flash settles there, the
// debris falls from there and the beams turn toward it
#define BURST_PLACE_X 67.45F
#define BURST_PLACE_Y 22.35F
#define BURST_PLACE_Z -21.65F
// scene_clock's bounds for the debris and its sparks. the pieces still move
// after DEBRIS_LAST
#define DEBRIS_AFTER 0xfe0
#define DEBRIS_LAST 0xff0
// scene_clock's bounds for the flash. it flares with the plane by
// REI_BURST_PART, then from FLASH_FIXED stands at the fixed place and fades
#define FLASH_FLARE_FROM 0xfaf
#define FLASH_FLARE_UNTIL 0xfb4
#define FLASH_FIXED 0xfe2
#define FLASH_FADED 0xff1
// scene_clock's bounds for the beams. they grow from REI_BURST_PART until
// BEAMS_MOVE_AFTER. then only one is left while their origin moves to
// BEAMS_END. they grow again from BEAMS_REGROW to FLASH_FIXED. at FLASH_FADED
// the origin goes back
#define BEAMS_FROM 0xfaa
#define BEAMS_MOVE_AFTER 0xfb7
#define BEAMS_REGROW 0xfc8
#define BEAMS_MOVED 0xfc9
#define BEAMS_FIRST_LENGTH 15.0F
#define BEAMS_LENGTH 12.0F
#define BEAMS_END_X 58.004734F
#define BEAMS_END_Y 14.009841F
#define BEAMS_END_Z -20.1524F
#define BEAM_WIDTH 0.1F
#define FLASH_TOWARD_CAMERA 0.2F
#define FLASH_SCALE 3.0F
#define FIXED_FLASH_TOWARD_CAMERA 1.5F
#define FIXED_FLASH_SCALE 7.0F
#define FIXED_FLASH_ALPHA 0.7F
// just below 1, so that the parts are drawn far first (render/mesh_queue.h)
#define FLARE_ALPHA 0.9999F
#define FLARE_ALPHA_STEP 0.2F
#define BURST_PLANE_SCALE 5.0F
#define BURST_PLANE_DISTANCE 0.15F
// plane alpha as a fraction of flare alpha
#define BURST_PLANE_SHARE 0.5F
// both sets' turn about y at the burst's place, in radians
#define DEBRIS_TURN -2.3239932F
// a spark starts SPARK_TOWARD_CAMERA nearer the camera than its piece, and up
// to half of SPARK_SPREAD off along each axis
#define SPARK_TOWARD_CAMERA 1.5F
#define SPARK_SPREAD 0.4F
#define SPARK_SIZE 5.0F
#define SPARK_LIFE 15
#define SPARK_TINT_SPREAD 16
#define SPARK_FALL -0.2F

void tailon_a_08_burst_draw(Stage *stage)
{
    Unit *unit = units;
    Model *model = stage->model;
    unsigned int i;
    FallingPiece *piece;
    if (scene_current != BURST_SCENE) {
        return;
    }
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_REI) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    // point and way are taken to the world here, though the draws put them
    // through the map frame's to_world again
    Vector point;
    Vector way = {-1.0F, 0.0F, 0.0F};
    matrix_stack_push();
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current,
                   &unit->matrices[UNIT_OWN_MATRICES + REI_BURST_PART],
                   &matrix_current);
    matrix_current_transform_point(&point.x, &tailon_a_08_burst_point.x);
    matrix_current_transform_direction_in_place(&way.x);
    matrix_stack_pop();
    Vector view;
    float height, depth;
    vector_subtract(&view, &camera.position, &point);
    vector_set_length(&view, &view, FLASH_TOWARD_CAMERA);
    if (!world_paused && scene_clock > DEBRIS_AFTER) {
        for (i = 0; i < BURST_PIECES; i++) {
            piece = &tailon_a_08_debris_first[i];
            vector_add(&piece->position, &piece->position, &piece->velocity);
            piece->turn_x += piece->turn_x_speed;
            piece->turn_y += piece->turn_y_speed;
            piece->velocity.y -= FALLING_PIECE_FALL;
            piece->turn_x &= ANGLE_TURN - 1;
            piece->turn_y &= ANGLE_TURN - 1;
        }
        for (i = 0; i < BURST_PIECES; i++) {
            piece = &tailon_a_08_debris_second[i];
            vector_add(&piece->position, &piece->position, &piece->velocity);
            piece->turn_x += piece->turn_x_speed;
            piece->turn_y += piece->turn_y_speed;
            piece->velocity.y -= FALLING_PIECE_FALL;
            piece->turn_x &= ANGLE_TURN - 1;
            piece->turn_y &= ANGLE_TURN - 1;
        }
    }
    if (scene_clock < BEAMS_FROM) {
        tailon_a_08_beam_length = 0.0F;
    } else if (scene_clock < BEAMS_MOVE_AFTER) {
        tailon_a_08_beam_length = scene_clock - (float)BEAMS_FROM;
    } else {
        tailon_a_08_beam_length = BEAMS_FIRST_LENGTH;
    }
    matrix_stack_push();
    // @bug memory: if node allocation fails, this writes through a null
    // pointer. if matrix_pool is full, node_mesh_queue reads a null matrix
    ModelNode *node;
    if (scene_clock < FLASH_FIXED) {
        matrix_load(&map_frames[map_frame_current].to_world);
        burst_move_to_point(&point);
        height = view.y;
        depth = view.z;
        burst_node_move_view(view.x, height, depth);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(FLASH_SCALE, FLASH_SCALE, 1.0F);
        node = tailon_a_08_flash_node;
        tailon_a_08_flash_node->matrix = matrix_pool_add(&matrix_current);
        if (scene_clock >= FLASH_FLARE_FROM &&
            scene_clock < FLASH_FLARE_UNTIL) {
            node->alpha = FLARE_ALPHA -
                          (scene_clock - FLASH_FLARE_FROM) * FLARE_ALPHA_STEP;
        } else {
            node->alpha = 0.0F;
        }
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    } else {
        matrix_load(&map_frames[map_frame_current].to_world);
        burst_translate_held(BURST_PLACE_X, BURST_PLACE_Y, BURST_PLACE_Z);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        burst_translate_held(0.0F, 0.0F, FIXED_FLASH_TOWARD_CAMERA);
        matrix_scale(FIXED_FLASH_SCALE, FIXED_FLASH_SCALE, 1.0F);
        node = tailon_a_08_flash_node;
        tailon_a_08_flash_node->matrix = matrix_pool_add(&matrix_current);
        if (scene_clock < FLASH_FADED) {
            node->alpha = (1.0F - (scene_clock - FLASH_FIXED) *
                                      (1.0F / (FLASH_FADED - FLASH_FIXED))) *
                          FIXED_FLASH_ALPHA;
        } else {
            node->alpha = 0.0F;
        }
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
    __declspec(align(16)) Matrix plane;
    matrix_camera_plane(&plane, BURST_PLANE_SCALE, BURST_PLANE_SCALE, 0.0F,
                        0.0F, BURST_PLANE_DISTANCE);
    // @hack redundant: plane is loaded as the current matrix, though the pool
    // could copy it directly
    matrix_load(&plane);
    node = tailon_a_08_plane_node;
    tailon_a_08_plane_node->matrix = matrix_pool_add(&matrix_current);
    if (scene_clock >= FLASH_FLARE_FROM && scene_clock < FLASH_FLARE_UNTIL) {
        node->alpha = (FLARE_ALPHA -
                       (scene_clock - FLASH_FLARE_FROM) * FLARE_ALPHA_STEP) *
                      BURST_PLANE_SHARE;
    } else {
        node->alpha = 0.0F;
    }
    node_mesh_queue(model, node, DRAW_GROUP_FRAME);

    if (scene_clock > DEBRIS_AFTER && scene_clock <= DEBRIS_LAST) {
        Vector out;
        vector_x_ref(out) = camera.position.x - camera.target.x;
        out.y = camera.position.y - camera.target.y;
        out.z = camera.position.z - camera.target.z;
        vector_set_length(&out, &out, SPARK_TOWARD_CAMERA);
        for (i = 0; i < BURST_PIECES; i++) {
            piece = &tailon_a_08_debris_first[i];
            Vector place = {BURST_PLACE_X, BURST_PLACE_Y, BURST_PLACE_Z};
            ModelNode *piece_node = tailon_a_08_debris_first_nodes[i];
            Vector at = {0.0F, 0.0F, 0.0F};
            matrix_load(&map_frames[map_frame_current].to_world);
            burst_node_move_set(place);
            debris_first_set_turn(DEBRIS_TURN);
            matrix_translate_xyz(piece->position.x, piece->position.y,
                                 piece->position.z);
            matrix_current_transform_point(&at.x, &at.x);
            debris_first_piece_turn(ANGLE_RADIANS(piece->turn_y));
            matrix_rotate_x(piece->turn_x);
            matrix_scale(piece->scale, piece->scale, piece->scale);
            piece_node->matrix = matrix_pool_add(&matrix_current);
            piece_node->alpha = 1.0F;
            if (!world_paused) {
                stage_node_light(stage, piece_node);
            }
            node_mesh_queue(model, piece_node, DRAW_GROUP_FRAME);
            // @hack redundant: i % BURST_PIECES equals i in both loops
            //
            // @hack type: access position and velocity through the rows of
            // motion_floats
            if (!world_paused && i % BURST_PIECES == rand() % BURST_PIECES) {
                Particle spark;
                Vector spread;
                particle_reset(&spark);
                spark.size_floats[0] = SPARK_SIZE;
                spark.size_floats[1] = SPARK_SIZE;
                spark.size_floats[2] = 1.0F;
                spark.trail_count = 0;
                spark.life = SPARK_LIFE;
                spark.fall = SPARK_FALL;
                spark.kind = EFFECT_RISING_PUFFS;
                spark.blend = BLEND_MODE_ALPHA;
                spark.color =
                    (((unsigned int)FLOAT_WORD(tailon_a_08_debris_color[0]) &
                      0xff)
                     << 16) |
                    ((unsigned int)FLOAT_WORD(tailon_a_08_debris_color[3])
                     << 24) |
                    (((unsigned int)FLOAT_WORD(tailon_a_08_debris_color[1]) &
                      0xff)
                     << 8) |
                    ((unsigned int)FLOAT_WORD(tailon_a_08_debris_color[2]) &
                     0xff);
                int green = rand();
                int blue = rand();
                spark.color += (rand() % SPARK_TINT_SPREAD) << 16 |
                               (green % SPARK_TINT_SPREAD) << 8 |
                               blue % SPARK_TINT_SPREAD;
                spark.sets_states = 1;
                spark.tinted = 1;
                spark.motion_floats[0][0] = vector_x_ref(out) + at.x;
                spark.motion_floats[0][1] = at.y + out.y;
                spark.motion_floats[0][2] = at.z + out.z;
                spark.motion_floats[0][0] +=
                    (random_fraction() - 0.5F) * SPARK_SPREAD;
                spark.motion_floats[0][1] +=
                    (random_fraction() - 0.5F) * SPARK_SPREAD;
                spark.motion_floats[0][2] +=
                    (random_fraction() - 0.5F) * SPARK_SPREAD;
                spark.model = fade_drag_particles->model;
                spark.meshes = fade_drag_particles->meshes;
                spark.mesh = fade_drag_particles->meshes->first;
                point_set(&spread, 0.0F, 0.0F, 0.0F);
                // @hack redundant: particle_reset already clears velocity, yet
                // the code clears it again here and below
                spark.motion_floats[2][0] = 0.0F;
                spark.motion_floats[2][1] = 0.0F;
                spark.motion_floats[2][2] = 0.0F;
                particle_emit(fade_drag_particles, &spark, &spread.x);
            }
        }
        for (i = 0; i < BURST_PIECES; i++) {
            piece = &tailon_a_08_debris_second[i];
            Vector place = {BURST_PLACE_X, BURST_PLACE_Y, BURST_PLACE_Z};
            ModelNode *piece_node = tailon_a_08_debris_second_nodes[i];
            Vector at = {0.0F, 0.0F, 0.0F};
            matrix_load(&map_frames[map_frame_current].to_world);
            burst_node_move_base(place.x, place.y, place.z);
            matrix_rotate_y_radians(DEBRIS_TURN);
            burst_translate_held(piece->position.x, piece->position.y,
                                 piece->position.z);
            matrix_current_transform_point(&at.x, &at.x);
            debris_second_piece_turn(ANGLE_RADIANS(piece->turn_y));
            debris_second_piece_tilt(piece->turn_x);
            matrix_scale(piece->scale, piece->scale, piece->scale);
            piece_node->matrix = matrix_pool_add(&matrix_current);
            piece_node->alpha = 1.0F;
            if (!world_paused) {
                stage_node_light(stage, piece_node);
            }
            node_mesh_queue(model, piece_node, DRAW_GROUP_FRAME);
            if (!world_paused && i % BURST_PIECES == rand() % BURST_PIECES) {
                Particle spark;
                Vector spread;
                particle_reset(&spark);
                spark.size_floats[0] = SPARK_SIZE;
                spark.size_floats[1] = SPARK_SIZE;
                spark.size_floats[2] = 1.0F;
                spark.trail_count = 0;
                spark.life = SPARK_LIFE;
                spark.fall = SPARK_FALL;
                spark.kind = EFFECT_RISING_PUFFS;
                spark.blend = BLEND_MODE_ALPHA;
                spark.color =
                    (((unsigned int)FLOAT_WORD(tailon_a_08_debris_color[0]) &
                      0xff)
                     << 16) |
                    ((unsigned int)FLOAT_WORD(tailon_a_08_debris_color[3])
                     << 24) |
                    (((unsigned int)FLOAT_WORD(tailon_a_08_debris_color[1]) &
                      0xff)
                     << 8) |
                    ((unsigned int)FLOAT_WORD(tailon_a_08_debris_color[2]) &
                     0xff);
                int green = rand();
                int blue = rand();
                spark.color += (rand() % SPARK_TINT_SPREAD) << 16 |
                               (green % SPARK_TINT_SPREAD) << 8 |
                               blue % SPARK_TINT_SPREAD;
                spark.sets_states = 1;
                spark.tinted = 1;
                spark.motion_floats[0][0] = vector_x_ref(out) + at.x;
                spark.motion_floats[0][1] = at.y + out.y;
                spark.motion_floats[0][2] = at.z + out.z;
                spark.motion_floats[0][0] +=
                    (random_fraction() - 0.5F) * SPARK_SPREAD;
                spark.motion_floats[0][1] +=
                    (random_fraction() - 0.5F) * SPARK_SPREAD;
                spark.motion_floats[0][2] +=
                    (random_fraction() - 0.5F) * SPARK_SPREAD;
                spark.model = fade_drag_particles->model;
                spark.meshes = fade_drag_particles->meshes;
                spark.mesh = fade_drag_particles->meshes->first;
                point_set(&spread, 0.0F, 0.0F, 0.0F);
                spark.motion_floats[2][0] = 0.0F;
                spark.motion_floats[2][1] = 0.0F;
                spark.motion_floats[2][2] = 0.0F;
                particle_emit(fade_drag_particles, &spark, &spread.x);
            }
        }
    }

    if (scene_clock > BEAMS_FROM) {
        Vector forward;
        point_set(&forward, 0.0F, 0.0F, 1.0F);
        if (scene_clock > BEAMS_MOVE_AFTER) {
            Vector goal = {BURST_PLACE_X, BURST_PLACE_Y, BURST_PLACE_Z};
            Vector end = {BEAMS_END_X, BEAMS_END_Y, BEAMS_END_Z};
            Vector toward_place;
            float part;
            if (scene_clock < BEAMS_MOVED) {
                part = (scene_clock - (float)BEAMS_MOVE_AFTER) *
                       (1.0F / (BEAMS_MOVED - BEAMS_MOVE_AFTER));
            } else {
                part = 1.0F;
            }
            if (scene_clock < FLASH_FADED) {
                float start[2] = {point.x, point.y};
                float keep = 1.0F - part;
                point.x = (keep * start[0]) + part * end.x;
                point.y = keep * start[1] + part * end.y;
                point.z = point.z * keep + part * end.z;
            }
            vector_subtract(&toward_place, &goal, &point);
            vector_normalize(&toward_place, &toward_place);
            beam_mix_direction(way, toward_place.x, toward_place.y,
                               toward_place.z, part);

            // @hack redundant: the test always passes here and replaces the
            // length computed from span
            Vector span;
            vector_subtract(&span, &goal, &point);
            tailon_a_08_beam_length = sqrt(vector_dot_inline(&span, &span));
            if (scene_clock >= BEAMS_MOVE_AFTER + 1) {
                if (scene_clock < BEAMS_REGROW) {
                    tailon_a_08_beam_length = 0.0F;
                } else if (scene_clock < FLASH_FIXED) {
                    float grown = scene_clock - (float)BEAMS_REGROW;
                    tailon_a_08_beam_length =
                        (FLOAT_QUOTIENT(
                            grown * grown,
                            (float)((FLASH_FIXED - BEAMS_REGROW) *
                                    (FLASH_FIXED - BEAMS_REGROW)))) *
                        BEAMS_LENGTH;
                } else {
                    tailon_a_08_beam_length = BEAMS_LENGTH;
                }
            }
            if ((unsigned int)FLOAT_WORD((tailon_a_08_beam_length + 1.0F)) >
                BEAMS) {
                tailon_a_08_beam_length = BEAMS - 1;
            }
        }
        float turn;
        float tilt;
        vector_turn_and_tilt(&forward, &way, &tilt, &turn);
        i = 0;
        unsigned int count =
            (unsigned int)FLOAT_WORD((tailon_a_08_beam_length + 1.0F));
        for (; i < count; i++) {
            Vector step;
            ModelNode *beam = tailon_a_08_beam_nodes[i];
            matrix_load(&map_frames[map_frame_current].to_world);
            burst_move_to_point(&point);
            // center beam i at i + 0.5 from point in way's direction
            vector_set_length(&step, &way, i + 0.5F);
            beam_move_by_step(step.x, step.y, step.z);
            float s, c;
            sin_cos_single(turn, &s, &c);
            beam_turn_y_rows(&matrix_current, MATRIX_ROW_Z, MATRIX_ROW_X, s, c);
            matrix_rotate_x_radians(tilt);
            // a quarter turn back about x points the beam's y against its
            // direction
            depth = cos(-QUARTER_TURN_RADIANS);
            height = sin(-QUARTER_TURN_RADIANS);
            beam_turn_x_rows(&matrix_current, height, depth);
            matrix_scale(BEAM_WIDTH, 1.0F, BEAM_WIDTH);
            beam->matrix = matrix_pool_add(&matrix_current);
            beam->alpha = 1.0F;
            if (!world_paused) {
                stage_node_light(stage, beam);
            }
            node_mesh_queue(model, beam, DRAW_GROUP_FRAME);
        }
    }
    matrix_stack_pop();
}

// per move, drift by up to half the set's drift on either side of x and z.
// rotation rates use angle units per move
#define DEBRIS_FIRST_DRIFT 0.08F
#define DEBRIS_SECOND_DRIFT 0.05F
#define DEBRIS_TURN_X_SPEED 0x600
#define DEBRIS_TURN_Y_SPEED 0x500

// @bug logic: rand() gives less than half a turn, so no piece starts turned
// further, whatever the mask allows
void tailon_a_08_debris_scatter(void)
{
    // @hack type: i is declared with __declspec(align(8)), not as a plain
    // unsigned int
    for (__declspec(align(8)) unsigned int i = 0; i < BURST_PIECES; i++) {
        FallingPiece *piece = &tailon_a_08_debris_first[i];
        piece->position.x = random_fraction() - 0.5F;
        piece->position.y = random_fraction() - 0.5F;
        piece->position.z = random_fraction() - 0.5F;
        piece->velocity.x = (random_fraction() - 0.5F) * DEBRIS_FIRST_DRIFT;
        piece->velocity.y = 0.0F;
        piece->velocity.z = (random_fraction() - 0.5F) * DEBRIS_FIRST_DRIFT;
        piece->scale = 1.0F;
        piece->turn_x = rand() & (ANGLE_TURN - 1);
        piece->turn_y = rand() & (ANGLE_TURN - 1);
        piece->turn_x_speed = DEBRIS_TURN_X_SPEED;
        piece->turn_y_speed = DEBRIS_TURN_Y_SPEED;
    }
    for (unsigned int i = 0; i < BURST_PIECES; i++) {
        FallingPiece *piece = &tailon_a_08_debris_second[i];
        piece->position.x = random_fraction() - 0.5F;
        piece->position.y = random_fraction() - 0.5F;
        piece->position.z = random_fraction() - 0.5F;
        piece->velocity.x = (random_fraction() - 0.5F) * DEBRIS_SECOND_DRIFT;
        piece->velocity.y = 0.0F;
        piece->velocity.z = (random_fraction() - 0.5F) * DEBRIS_SECOND_DRIFT;
        piece->scale = 1.0F;
        piece->turn_x = rand() & (ANGLE_TURN - 1);
        piece->turn_y = rand() & (ANGLE_TURN - 1);
        piece->turn_x_speed = DEBRIS_TURN_X_SPEED;
        piece->turn_y_speed = DEBRIS_TURN_Y_SPEED;
    }
}

#define TLNA_17_EMIT_SCENE 0x3e
#define HELI_EMIT_FRAMES 8 // between particles. a power of two
// a particle starts within a box HELI_SPREAD_X by 1 by HELI_SPREAD_Z, centred
// HELI_TOWARD_CAMERA nearer the camera than the point on the unit
#define HELI_TOWARD_CAMERA 7.0F
#define HELI_SPREAD_X 3.0F
#define HELI_SPREAD_Z 4.0F
#define HELI_PARTICLE_SIZE 20.0F
#define HELI_PARTICLE_LIFE 60

void tailon_a_17_scene_3e_emit(void)
{
    Unit *unit = units;
    if (world_paused) {
        return;
    }
    if (scene_current != TLNA_17_EMIT_SCENE) {
        return;
    }
    unsigned int i;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->kind == CHAR_HELI && unit->family == UNIT_CHARACTER) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    if (system_state.frame_count & (HELI_EMIT_FRAMES - 1)) {
        return;
    }
    Vector point;
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current,
                   &unit->matrices[UNIT_OWN_MATRICES + HELI_EMIT_PART],
                   &matrix_current);
    matrix_transform_point(&matrix_current, &point.x,
                           &tailon_a_17_heli_offset.x);
    matrix_pop(1);
    Vector toward;
    toward.x = camera.position.x - point.x;
    toward.y = camera.position.y - point.y;
    toward.z = camera.position.z - point.z;
    vector_set_length(&toward, &toward, HELI_TOWARD_CAMERA);
    point.x += toward.x;
    point.y += toward.y;
    point.z += toward.z;
    point.x += (random_fraction() - 0.5F) * HELI_SPREAD_X;
    point.y += random_fraction() - 0.5F;
    point.z += (random_fraction() - 0.5F) * HELI_SPREAD_Z;
    Particle particle;
    particle_reset(&particle);
    particle.size.x = HELI_PARTICLE_SIZE;
    particle.size.y = HELI_PARTICLE_SIZE;
    particle.size.z = HELI_PARTICLE_SIZE;
    particle.trail_count = 0;
    particle.life = HELI_PARTICLE_LIFE;
    particle.fall = 0.0F;
    particle.kind = EFFECT_RISING_PUFFS;
    particle.blend = BLEND_MODE_ALPHA;
    particle.color = color_pack(tailon_a_17_heli_color);
    particle.position.x = point.x;
    particle.position.y = point.y;
    particle.position.z = point.z;
    particle.sets_states = 1;
    particle.tinted = 1;
    particle.model = fade_drag_particles->model;
    particle.meshes = fade_drag_particles->meshes;
    particle.mesh = fade_drag_particles->meshes->first;
    // @hack redundant: particle_reset already cleared velocity and set
    // tied_to_unit
    particle.velocity.x = 0.0F;
    particle.velocity.y = 0.0F;
    particle.velocity.z = 0.0F;
    particle.tied_to_unit = 1;
    particle.unit = unit;
    particle.fades_near = 0;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle_emit(fade_drag_particles, &particle, &spread.x);
}

#define WP01_EMIT_FROM 80
#define SPIN_RELEASE_CLOCK 0x32a
#define PLAYER_ROOM_CLOCK 0x370
#define TLNA_01_PLAYER_ROOM 42
#define WP01_EMIT_FRAMES 4 // between particles. a power of two
// a particle starts WP01_OUT from tailon_a_01_scene_62_offset, any way about y,
// and then nearer the camera. those emitted before WP01_GROWN_CLOCK are smaller
// and fainter
#define WP01_OUT 2.5F
#define WP01_TOWARD_CAMERA 1.0F
#define WP01_LATE_TOWARD_CAMERA 0.5F
#define WP01_LATE_CLOCK 600
#define WP01_RISE 0.3F
#define WP01_GROWN_CLOCK 140
#define WP01_PARTICLE_SIZE 10.0F
#define WP01_PARTICLE_LIFE 30

void tailon_a_01_scene_62_emit(void)
{
    Unit *unit = units;
    if (world_paused) {
        return;
    }
    if (scene_current != WP01_SCENE) {
        return;
    }
    if (scene_clock < WP01_EMIT_FROM) {
        return;
    }
    if (scene_clock == SPIN_RELEASE_CLOCK) {
        screen_spin_time_released = 1;
        screen_spin_ticks_released = 1;
        bank_sound_start(SPIN_RELEASED_SOUND, SOUND_NO_UNIT);
    }
    if (scene_clock == PLAYER_ROOM_CLOCK) {
        units[0].room = TLNA_01_PLAYER_ROOM;
    }
    unsigned int i;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->kind == SOBJ_TLA_WP01 && unit->family == UNIT_OBJECT) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    Vector point;
    point_set(&point, 0.0F, 0.0F, 0.0F);
    if (system_state.frame_count & (WP01_EMIT_FRAMES - 1)) {
        return;
    }
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    matrix_translate(&tailon_a_01_scene_62_offset.x);
    matrix_rotate_y_radians(random_fraction() * TURN_RADIANS);
    matrix_translate_xyz(WP01_OUT, 0.0F, 0.0F);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    Vector toward;
    toward.x = camera.position.x - point.x;
    toward.y = camera.position.y - point.y;
    toward.z = camera.position.z - point.z;
    if (scene_clock < WP01_LATE_CLOCK) {
        vector_set_length(&toward, &toward, WP01_TOWARD_CAMERA);
    } else {
        vector_set_length(&toward, &toward, WP01_LATE_TOWARD_CAMERA);
    }
    point.x += toward.x;
    point.y += toward.y;
    point.z += toward.z;
    point.y += random_fraction() * WP01_RISE;
    Particle particle;
    particle_reset(&particle);
    particle.size_floats[0] = WP01_PARTICLE_SIZE;
    particle.size_floats[1] = WP01_PARTICLE_SIZE;
    particle.size_floats[2] = 1.0F;
    particle.trail_count = 0;
    particle.life = WP01_PARTICLE_LIFE;
    particle.fall = 0.0F;
    particle.kind = EFFECT_RISING_PUFFS;
    particle.blend = BLEND_MODE_ALPHA;
    Vector color;
    vector_copy(&color, &tailon_a_01_scene_62_color);
    if (scene_clock < WP01_GROWN_CLOCK) {
        float fade = ((float)scene_clock - (float)WP01_EMIT_FROM) *
                     (1.0F / (WP01_GROWN_CLOCK - WP01_EMIT_FROM));
        color.w *= fade;
        particle.size_floats[0] *= fade;
        particle.size_floats[1] *= fade;
    }
    particle.color = color_pack(&color.x);
    particle.position.x = point.x;
    particle.position.y = point.y;
    particle.position.z = point.z;
    particle.sets_states = 1;
    particle.tinted = 1;
    particle.model = fade_drag_particles->model;
    particle.meshes = fade_drag_particles->meshes;
    particle.mesh = fade_drag_particles->meshes->first;
    // @hack redundant: particle_reset already cleared velocity and set
    // tied_to_unit
    particle.velocity.x = 0.0F;
    particle.velocity.y = 0.0F;
    particle.velocity.z = 0.0F;
    particle.tied_to_unit = 1;
    particle.unit = unit;
    particle.fades_near = 0;
    Vector spread;
    point_set(&spread, 0.0F, 0.0F, 0.0F);
    particle_emit(fade_drag_particles, &particle, &spread.x);
}

// return 1 while the player is in one of the boxes, which stand in the map
// frame. a negative size ends them
int player_in_fog_box(void)
{
    int inside = 0;
    TurnedBox boxes[2] = {
        {{326.78F, 10.0F, -102.11F},
         {14.83F, 15.0F, 11.42F},
         {0.0F, 87.77F, 0.0F}},
        {{0.0F, 0.0F, 0.0F}, {-1.0F, -1.0F, -1.0F}, {0.0F, 0.0F, 0.0F}},
    };
    Vector point;
    Vector turned;
    Vector offset;
    const float *from = units[0].position;
    point_transform_inline(&point.x, from,
                           &map_frames[map_frame_current].from_world);
    TurnedBox *box = boxes;
    while (box->size[0] >= 0.0F) {
        float angle_x = box->angles[0];
        float angle_y = box->angles[1];
        float angle_z = box->angles[2];
        Vector size;
        size.x = box->size[0];
        size.y = box->size[1];
        size.z = box->size[2];
        offset.x = point.x - box->corner[0];
        offset.y = point.y - box->corner[1];
        offset.z = point.z - box->corner[2];
        // @hack redundant: a w that matrix_transform_direction never reads
        offset.w = 1.0F;
        matrix_push_base();
        matrix_rotate_y(angle_from_degrees(angle_y));
        matrix_rotate_x(angle_from_degrees(angle_x));
        matrix_rotate_z(angle_from_degrees(angle_z));
        matrix_invert_rigid();
        matrix_transform_direction(&matrix_current, &turned.x, &offset.x);
        matrix_pop(1);
        // @bug logic: the upper bounds test the offset before its turn into the
        // box, and the lower bounds after it
        if (!(offset.x > size.x || turned.x < 0.0F || offset.y > size.y ||
              turned.y < 0.0F || offset.z > size.z || turned.z < 0.0F)) {
            inside = 1;
            break;
        }
        box++;
    }
    return inside;
}

#define PROXIMITY_FOG_START -50.0F

void tailon_a_proximity_fog_apply(void)
{
    if (scene_current != SCENE_NONE) {
        return;
    }
    if (player_in_fog_box()) {
        return;
    }
    if (!saved_game.event_flags[THIRD_FOG_FLAG]) {
        // @bug uninitialized: fog_apply sends the stack's leftover alpha and
        // density to the device
#ifdef NGB_ARM64
        Fog fog = {}; // a linear fog uses neither
#else
        Fog fog;
#endif
        float far_share =
            1.0F - saved_game.proximity_level * (1.0F / PROXIMITY_LEVEL_FULL);
        fog.color[0] =
            lerp_weighted(tailon_a_proximity_fogs[NEAR_FOG].color[0],
                          tailon_a_proximity_fogs[FAR_FOG].color[0], far_share);
        fog.color[1] =
            lerp_weighted(tailon_a_proximity_fogs[NEAR_FOG].color[1],
                          tailon_a_proximity_fogs[FAR_FOG].color[1], far_share);
        fog.color[2] =
            lerp_weighted(tailon_a_proximity_fogs[NEAR_FOG].color[2],
                          tailon_a_proximity_fogs[FAR_FOG].color[2], far_share);
        fog.mode = D3DFOG_LINEAR;
        fog.start = PROXIMITY_FOG_START;
        fog.end =
            lerp_weighted(tailon_a_proximity_fogs[NEAR_FOG].end,
                          tailon_a_proximity_fogs[FAR_FOG].end, far_share);
        fog_state.current = fog;
    } else {
        fog_state.current = tailon_a_proximity_fogs[THIRD_FOG];
    }
    fog_set(&fog_state.current);
    fog_apply();
}

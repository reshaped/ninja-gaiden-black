// flakes, which fall, tumble or come to rest in boxes

#include <d3d8.h>
#include <d3d8types.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "game/play.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/flakes.h"
#include "stage/piece/shown.h"
#include "stage/piece/store.h"
#include "stage/stage.h"

#define FLAKES_DEFAULTS 8 // the default sets. set 0 can't be named
#define FLAKES_DEFAULT_COUNT 64 // the flakes of each

// the rows of flakes_handlers
#define FLAKES_WITHOUT_TABLES 0
#define FLAKES_WITH_TABLES 1
#define FLAKES_ROWS 2

#define FLAKE_FALL 0.005F // taken off a flake's y velocity each step

// a box that flakes come to rest in
struct FlakeBox {
    Matrix matrix; // from the world to the box's axes, about its centre
    BoxPlacement placement;
};

struct Flake {
    float position[3];
    char pad_c[4];
    float velocity[3]; // added to position each step
    char pad_1c[4];
    // flake_matrix turns y by [1], x by [0] plus a quarter turn and y by [2]
    int angles[3];
    int turns[3]; // added to angles each step
    float scale_x;
    float scale_z;
    float drag; // the share of its y velocity a flake loses each step
    int unk_44; // cleared each step, and read by nothing
    unsigned int age; // the steps since it started
    unsigned int period; // the age at which it starts again
};

enum FlakeKind {
    FLAKES_FALLING,
    FLAKES_LANDING, // coming to rest in the set's boxes
    FLAKES_TUMBLING,
    FLAKE_KINDS
};

// a PIECE_FLAKES piece's data. boxes and period are offsets in the map file's
// data until built is set, and addresses after
struct FlakeSet {
    int built;
    int random; // set to start at random places in the random tables
    unsigned int count; // up to FLAKES_DEFAULT_COUNT, unchecked
    int index; // -1 to -7, for a default set. pieces may share one
    float sphere_radius; // the node is scaled to give its mesh this radius
    FlakeKind kind;
    unsigned int box_count;
    FlakeBox *boxes;
    // the stage model's random tables, or null for one that isn't of
    // RANDOM_TABLE_MASK + 1 numbers
    int *ints;
    float *floats;
    int int_index; // the last places read in them
    int float_index;
    unsigned int *period; // the steps a flake lasts
    Flake *flakes;
};
#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<FlakeSet, 5> flake_set_record = {
    56,
    {{28, offsetof(FlakeSet, boxes), sizeof(FlakeBox), 24},
     {32, offsetof(FlakeSet, ints)},
     {36, offsetof(FlakeSet, floats)},
     {48, offsetof(FlakeSet, period), 4},
     {52, offsetof(FlakeSet, flakes)}}};
#endif

// a kind's start of its flakes, from the first, or its step of one flake.
// nothing reads stage_index
typedef void (*FlakeHandler)(Flake *flake, FlakeSet *set, StagePiece *pieces,
                             int stage_index, int index);

void flakes_kind_start(Flake *flake, FlakeSet *set, StagePiece *pieces,
                       int stage_index, int index);
void flakes_random_take(Stage *stage, int index, FlakeSet *set);
void flakes_step(Flake *flake, FlakeSet *set, StagePiece *pieces,
                 int stage_index, int index);
void flakes_queue(StagePiece *pieces, int index, FlakeSet *set);
void flakes_draw(FlakeSet *set, Material *material);
void flakes_start(Flake *flake, FlakeSet *set, StagePiece *pieces,
                  int stage_index, int index);
void flake_start(FlakeSet *set, Flake *flake, const float *origin);
void flake_step(Flake *flake, FlakeSet *set, StagePiece *pieces,
                int stage_index, int index);
void flakes_start_without_tables(Flake *flake, FlakeSet *set,
                                 StagePiece *pieces, int stage_index,
                                 int index);
void landing_flakes_start(Flake *flake, FlakeSet *set, StagePiece *pieces,
                          int stage_index, int index);
void landing_flake_step(Flake *flake, FlakeSet *set, StagePiece *pieces,
                        int stage_index, int index);
void tumbling_flakes_start(Flake *flake, FlakeSet *set, StagePiece *pieces,
                           int stage_index, int index);
void tumbling_flake_start(FlakeSet *set, Flake *flake, const float *origin);
void tumbling_flake_step(Flake *flake, FlakeSet *set, StagePiece *pieces,
                         int stage_index, int index);

// move *index on, round the table, and return the number there
inline int random_table_next_int(int *table, int *index)
{
    *index = (*index + 1) & RANDOM_TABLE_MASK;
    return table[*index];
}
inline float random_table_next_float(float *table, int *index)
{
    *index = (*index + 1) & RANDOM_TABLE_MASK;
    return table[*index];
}

static void flake_handler_none(Flake *flake, FlakeSet *set, StagePiece *pieces,
                               int stage_index, int index)
{
}

FlakeHandler flakes_handlers[FLAKES_ROWS][FLAKE_KINDS] = {
    {flakes_start_without_tables, flakes_start_without_tables,
     flake_handler_none},
    {flakes_start, landing_flakes_start, tumbling_flakes_start},
};

FlakeHandler flake_steps_without_tables[FLAKE_KINDS] = {
    flake_handler_none,
    flake_handler_none,
    flake_handler_none,
};

FlakeHandler flake_steps[FLAKE_KINDS] = {
    flake_step,
    landing_flake_step,
    tumbling_flake_step,
};

Flake flakes_defaults[FLAKES_DEFAULTS][FLAKES_DEFAULT_COUNT];

// default set -index, or null for an index not from -1 to -7
#define DEFAULT_FLAKES(index)                                                  \
    ((index) < 0 && (0U - (unsigned int)(index)) <                             \
                        sizeof(flakes_defaults) / sizeof(flakes_defaults[0])   \
         ? flakes_defaults[0U - (unsigned int)(index)]                         \
         : 0)

static inline void flake_box_prepend(Matrix *matrix, const Matrix *transform)
{
    matrix_product(matrix, transform, matrix);
}

void piece_flakes_start(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(stage->pieces, stage_index, index);
#ifdef NGB_ARM64
    piece->flakes =
        ngb::bind_record<flake_set_record>((Pack *)map_file, piece->data);
#endif
    FlakeSet *set = piece->flakes;
    stage->pieces[index].kind = PIECE_FLAKES;
    if (!set->built) {
        if (set->boxes) {
            set->boxes = (FlakeBox *)((char *)set->boxes + map_file_base());
        }
        if (set->period) {
            set->period =
                (unsigned int *)((char *)set->period + map_file_base());
        }
        FlakeBox *box = set->boxes;
        for (unsigned int i = 0; i < set->box_count; i++, box++) {
            __declspec(align(16)) Matrix turn;
            Matrix *matrix = &box->matrix;
            matrix_base_get(matrix);
            matrix->m[12] = box->placement.extent[0] * -0.5F;
            matrix->m[13] = box->placement.extent[1] * -0.5F;
            matrix->m[14] = box->placement.extent[2] * -0.5F;
            matrix_base_get(&turn);
            matrix_rotate_z_angle_in(
                &turn, angle_from_degrees_negated(box->placement.angles[2]));
            matrix_rotate_x_angle_in(
                &turn, angle_from_degrees_negated(box->placement.angles[0]));
            matrix_rotate_y_angle_in(
                &turn, angle_from_degrees_negated(box->placement.angles[1]));
            flake_box_prepend(matrix, &turn);
            matrix_base_get(&turn);
            turn.m[12] = -box->placement.position[0];
            turn.m[13] = -box->placement.position[1];
            turn.m[14] = -box->placement.position[2];
            flake_box_prepend(matrix, &turn);
        }
        set->built = 1;
    }
    int flake_index = set->index;
    Flake *flake = DEFAULT_FLAKES(flake_index);
    // @hack link: the body of flakes_random_take written out, not called
    if (piece->used) {
        RandomTables tables;
        if (model_file_random_tables(&tables, stage->model->file)) {
            set->ints = tables.ints_mask == RANDOM_TABLE_MASK ? tables.ints : 0;
            set->floats =
                tables.floats_mask == RANDOM_TABLE_MASK ? tables.floats : 0;
        }
    }
    flakes_kind_start(flake, set, stage->pieces, stage_index, index);
    piece_flakes_step(stage, stage_index, index);
}

void flakes_kind_start(Flake *flake, FlakeSet *set, StagePiece *pieces,
                       int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    if (set->random) {
        set->int_index = rand() & RANDOM_TABLE_MASK;
        set->float_index = rand() & RANDOM_TABLE_MASK;
    }
    if (set->ints && set->floats) {
        flakes_handlers[FLAKES_WITH_TABLES][set->kind](flake, set, pieces,
                                                       stage_index, index);
    } else {
        flakes_handlers[FLAKES_WITHOUT_TABLES][set->kind](flake, set, pieces,
                                                          stage_index, index);
    }
}

void piece_flakes_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    FlakeSet *set = piece->flakes;
    Mesh *mesh = model_file_mesh(stage->model->file, piece->mesh);
    if (mesh) {
        piece->node->scale = set->sphere_radius / mesh->sphere.w;
    }
    // @hack redundant: a second piece->used test repeats the one above
    if (piece->used) {
        flakes_random_take(stage, index, set);
        int flake_index = set->index;
        set->flakes = DEFAULT_FLAKES(flake_index);
        flakes_step(set->flakes, set, stage->pieces, stage_index, index);
        flakes_queue(stage->pieces, index, set);
    }
}

// take the stage model's random tables for the set. a model without any leaves
// the set's as they were
void flakes_random_take(Stage *stage, int index, FlakeSet *set)
{
    if (!stage->pieces[index].used) {
        return;
    }
    RandomTables tables;
    if (model_file_random_tables(&tables, stage->model->file)) {
        set->ints = tables.ints_mask == RANDOM_TABLE_MASK ? tables.ints : 0;
        set->floats =
            tables.floats_mask == RANDOM_TABLE_MASK ? tables.floats : 0;
    }
}

void flakes_step(Flake *flake, FlakeSet *set, StagePiece *pieces,
                 int stage_index, int index)
{
    if (!pieces[index].used) {
        return;
    }
    if (world_paused) {
        return;
    }
    if (set->ints && set->floats) {
        for (unsigned int i = 0; i < set->count; i++) {
            flake[i].unk_44 = 0;
            flake_steps[set->kind](&flake[i], set, pieces, stage_index, index);
        }
    } else {
        for (unsigned int i = 0; i < set->count; i++) {
            flake[i].unk_44 = 0;
            flake_steps_without_tables[set->kind](&flake[i], set, pieces,
                                                  stage_index, index);
        }
    }
}

void flake_matrix(const Flake *flake, Matrix *matrix)
{
    matrix_base_get(matrix);
    const int &angle_y = flake->angles[1];
    matrix_rotate_y_angle_in(matrix, angle_y);
    const int &angle_x = flake->angles[0] + ANGLE_TURN / 4;
    matrix_rotate_x_angle_in(matrix, angle_x);
    const int &angle_y_after = flake->angles[2];
    matrix_rotate_y_angle_in(matrix, angle_y_after);
    float *m = matrix->m;
    m[0] *= flake->scale_x;
    m[8] *= flake->scale_z;
    m[1] *= flake->scale_x;
    m[9] *= flake->scale_z;
    m[2] *= flake->scale_x;
    m[10] *= flake->scale_z;
    m[12] = flake->position[0];
    m[13] = flake->position[1];
    m[14] = flake->position[2];
}

void flakes_queue(StagePiece *pieces, int index, FlakeSet *set)
{
    if (!pieces[index].used) {
        return;
    }
    PassStates **list = &pieces[index].node->states;
    PassStates *states = pass_states_find_or_add(list, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(
        states->draw, command, STATE_CALL_WITH_MATERIAL, STATE_STAGE_MATERIAL,
        (StateWord)STATE_MATERIAL_CALLBACK(flakes_draw), (StateWord)set);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// draw the flakes as a part of the node draws: all but the last here, and the
// last by the part's own draw, with the world set here
void flakes_draw(FlakeSet *set, Material *material)
{
    // alternate two matrices because world_set_cached compares addresses
    //
    // @bug memory: state_cache retains a stack address. after an odd count of
    // at least three flakes, the next part can draw its first flake at the
    // previous part's last position
    __declspec(align(16)) Matrix matrices[2];
    // @hack spelling: the first pass sets started. the loop tests this flag
    // instead of i != 0
    bool started = false;
    unsigned int stage = material->stage_count;
    if (stage < D3DTSS_MAXSTAGES) {
        texture_set_cached(stage, 0);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
    Flake *flake = set->flakes;
    for (unsigned int i = 0; i < set->count; i++, flake++) {
        if (started) {
            D3DDevice_DrawIndexedVertices(
                D3DPT_TRIANGLESTRIP,
                material->index_bytes / sizeof(unsigned short),
                MATERIAL_INDICES(material->run->indices, material->index_offset,
                                 material->index_bytes));
        } else {
            started = true;
        }
        Matrix *matrix = &matrices[i & 1];
        flake_matrix(flake, matrix);
        world_set_cached(matrix);
    }
}

// start the flakes, each at a random age
void flakes_start(Flake *flake, FlakeSet *set, StagePiece *pieces,
                  int stage_index, int index)
{
    const float *origin = &pieces[index].position.x;
    for (unsigned int i = 0; i < set->count; i++) {
        flake[i].age = random_table_next_int(set->ints, &set->int_index);
        flake_start(set, &flake[i], origin);
    }
}

// the most taken off a flake's scales, which are 1
#define FLAKE_SCALE_X_SPREAD 0.5F
#define FLAKE_SCALE_Z_SPREAD 0.3F
#define FLAKE_DRAG 0.25F
#define FLAKE_DRAG_SPREAD 0.03F // the most a drag is off it, either way
#define FLAKE_DRIFT 0.015F // the most it starts along x or z, either way
#define FLAKE_START_FALL (-0.02F)
// random turn masks. only tumbling flakes use the full range about x
#define FLAKE_TURN_MASK 0x3ff
#define FLAKE_TILT_MASK 0xff

// start at a random point in a cube centered on origin with half-width
// origin[3]. wrap age to the period and advance by that many steps
void flake_start(FlakeSet *set, Flake *flake, const float *origin)
{
    float radius = origin[3];
    unsigned int period = *set->period;
    flake->age %= period;
    flake->period = period;
    flake->scale_x =
        1.0F - random_table_next_float(set->floats, &set->float_index) *
                   FLAKE_SCALE_X_SPREAD;
    flake->scale_z =
        1.0F - random_table_next_float(set->floats, &set->float_index) *
                   FLAKE_SCALE_Z_SPREAD;
    flake->drag = random_table_next_float(set->floats, &set->float_index) *
                      (2.0F * FLAKE_DRAG_SPREAD) +
                  FLAKE_DRAG - FLAKE_DRAG_SPREAD;
    flake->position[0] =
        (random_table_next_float(set->floats, &set->float_index) * 2.0F -
         1.0F) *
            radius +
        origin[0];
    flake->position[1] =
        (random_table_next_float(set->floats, &set->float_index) * 2.0F -
         1.0F) *
            radius +
        origin[1];
    flake->position[2] =
        (random_table_next_float(set->floats, &set->float_index) * 2.0F -
         1.0F) *
            radius +
        origin[2];
    flake->velocity[0] =
        random_table_next_float(set->floats, &set->float_index) *
            (2.0F * FLAKE_DRIFT) -
        FLAKE_DRIFT;
    flake->velocity[1] = FLAKE_START_FALL;
    flake->velocity[2] =
        random_table_next_float(set->floats, &set->float_index) *
            (2.0F * FLAKE_DRIFT) -
        FLAKE_DRIFT;
    flake->angles[0] =
        random_table_next_int(set->ints, &set->int_index) & (ANGLE_TURN - 1);
    flake->angles[1] =
        random_table_next_int(set->ints, &set->int_index) & (ANGLE_TURN - 1);
    flake->angles[2] =
        random_table_next_int(set->ints, &set->int_index) & (ANGLE_TURN - 1);
    flake->turns[0] =
        random_table_next_int(set->ints, &set->int_index) & FLAKE_TILT_MASK;
    flake->turns[1] =
        random_table_next_int(set->ints, &set->int_index) & FLAKE_TURN_MASK;
    flake->turns[2] =
        random_table_next_int(set->ints, &set->int_index) & FLAKE_TURN_MASK;
    float age = (float)flake->age;
    flake->position[0] = age * flake->velocity[0] + flake->position[0];
    flake->position[1] = age * flake->velocity[1] + flake->position[1];
    flake->position[2] = age * flake->velocity[2] + flake->position[2];
}

// move flake on, or start it again once it has lasted its period
void flake_step(Flake *flake, FlakeSet *set, StagePiece *pieces,
                int stage_index, int index)
{
    flake->age++;
    if (flake->age >= flake->period) {
        // @hack redundant: the age wrapped, as flake_start does too
        flake->age %= flake->period;
        flake_start(set, flake, &pieces[index].position.x);
        return;
    }
    flake->position[0] += flake->velocity[0];
    flake->position[1] += flake->velocity[1];
    flake->position[2] += flake->velocity[2];
    flake->velocity[1] -= flake->drag * flake->velocity[1] + FLAKE_FALL;
    flake->angles[0] += flake->turns[0];
    flake->angles[1] += flake->turns[1];
    flake->angles[2] += flake->turns[2];
}

void flakes_start_without_tables(Flake *flake, FlakeSet *set,
                                 StagePiece *pieces, int stage_index, int index)
{
    for (unsigned int i = 0; i < set->count; i++) {
        flake[i].age = rand();
    }
}

void landing_flakes_start(Flake *flake, FlakeSet *set, StagePiece *pieces,
                          int stage_index, int index)
{
    flakes_start(flake, set, pieces, stage_index, index);
}

// step the flake, then stop it if it lands in a box
void landing_flake_step(Flake *flake, FlakeSet *set, StagePiece *pieces,
                        int stage_index, int index)
{
    __declspec(align(16)) Matrix saved;
    flake_step(flake, set, pieces, stage_index, index);
    matrix_current_get(&saved);
    // @hack redundant: a load that each box's matrix replaces unread
    matrix_load_base();
    FlakeBox *box = set->boxes;
    for (unsigned int i = 0; i < set->box_count; i++, box++) {
        bool inside = true;
        Vector local;
        matrix_load(&box->matrix);
        matrix_current_transform_point(&local.x, flake->position);
        if (local.x < 0.0F) {
            local.x = -local.x;
        }
        if (local.y < 0.0F) {
            local.y = -local.y;
        }
        if (local.z < 0.0F) {
            local.z = -local.z;
        }
        if (local.x > box->placement.extent[0] * 0.5F) {
            inside = false;
        }
        if (local.y > box->placement.extent[1] * 0.5F) {
            inside = false;
        }
        if (local.z > box->placement.extent[2] * 0.5F) {
            inside = false;
        }
        if (inside) {
            flake->velocity[0] = 0.0F;
            flake->velocity[1] = 0.0F;
            flake->velocity[2] = 0.0F;
            flake->turns[0] = 0;
            flake->turns[1] = 0;
            flake->turns[2] = 0;
            break;
        }
    }
    matrix_load(&saved);
}

void nothing(void)
{
}

void tumbling_flakes_start(Flake *flake, FlakeSet *set, StagePiece *pieces,
                           int stage_index, int index)
{
    const float *origin = &pieces[index].position.x;
    for (unsigned int i = 0; i < set->count; i++) {
        flake[i].age = random_table_next_int(set->ints, &set->int_index);
        tumbling_flake_start(set, &flake[i], origin);
    }
}

// like flake_start, except rotation around x can be as fast as the other axes
//
// @hack link: extracting a shared helper renumbers the globals and changes
// trail_haze_queue
void tumbling_flake_start(FlakeSet *set, Flake *flake, const float *origin)
{
    float radius = origin[3];
    unsigned int period = *set->period;
    flake->age %= period;
    flake->period = period;
    flake->scale_x =
        1.0F - random_table_next_float(set->floats, &set->float_index) *
                   FLAKE_SCALE_X_SPREAD;
    flake->scale_z =
        1.0F - random_table_next_float(set->floats, &set->float_index) *
                   FLAKE_SCALE_Z_SPREAD;
    flake->drag = random_table_next_float(set->floats, &set->float_index) *
                      (2.0F * FLAKE_DRAG_SPREAD) +
                  FLAKE_DRAG - FLAKE_DRAG_SPREAD;
    flake->position[0] =
        (random_table_next_float(set->floats, &set->float_index) * 2.0F -
         1.0F) *
            radius +
        origin[0];
    flake->position[1] =
        (random_table_next_float(set->floats, &set->float_index) * 2.0F -
         1.0F) *
            radius +
        origin[1];
    flake->position[2] =
        (random_table_next_float(set->floats, &set->float_index) * 2.0F -
         1.0F) *
            radius +
        origin[2];
    flake->velocity[0] =
        random_table_next_float(set->floats, &set->float_index) *
            (2.0F * FLAKE_DRIFT) -
        FLAKE_DRIFT;
    flake->velocity[1] = FLAKE_START_FALL;
    flake->velocity[2] =
        random_table_next_float(set->floats, &set->float_index) *
            (2.0F * FLAKE_DRIFT) -
        FLAKE_DRIFT;
    flake->angles[0] =
        random_table_next_int(set->ints, &set->int_index) & (ANGLE_TURN - 1);
    flake->angles[1] =
        random_table_next_int(set->ints, &set->int_index) & (ANGLE_TURN - 1);
    flake->angles[2] =
        random_table_next_int(set->ints, &set->int_index) & (ANGLE_TURN - 1);
    flake->turns[0] =
        random_table_next_int(set->ints, &set->int_index) & FLAKE_TURN_MASK;
    flake->turns[1] =
        random_table_next_int(set->ints, &set->int_index) & FLAKE_TURN_MASK;
    flake->turns[2] =
        random_table_next_int(set->ints, &set->int_index) & FLAKE_TURN_MASK;
    float age = (float)flake->age;
    flake->position[0] = age * flake->velocity[0] + flake->position[0];
    flake->position[1] = age * flake->velocity[1] + flake->position[1];
    flake->position[2] = age * flake->velocity[2] + flake->position[2];
}

// flake_step, slowed across its flat too, so a flake slides the way it tilts
void tumbling_flake_step(Flake *flake, FlakeSet *set, StagePiece *pieces,
                         int stage_index, int index)
{
    flake->age++;
    if (flake->age >= flake->period) {
        // @hack redundant: the age brought below the period, where
        // tumbling_flake_start does the same
        flake->age %= flake->period;
        tumbling_flake_start(set, flake, &pieces[index].position.x);
        return;
    }
    float sine_tilt, cosine_tilt, sine_turn, cosine_turn;
    // @hack spelling: tilt converted in parentheses C doesn't need, then taken
    // to radians for sin_cos, not passed to angle_sin_cos
    float tilt = ((float)flake->angles[0]);
    sin_cos(tilt * ANGLE_TO_RADIANS, &sine_tilt, &cosine_tilt);
    angle_sin_cos(flake->angles[1], &sine_turn, &cosine_turn);
    flake->angles[0] += flake->turns[0];
    flake->angles[1] += flake->turns[1];
    flake->angles[2] += flake->turns[2];
    // the flake's own y axis, which is square to its flat
    float x = sine_turn * cosine_tilt;
    float y = -sine_tilt;
    float z = cosine_turn * cosine_tilt;
    float yz = (flake->velocity[1] * y + (flake->velocity[2] * z));
    float push = ((flake->velocity[0] * x) + yz) * flake->drag;
    flake->position[0] += flake->velocity[0];
    flake->position[1] += flake->velocity[1];
    flake->position[2] += flake->velocity[2];
    flake->velocity[0] -= push * x;
    flake->velocity[1] -= push * y;
    flake->velocity[2] -= push * z;
    flake->velocity[1] -= flake->velocity[1] * flake->drag + FLAKE_FALL;
}

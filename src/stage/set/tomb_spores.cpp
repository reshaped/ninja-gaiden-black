// STG_TOMB_02's and _05's spores, with the plane drawn over the view as they
// fall, and the glow of the SOBJ_GL_EVENT objects

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/mode.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/billboard.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/piece.h"
#include "stage/piece/flare.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/tomb_spores/values.inc"

// in a cluster, the spores from FALLING_FACING or RISING_FACING on face the
// camera, and take the spore_meshes in turn. the rest tumble
#define CLUSTER_SPORES 7
#define FALLING_FACING (CLUSTER_SPORES - 1)
#define RISING_FACING 2
// the spores fall and rise while these signals of STG_TOMB_05 are up
#define FALL_SIGNAL 1
#define RISE_SIGNAL 2
// in frames. a falling cluster's first two lives are random instead
#define SPORE_LIFE 600
#define FADE_FRAMES 30
#define MESH_FRAMES 3 // the frames a spore keeps each of spore_meshes
// vertical speed lost per frame by a tumbling spore
#define SPORE_FALL 0.00163F
#define TURN_SPEED_MASK 0x3ff
// the plane takes spore_meshes from PLANE_MESH_FIRST up to the one before
// PLANE_MESH_END in turn
#define PLANE_MESH_FIRST 3
#define PLANE_MESH_END 13
// how far from its cluster's first spore each other one starts. it is up to
// half a spread either way along x and z
#define BELOW_SPREAD 15.0F
#define MIDDLE_SPREAD 2.0F // for a spore that tumbles
#define FACING_SPREAD 4.0F // for one that faces the camera
// size above the least: up to 1 for a tumbling spore, up to FACING_SIZE_SPREAD
// for one that faces the camera
#define SPORE_SIZE_LEAST 0.5F
#define FACING_SIZE_SPREAD 3.0F
// growth per frame for camera-facing spores
#define FACING_GROWTH 0.05F

// a cluster's first spore takes one of spore_first_meshes, at random. each
// other one that tumbles takes one of spore_middle_meshes
#define MESH_CHOICES 4
int spore_first_meshes[MESH_CHOICES] = {
#include "stage/set/tomb_spores/spore_first_meshes.inc"
};

int spore_middle_meshes[MESH_CHOICES] = {
#include "stage/set/tomb_spores/spore_middle_meshes.inc"
};

#define SPORE_MESHES 21
int spore_meshes[SPORE_MESHES] = {
#include "stage/set/tomb_spores/spore_meshes.inc"
};

// the light rule (lighting/node_light.h) of each stage's SOBJ_GL_EVENT
unsigned short tomb_02_gl_event_rule[4] = {
#include "stage/set/tomb_spores/tomb_02_gl_event_rule.inc"
};

unsigned short tomb_05_gl_event_rule[4] = {
#include "stage/set/tomb_spores/tomb_05_gl_event_rule.inc"
};

// the place in spore_meshes of the plane's mesh
int tomb_spores_plane_mesh_index = TOMB_SPORES_PLANE_MESH_INDEX_INITIAL;

// red, green and blue, at a level of 1
float tomb_gl_event_glow_color[3] = {
#include "stage/set/tomb_spores/tomb_gl_event_glow_color.inc"
};

int unread_4414c0 = UNREAD_INT_INITIAL;

Spore tomb_spores[TOMB_SPORES_STARTED];

// the glow uses the first GLOW_FLARES pieces of each mesh
#define GLOW_FLARE_MESH 0x2d
#define GLOW_SECOND_MESH 0x2e
#define GLOW_THIRD_MESH 0x2f
#define GLOW_FOURTH_MESH 0x30
#define GLOW_FLARES 4

// flares for GLOW_FLARE_MESH pieces, null for pieces of other kinds
Flare *tomb_gl_event_flares[GLOW_FLARES];

ModelNode *tomb_spore_nodes[TOMB_SPORES];

ModelNode *tomb_spores_plane_node;

// scene_current as the start or the falling draw last found it
unsigned short tomb_spores_previous_scene;

void tomb_spores_plane_draw(Model *model);

inline void spore_move(Spore *spore)
{
    vector_add(&spore->position, &spore->position, &spore->velocity);
    spore->turn_x += spore->turn_x_speed;
    spore->turn_y += spore->turn_y_speed;
}

inline void spore_mesh_next(Spore *spore)
{
    if (++spore->mesh_index == SPORE_MESHES) {
        spore->mesh_index = 0;
    }
    spore->mesh = spore_meshes[spore->mesh_index];
}

#define FALL_DEPTH 35.0F // how far down a cluster's first spore starts
// its place and its drift vary by up to half of these either way
#define FALL_SPREAD 6.0F // along x and z
#define FALL_HEIGHT 2.0F // along y
#define FALL_DRIFT 0.05F // the velocity along x and z
#define MIDDLE_DRIFT 0.03F // what the next five add to that velocity
#define LAST_BELOW_LEAST 10.0F // minimum extra depth of spore seven
#define LAST_SIZE_LEAST 10.0F
#define RANDOM_LIFE_LEAST 60

// start the cluster of seven at spores, with one life for all. the life is
// random until the first spore is warmed
void spore_cluster_start_falling(Spore *spores)
{
    Spore *first = &spores[0];
    first->position.x = (random_fraction() - 0.5F) * FALL_SPREAD;
    first->position.y = (random_fraction() - 0.5F) * FALL_HEIGHT - FALL_DEPTH;
    first->position.z = (random_fraction() - 0.5F) * FALL_SPREAD;
    first->velocity.x = (random_fraction() - 0.5F) * FALL_DRIFT;
    first->velocity.y = 0.0F;
    first->velocity.z = (random_fraction() - 0.5F) * FALL_DRIFT;
    first->size = random_fraction() + SPORE_SIZE_LEAST;
    if (first->warmed) {
        first->life = first->frames_left = SPORE_LIFE;
    } else {
        first->life = first->frames_left =
            rand() % SPORE_LIFE + RANDOM_LIFE_LEAST;
    }
    first->mesh = spore_first_meshes[rand() % MESH_CHOICES];
    first->turn_x = rand();
    first->turn_y = rand();
    first->turn_x_speed = rand() & TURN_SPEED_MASK;
    first->turn_y_speed = rand() & TURN_SPEED_MASK;
    for (int i = 1; i < FALLING_FACING; i++) {
        Spore *spore = &spores[i];
        vector_copy3(&spore->position, &first->position);
        vector_copy3(&spore->velocity, &first->velocity);
        spore->position.y -= random_fraction() * BELOW_SPREAD;
        spore->position.x += (random_fraction() - 0.5F) * MIDDLE_SPREAD;
        spore->position.z += (random_fraction() - 0.5F) * MIDDLE_SPREAD;
        spore->velocity.x += (random_fraction() - 0.5F) * MIDDLE_DRIFT;
        spore->velocity.z += (random_fraction() - 0.5F) * MIDDLE_DRIFT;
        spore->size = random_fraction() + SPORE_SIZE_LEAST;
        spore->life = spore->frames_left = first->frames_left;
        spore->mesh = spore_middle_meshes[rand() % MESH_CHOICES];
        spore->turn_x = rand();
        spore->turn_y = rand();
        spore->turn_x_speed = rand() & TURN_SPEED_MASK;
        spore->turn_y_speed = rand() & TURN_SPEED_MASK;
    }
    Spore *last = &spores[FALLING_FACING];
    vector_copy3(&last->position, &first->position);
    vector_copy3(&last->velocity, &first->velocity);
    last->position.y -= random_fraction() * BELOW_SPREAD + LAST_BELOW_LEAST;
    last->position.x += (random_fraction() - 0.5F) * FACING_SPREAD;
    last->position.z += (random_fraction() - 0.5F) * FACING_SPREAD;
    last->size = random_fraction() * FACING_SIZE_SPREAD + LAST_SIZE_LEAST;
    last->life = last->frames_left = first->frames_left;
    last->mesh_index = rand() % SPORE_MESHES;
    last->mesh = spore_meshes[last->mesh_index];
    last->turn_x = 0;
    last->turn_y = 0;
    last->turn_x_speed = 0;
    last->turn_y_speed = 0;
}

#define FALLING_FACING_ALPHA 0.5F

// a spore that faces the camera fades out as its life ends. one that tumbles
// fades in as a life of SPORE_LIFE starts
void spore_queue_falling(Spore *spore, int index, Stage *stage)
{
    Model *model = stage->model;
    matrix_load_base();
    matrix_translate(&spore->position.x);
    matrix_scale(spore->size, spore->size, spore->size);
    int place = index % CLUSTER_SPORES;
    if (place >= FALLING_FACING) {
        matrix_rotate_y(camera.angle_y & (ANGLE_TURN - 1));
        matrix_rotate_x(-camera.angle_x & (ANGLE_TURN - 1));
    } else {
        matrix_rotate_y(spore->turn_y);
        matrix_rotate_x(spore->turn_x);
    }
    // @hack redundant: place is tested again, though one test is enough
    if (place >= FALLING_FACING) {
        node_slot_change(model, &tomb_spore_nodes[index], spore->mesh);
        tomb_spore_nodes[index]->states = tomb_depth_test_off_queue(NULL);
        if (spore->frames_left < FADE_FRAMES) {
            tomb_spore_nodes[index]->alpha =
                FALLING_FACING_ALPHA *
                (FLOAT_QUOTIENT(spore->frames_left, (float)FADE_FRAMES));
        } else {
            tomb_spore_nodes[index]->alpha = FALLING_FACING_ALPHA;
        }
    } else {
        if (spore->frames_left > SPORE_LIFE - FADE_FRAMES) {
            tomb_spore_nodes[index]->alpha =
                1.0F - FLOAT_QUOTIENT(
                           (spore->frames_left - (SPORE_LIFE - FADE_FRAMES)),
                           (float)FADE_FRAMES);
        } else {
            tomb_spore_nodes[index]->alpha = 1.0F;
        }
    }
    // @bug memory: a full matrix pool passes a null matrix to node_mesh_queue
    tomb_spore_nodes[index]->matrix = matrix_pool_add(&matrix_current);
    if (!world_paused && place < FALLING_FACING) {
        stage_node_light(stage, tomb_spore_nodes[index]);
    }
    node_mesh_queue(model, tomb_spore_nodes[index], DRAW_GROUP_FRAME);
}

#define SPORE_MESH_SCALE 30.0F

void tomb_spores_start(Model *model)
{
    Spore *spore = tomb_spores;
    for (unsigned int i = 0; i < TOMB_SPORES; i++, spore++) {
        if (game_mode_running == MODE_MISSION_PLAY ||
            (!scene_clock && i % CLUSTER_SPORES == 0)) {
            spore->warmed = 0;
            // @bug memory: in MODE_MISSION_PLAY each spore starts a cluster
            // of seven. the final six starts write past tomb_spores. the arm64
            // array has room for them
            spore_cluster_start_falling(spore);
        }
        // @bug memory: a failed take, here or for the plane, leaves a null
        // node, which node_slot_change and the draws use
        node_slot_take(model, &tomb_spore_nodes[i], spore->mesh);
    }
    for (unsigned int i = 0; i < SPORE_MESHES; i++) {
        model_file_mesh_sphere_scale(model->file, spore_meshes[i],
                                     SPORE_MESH_SCALE);
    }
    // the plane takes mesh 0 until the falling draw first changes it
    node_slot_take(model, &tomb_spores_plane_node, 0);
    tomb_spores_plane_mesh_index = PLANE_MESH_FIRST;
    tomb_spores_previous_scene = scene_current;
}

// the velocity along y of the falling spore that faces the camera
#define FALLING_FACING_FALL (-1.0F / 60.0F)

// advance a falling spore one frame unless the world is paused. return 0 on the
// frame that sets warmed, otherwise 1
//
// when the first spore expires, it restarts the cluster before setting its own
// warmed flag. its second lifetime is random too. the other six get a fresh
// count before they see 0, so they set warmed one lifetime later
//
// @hack link: __forceinline in place of inline keeps both calls inside
// tomb_spores_falling_draw
static __forceinline int spore_step(Spore *spore, unsigned int index)
{
    int shown = 1;
    if (!world_paused) {
        spore_move(spore);
        unsigned int place = index % CLUSTER_SPORES;
        if (place < FALLING_FACING) {
            spore->velocity.y -= SPORE_FALL;
        } else {
            spore->velocity.y = FALLING_FACING_FALL;
            spore->size += FACING_GROWTH;
        }
        if (!spore->frames_left) {
            if (place == 0) {
                spore_cluster_start_falling(spore);
            }
            if (!spore->warmed) {
                spore->warmed = 1;
                shown = 0;
            }
        } else if (--spore->frames_left % MESH_FRAMES == 0 &&
                   place >= FALLING_FACING) {
            spore_mesh_next(spore);
        }
    }
    return shown;
}

// advance the clusters so they appear immediately. run at signal step 1
// outside scenes, or on leaving a scene while the signal age is below
// RUN_AHEAD_SIGNAL_STEPS
#define RUN_AHEAD_FRAMES 1200
#define RUN_AHEAD_SIGNAL_STEPS 600

void tomb_spores_falling_draw(Stage *stage)
{
    unsigned int i;
    StageSignal *signal = stage_signal_find(STG_TOMB_05, FALL_SIGNAL);
    if (signal) {
        // @hack type: read the int steps as unsigned
        if ((tomb_spores_previous_scene != SCENE_NONE &&
             scene_current == SCENE_NONE &&
             (unsigned int)signal->steps < RUN_AHEAD_SIGNAL_STEPS) ||
            (tomb_spores_previous_scene == SCENE_NONE &&
             scene_current == SCENE_NONE && signal->steps == 1)) {
            for (int frame = 0; frame < RUN_AHEAD_FRAMES; frame++) {
                Spore *spore = tomb_spores;
                for (i = 0; i < TOMB_SPORES; i++, spore++) {
                    spore_step(spore, i);
                }
            }
        }
        matrix_stack_push();
        Spore *spore = tomb_spores;
        for (i = 0; i < TOMB_SPORES; i++, spore++) {
            int shown = spore_step(spore, i);
            if (spore->warmed && shown) {
                spore_queue_falling(spore, i, stage);
            }
        }
        matrix_stack_pop();
        tomb_spores_plane_draw(stage->model);
    }
    tomb_spores_previous_scene = scene_current;
}

// how far down a rising cluster's first spore starts
#define RISE_DEPTH 116.6F
// its place and its drift vary by up to half of these either way
#define RISE_SPREAD 6.0F // along x and z
#define RISE_HEIGHT 2.0F // along y
#define RISE_DRIFT 0.07F // the velocity along x and z
#define RISE_SPEED 0.3F // the first two's velocity along y as they start
#define SECOND_DRIFT 0.06F // what the second adds to the drift
#define FACING_RISE_SPEED 0.18F // the other five's velocity along y
#define RISING_FACING_SIZE_LEAST 20.0F

void spore_cluster_start_rising(Spore *spores)
{
    Spore *first = &spores[0];
    first->position.x = (random_fraction() - 0.5F) * RISE_SPREAD;
    first->position.y = (random_fraction() - 0.5F) * RISE_HEIGHT - RISE_DEPTH;
    first->position.z = (random_fraction() - 0.5F) * RISE_SPREAD;
    first->velocity.x = (random_fraction() - 0.5F) * RISE_DRIFT;
    first->velocity.y = RISE_SPEED;
    first->velocity.z = (random_fraction() - 0.5F) * RISE_DRIFT;
    first->size = random_fraction() + SPORE_SIZE_LEAST;
    first->life = first->frames_left = SPORE_LIFE;
    first->mesh = spore_first_meshes[rand() % MESH_CHOICES];
    first->turn_x = rand();
    first->turn_y = rand();
    first->turn_x_speed = rand() & TURN_SPEED_MASK;
    first->turn_y_speed = rand() & TURN_SPEED_MASK;
    Spore *second = &spores[1];
    vector_copy3(&second->position, &first->position);
    vector_copy3(&second->velocity, &first->velocity);
    second->position.y -= random_fraction() * BELOW_SPREAD;
    second->position.x += (random_fraction() - 0.5F) * MIDDLE_SPREAD;
    second->position.z += (random_fraction() - 0.5F) * MIDDLE_SPREAD;
    second->velocity.x += (random_fraction() - 0.5F) * SECOND_DRIFT;
    second->velocity.z += (random_fraction() - 0.5F) * SECOND_DRIFT;
    second->size = random_fraction() + SPORE_SIZE_LEAST;
    second->life = second->frames_left = first->frames_left;
    second->mesh = spore_middle_meshes[rand() % MESH_CHOICES];
    second->turn_x = rand();
    second->turn_y = rand();
    second->turn_x_speed = rand() & TURN_SPEED_MASK;
    second->turn_y_speed = rand() & TURN_SPEED_MASK;
    for (int i = RISING_FACING; i < CLUSTER_SPORES; i++) {
        Spore *spore = &spores[i];
        vector_copy3(&spore->position, &first->position);
        vector_copy3(&spore->velocity, &first->velocity);
        spore->velocity.y = FACING_RISE_SPEED;
        spore->position.x += (random_fraction() - 0.5F) * FACING_SPREAD;
        spore->position.z += (random_fraction() - 0.5F) * FACING_SPREAD;
        spore->size =
            random_fraction() * FACING_SIZE_SPREAD + RISING_FACING_SIZE_LEAST;
        spore->life = spore->frames_left = first->frames_left;
        spore->mesh_index = rand() % SPORE_MESHES;
        spore->mesh = spore_meshes[spore->mesh_index];
        spore->turn_x = 0;
        spore->turn_y = 0;
        spore->turn_x_speed = 0;
        spore->turn_y_speed = 0;
    }
}

void spore_queue_rising(Spore *spore, int index, Stage *stage)
{
    Model *model = stage->model;
    matrix_load_base();
    matrix_translate(&spore->position.x);
    matrix_scale(spore->size, spore->size, spore->size);
    int place = index % CLUSTER_SPORES;
    if (place >= RISING_FACING) {
        matrix_rotate_y(camera.angle_y & (ANGLE_TURN - 1));
        matrix_rotate_x(-camera.angle_x & (ANGLE_TURN - 1));
    } else {
        matrix_rotate_y(spore->turn_y);
        matrix_rotate_x(spore->turn_x);
    }
    ModelNode **node_at = &tomb_spore_nodes[index];
    // @hack redundant: place is tested again, though one test is enough
    if (place >= RISING_FACING) {
        node_slot_change(model, node_at, spore->mesh);
        (*node_at)->states = tomb_depth_test_off_queue(NULL);
        unsigned short frames = spore->frames_left;
        if (frames < FADE_FRAMES) {
            (*node_at)->alpha = FLOAT_QUOTIENT(frames, (float)FADE_FRAMES);
        } else {
            (*node_at)->alpha = 1.0F;
        }
    } else {
        unsigned short frames = spore->frames_left;
        if (frames > SPORE_LIFE - FADE_FRAMES) {
            (*node_at)->alpha =
                1.0F - FLOAT_QUOTIENT((frames - (SPORE_LIFE - FADE_FRAMES)),
                                      (float)FADE_FRAMES);
        } else {
            (*node_at)->alpha = 1.0F;
        }
    }
    // @bug memory: a full matrix pool passes a null matrix to node_mesh_queue
    (*node_at)->matrix = matrix_pool_add(&matrix_current);
    if (!world_paused && place < RISING_FACING) {
        stage_node_light(stage, *node_at);
    }
    node_mesh_queue(model, *node_at, DRAW_GROUP_FRAME);
}

// make the parts of count meshes in unit->model draw both sides, starting at
// mesh first
//
// @hack link: forced in line, not just inline, for all three calls in
// tomb_spores_rising_draw
static __forceinline void unit_meshes_cull_off(Unit *unit, unsigned int first,
                                               unsigned int count)
{
    for (unsigned int index = first; index < first + count; index++) {
        Mesh *mesh = model_file_mesh(unit->model->file, index);
        MeshPart *part = mesh->parts;
        for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
            part->material->cull_mode = D3DCULL_NONE;
        }
    }
}

void tomb_spores_rising_draw(Stage *stage)
{
    StageSignal *signal = stage_signal_find(STG_TOMB_05, RISE_SIGNAL);
    if (signal) {
        unsigned int i;
        // @bug logic: a pause on the signal's first step holds steps at 1, so
        // every paused frame starts the clusters again
        if (signal->steps == 1) {
            Spore *spore = tomb_spores;
            for (i = 0; i < TOMB_SPORES; i++, spore++) {
                if (i % CLUSTER_SPORES == 0) {
                    spore_cluster_start_rising(spore);
                }
            }
        }
        matrix_stack_push();
        Spore *spore = tomb_spores;
        for (i = 0; i < TOMB_SPORES; i++, spore++) {
            if (!world_paused) {
                spore_move(spore);
                unsigned int place = i % CLUSTER_SPORES;
                if (place < RISING_FACING) {
                    spore->velocity.y -= SPORE_FALL;
                } else {
                    spore->size += FACING_GROWTH;
                }
                if (spore->frames_left &&
                    --spore->frames_left % MESH_FRAMES == 0 &&
                    place >= RISING_FACING) {
                    spore_mesh_next(spore);
                }
            }
            if (spore->frames_left) {
                spore_queue_rising(spore, i, stage);
            }
        }
        matrix_stack_pop();
    }
    if (scene_current == SCENE_TOMB_KASEK && scene_clock == 1) {
        Unit *unit = units;
        for (int i = 0; i < UNITS; i++, unit++) {
            if ((unit->kind == CHAR_KASEK || unit->kind == CHAR_KAS_F) &&
                unit->family == UNIT_CHARACTER) {
                unit_meshes_cull_off(
                    unit, 0, model_file_info(unit->model->file)->part_count);
                unsigned int count =
                    model_file_info(unit->model->file)->extra_mesh_count;
                unsigned int first =
                    model_file_info(unit->model->file)->extra_mesh_first;
                unit_meshes_cull_off(unit, first, count);
                count = model_file_info(unit->model->file)->tilt_mesh_count;
                first = model_file_info(unit->model->file)->tilt_mesh_first;
                unit_meshes_cull_off(unit, first, count);
            }
        }
    }
}

#define GL_EVENT_RULE_KEY 8

// @hack redundant: slot is always below UNITS
static inline void unit_light_rule_set(unsigned char slot, unsigned short id,
                                       unsigned short *rule, unsigned short key)
{
    if (slot < UNITS) {
        unit_light_rule_id[slot] = id;
        unit_light_rules[slot] = rule;
        unit_light_rule_key[slot] = key;
    }
}

void tomb_gl_event_rules_set(unsigned short stage_id)
{
    Unit *unit = units;
    unsigned int i = 0;
    do {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_EVENT) {
            if (stage_id == STG_TOMB_02) {
                unit_light_rule_set(i, STG_TOMB_02, tomb_02_gl_event_rule,
                                    GL_EVENT_RULE_KEY);
            } else {
                unit_light_rule_set(i, STG_TOMB_05, tomb_05_gl_event_rule,
                                    GL_EVENT_RULE_KEY);
            }
        }
        i++;
        unit++;
    } while (i < UNITS);
}

// zero-based occurrence of mesh in this stage
//
// @bug memory: a failed lookup returns &stage->pieces[-1]. callers read and
// write through it
static inline StagePiece *stage_piece_of_mesh(Stage *stage, int mesh, int n)
{
    return &stage->pieces[stage_piece_find_by_mesh(stage, mesh, n)];
}

// show occurrence n of GLOW_FLARE_MESH and reset its pulse. leave non-flare
// pieces untouched and return null for them
static inline Flare *glow_flare_take(Stage *stage, int n)
{
    StagePiece *piece = stage_piece_of_mesh(stage, GLOW_FLARE_MESH, n);
    Flare *flare = NULL;
    if (piece->kind == PIECE_FLARE) {
        flare = piece->flare;
        piece->shown = 1;
        flare->step = 0;
    }
    return flare;
}

static inline void glow_flare_drop(Stage *stage, int n)
{
    StagePiece *piece = stage_piece_of_mesh(stage, GLOW_FLARE_MESH, n);
    if (piece->kind == PIECE_FLARE) {
        piece->shown = 0;
    }
}

// show occurrence n of this mesh and reset the pulse. the data must be a
// Flare regardless of the piece kind
static inline void glow_piece_show(Stage *stage, int mesh, int n)
{
    StagePiece *piece = stage_piece_of_mesh(stage, mesh, n);
    piece->shown = 1;
    piece->flare->step = 0;
}

static inline void glow_piece_hide(Stage *stage, int mesh, int n)
{
    StagePiece *const &piece = stage_piece_of_mesh(stage, mesh, n);
    piece->shown = 0;
}

static inline void glow_flares_size(float size)
{
    tomb_gl_event_flares[0]->width = size;
    tomb_gl_event_flares[1]->width = size;
    tomb_gl_event_flares[2]->width = size;
    tomb_gl_event_flares[3]->width = size;
    tomb_gl_event_flares[0]->height = size;
    tomb_gl_event_flares[1]->height = size;
    tomb_gl_event_flares[2]->height = size;
    tomb_gl_event_flares[3]->height = size;
}

// the glow's UnitLight
#define GLOW_RANGE 3.0F
#define GLOW_FALLOFF 0.6F

// light the first SOBJ_GL_EVENT matching number, at level
//
// @hack link: __forceinline, rather than inline, covers both calls in
// tomb_gl_event_glow_step
static __forceinline void glow_light_give(int number, float level)
{
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_EVENT &&
            unit->number == number) {
            UnitLight *light = &unit->light;
            light->offset[0] = light->offset[1] = light->offset[2] = 0.0F;
            light->offset[3] = 1.0F;
            light->range = GLOW_RANGE;
            light->falloff = GLOW_FALLOFF;
            light->color[0] = tomb_gl_event_glow_color[0] * level;
            light->color[1] = tomb_gl_event_glow_color[1] * level;
            light->color[2] = tomb_gl_event_glow_color[2] * level;
            light->on = 1;
            light->kind = NODE_LIGHT_POINT;
            light->part = 0;
            break;
        }
    }
}

// the numbers of the two SOBJ_GL_EVENT objects that give light. the first
// switches the glow on as it goes into GLOW_ON_MOVE, and off while it is in
// GLOW_OFF_MOVE
#define GLOW_SWITCH_NUMBER 0
#define GLOW_SECOND_LIGHT_NUMBER 1
#define GLOW_ON_MOVE 2
#define GLOW_OFF_MOVE 1
// the glow reaches full strength after GLOW_RISE_STEPS active steps.
// switching it off midway pauses the rise until the next activation
#define GLOW_RISE_STEPS 100
// a flicker is one wave of the level, by up to FLICKER_DEPTH of it either way.
// its length is random, from FLICKER_LEAST up
#define FLICKER_LEAST 20
#define FLICKER_SPREAD 20
#define FLICKER_DEPTH 0.1F

// the lights stay as they were once the glow goes off
void tomb_gl_event_glow_step(Stage *stage)
{
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_EVENT &&
            unit->number == GLOW_SWITCH_NUMBER && unit->move == GLOW_ON_MOVE &&
            unit->move_before != GLOW_ON_MOVE) {
            tomb_gl_event_glow_changed = 1;
            tomb_gl_event_glow_on = 1;
            break;
        }
    }
    unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_EVENT &&
            unit->number == GLOW_SWITCH_NUMBER && unit->move == GLOW_OFF_MOVE) {
            tomb_gl_event_glow_changed = 1;
            tomb_gl_event_glow_on = 0;
            break;
        }
    }
    // after the first activation, a missing first flare turns the glow back
    // on every step, even in GLOW_OFF_MOVE
    if (tomb_gl_event_glow_steps != 0 && tomb_gl_event_flares[0] == NULL) {
        tomb_gl_event_glow_on = 1;
        tomb_gl_event_glow_changed = 1;
    }
    if (tomb_gl_event_glow_changed) {
        if (tomb_gl_event_glow_on == 1) {
            tomb_gl_event_flares[0] = glow_flare_take(stage, 0);
            tomb_gl_event_flares[1] = glow_flare_take(stage, 1);
            tomb_gl_event_flares[2] = glow_flare_take(stage, 2);
            tomb_gl_event_flares[3] = glow_flare_take(stage, 3);
            glow_piece_show(stage, GLOW_SECOND_MESH, 0);
            glow_piece_show(stage, GLOW_SECOND_MESH, 1);
            glow_piece_show(stage, GLOW_SECOND_MESH, 2);
            glow_piece_show(stage, GLOW_SECOND_MESH, 3);
            glow_piece_show(stage, GLOW_THIRD_MESH, 0);
            glow_piece_show(stage, GLOW_THIRD_MESH, 1);
            glow_piece_show(stage, GLOW_THIRD_MESH, 2);
            glow_piece_show(stage, GLOW_THIRD_MESH, 3);
            glow_piece_show(stage, GLOW_FOURTH_MESH, 0);
            glow_piece_show(stage, GLOW_FOURTH_MESH, 1);
            glow_piece_show(stage, GLOW_FOURTH_MESH, 2);
            glow_piece_show(stage, GLOW_FOURTH_MESH, 3);
            tomb_gl_event_glow_changed = 0;
        } else if (tomb_gl_event_glow_on == 0) {
            glow_flare_drop(stage, 0);
            glow_flare_drop(stage, 1);
            glow_flare_drop(stage, 2);
            glow_flare_drop(stage, 3);
            glow_piece_hide(stage, GLOW_SECOND_MESH, 0);
            glow_piece_hide(stage, GLOW_SECOND_MESH, 1);
            glow_piece_hide(stage, GLOW_SECOND_MESH, 2);
            glow_piece_hide(stage, GLOW_SECOND_MESH, 3);
            glow_piece_hide(stage, GLOW_THIRD_MESH, 0);
            glow_piece_hide(stage, GLOW_THIRD_MESH, 1);
            glow_piece_hide(stage, GLOW_THIRD_MESH, 2);
            glow_piece_hide(stage, GLOW_THIRD_MESH, 3);
            glow_piece_hide(stage, GLOW_FOURTH_MESH, 0);
            glow_piece_hide(stage, GLOW_FOURTH_MESH, 1);
            glow_piece_hide(stage, GLOW_FOURTH_MESH, 2);
            glow_piece_hide(stage, GLOW_FOURTH_MESH, 3);
            tomb_gl_event_glow_changed = 0;
        }
    }
    if (tomb_gl_event_glow_on != 1) {
        return;
    }
    // @bug memory: only the first flare is checked. a missing later flare
    // causes a null write in glow_flares_size
    if (tomb_gl_event_flares[0] != NULL) {
        // @hack redundant: this has a separate level. the level below can
        // serve here too
        if (tomb_gl_event_glow_steps < GLOW_RISE_STEPS) {
            glow_flares_size(tomb_gl_event_glow_steps *
                             (1.0F / GLOW_RISE_STEPS));
        } else {
            glow_flares_size(1.0F);
        }
    }
    float level = 1.0F;
    if (tomb_gl_event_glow_steps < GLOW_RISE_STEPS) {
        level = tomb_gl_event_glow_steps * (1.0F / GLOW_RISE_STEPS);
    }
    if (tomb_gl_event_flicker_left == 0) {
        tomb_gl_event_flicker_length = rand() % FLICKER_SPREAD + FLICKER_LEAST;
        tomb_gl_event_flicker_left = tomb_gl_event_flicker_length;
    } else {
        tomb_gl_event_flicker_left--;
    }
    level *= sin(angle_radians(tomb_gl_event_flicker_left * ANGLE_TURN /
                               tomb_gl_event_flicker_length)) *
                 FLICKER_DEPTH +
             1.0F;
    glow_light_give(GLOW_SWITCH_NUMBER, level);
    glow_light_give(GLOW_SECOND_LIGHT_NUMBER, level);
    tomb_gl_event_glow_steps++;
}

PassStates *tomb_depth_test_off_queue(PassStates *list)
{
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return list;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return list;
    }
    command->kind = STATE_RENDER_STATE;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DRS_ZENABLE;
    command->second = D3DZB_FALSE;
    command->next = states->before;
    states->before = command;
    // @bug memory: only the first of the two commands is asked for. with one
    // left, the second is written past the end of state_commands
    command++;
    command->kind = STATE_RENDER_STATE;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DRS_ZENABLE;
    command->second = D3DZB_TRUE;
    command->next = states->after;
    states->after = command;
    command++;
    state_command_count = command - state_commands;
    return list;
}

// the plane, as matrix_camera_plane takes it. it stands PLANE_DROP below the
// middle of the view
#define PLANE_DISTANCE 0.2F
#define PLANE_DROP 0.2F
#define PLANE_SCALE 4.0F
// signal steps when the plane appears, reaches PLANE_ALPHA, starts fading
// and disappears
#define PLANE_ALPHA 0.35F
#define PLANE_IN 90
#define PLANE_FULL 240
#define PLANE_OUT 600
#define PLANE_GONE 690
#define PLANE_MESH_STEPS 4 // the steps it keeps each mesh, a power of 2

// FALL_SIGNAL must be up
void tomb_spores_plane_draw(Model *model)
{
    StageSignal *signal = stage_signal_find(STG_TOMB_05, FALL_SIGNAL);
    if (!world_paused && (signal->steps & (PLANE_MESH_STEPS - 1)) == 0) {
        if (++tomb_spores_plane_mesh_index == PLANE_MESH_END) {
            tomb_spores_plane_mesh_index = PLANE_MESH_FIRST;
        }
        node_slot_change(model, &tomb_spores_plane_node,
                         spore_meshes[tomb_spores_plane_mesh_index]);
    }
    matrix_stack_push();
    __declspec(align(16)) Matrix plane;
    matrix_camera_plane(&plane, PLANE_SCALE, PLANE_SCALE, 0.0F, -PLANE_DROP,
                        PLANE_DISTANCE);
    matrix_load(&plane);
    // @bug memory: a full matrix pool passes a null matrix to node_mesh_queue
    tomb_spores_plane_node->matrix = matrix_pool_add(&matrix_current);
    // @hack type: steps is unsigned, though the signal stores an int
    unsigned int steps = signal->steps;
    if (steps < PLANE_IN) {
        tomb_spores_plane_node->alpha = 0.0F;
    } else if (steps < PLANE_FULL) {
        tomb_spores_plane_node->alpha =
            (steps - (float)PLANE_IN) * (PLANE_ALPHA / (PLANE_FULL - PLANE_IN));
    } else if (steps < PLANE_OUT) {
        tomb_spores_plane_node->alpha = PLANE_ALPHA;
    } else if (steps < PLANE_GONE) {
        tomb_spores_plane_node->alpha =
            PLANE_ALPHA - (steps - (float)PLANE_OUT) *
                              (PLANE_ALPHA / (PLANE_GONE - PLANE_OUT));
    } else {
        tomb_spores_plane_node->alpha = 0.0F;
    }
    node_mesh_queue(model, tomb_spores_plane_node, DRAW_GROUP_FRAME);
    matrix_pop(1);
}

int tomb_unit_is_tm_michi(Unit *unit)
{
    int result = 0;
    if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_TM_MICHI) {
        result = 1;
    }
    return result;
}

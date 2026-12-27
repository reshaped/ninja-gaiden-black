// STG_CAVE_02's reveals and burst, and STG_CAVE_04's stretches
// (stage/set/cave.h)

#include <math.h>
#include <stdlib.h>
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/morph.h"
#include "model/node.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/cave.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define CAVE_02_REVEALS 5
// initial count while the reveal signal is clear, followed by its upper limit
#define REVEAL_DOWN (-1)
#define REVEAL_COUNT_MOST 0x7ff0
#define CAVE_04_STRETCHES 2
#define STRETCH_NODES 3
#define FADE_ALPHA_MOST 0.95F
// a step's spin is up to half of this, either way
#define SPIN_SPAN (TURN_RADIANS / 40)

// a node that comes out delay steps after the signal, and morphs
struct Reveal {
    short mesh;
    short delay;
    short morph_steps; // the steps its morph takes
    char z_bias; // for pass_states_z_bias_queue, or 0 for none
    char pad_7;
    short count; // the steps since the signal, or REVEAL_DOWN
    char pad_a[2];
    ModelNode *node;
};

// a reveal that rises along y over rise_steps, in place of a morph
struct Riser {
    short mesh;
    short delay;
    short rise_steps;
    char pad_6[2];
    float rise_from;
    float rise_to;
    float position[3]; // in the space of the stage's MapFrame
    char pad_1c[4];
    short count; // as a Reveal's
    char pad_22[2];
    ModelNode *node;
};

// three nodes that the first object of this kind in play stretches
struct Stretch {
    unsigned short kind; // the object's, an SOBJ_
    unsigned short meshes[STRETCH_NODES];
    ModelNode *nodes[STRETCH_NODES];
    ParticleList *list; // the puffs', or null
    float scale_y; // 0 with no object in play
};

Reveal cave_02_reveals[CAVE_02_REVEALS] = {
#include "stage/set/cave_02_04/cave_02_reveals.inc"
};

// @hack type: cave_02_riser is a one-element array in place of a single object
Riser cave_02_riser[1] = {
#include "stage/set/cave_02_04/cave_02_riser.inc"
};

Stretch cave_04_stretches[CAVE_04_STRETCHES] = {
#include "stage/set/cave_02_04/cave_04_stretches.inc"
};

ParticleList *cave_02_burst_list = 0;

// bounding sphere scale for reveal visibility tests
#define REVEAL_SPHERE_SCALE 5.0F

int cave_02_reveals_start(Stage *stage)
{
    for (unsigned int i = 0; i < CAVE_02_REVEALS; i++) {
        Mesh *mesh =
            model_file_mesh(stage->model->file, cave_02_reveals[i].mesh);
        Vector *sphere = &mesh->sphere;
        sphere->w *= REVEAL_SPHERE_SCALE;
        unsigned int parts = mesh->part_count;
        for (unsigned int j = 0; j != parts; j++) {
            mesh->parts[j].sphere.w *= REVEAL_SPHERE_SCALE;
        }
        // @bug memory: node allocation can fail. draw writes through the null
        // pointer and end reads it
        cave_02_reveals[i].node =
            model_node_add(stage->model, cave_02_reveals[i].mesh);
        cave_02_reveals[i].count = REVEAL_DOWN;
    }
    cave_02_riser[0].node = model_node_add(stage->model, cave_02_riser[0].mesh);
    cave_02_riser[0].count = REVEAL_DOWN;
    return 0;
}

// the morph that a reveal's node runs, to a weight of 1
#define REVEAL_MORPH_KEY 0
#define REVEAL_MORPH_WEIGHT_INDEX 0
#define REVEAL_SOUND (SOUND_BANK_OBJECT | SOBJ_CV_FURN << 8 | 2)
// the age of the reveals' signal, in steps, at which the sound would stop
#define REVEAL_SOUND_STEPS 300

static inline void matrix_translate_xyz_gathered(float x, float y, float z)
{
    float offset = matrix_current._11 * x;
    offset += matrix_current._21 * y;
    offset += matrix_current._31 * z;
    matrix_current._41 += offset;

    offset = matrix_current._12 * x;
    offset += matrix_current._22 * y;
    offset += matrix_current._32 * z;
    matrix_current._42 += offset;

    offset = matrix_current._13 * x;
    offset += matrix_current._23 * y;
    offset += matrix_current._33 * z;
    matrix_current._43 += offset;
}

int cave_02_reveals_step(void)
{
    if (world_paused) {
        return 1;
    }
    StageSignal *signal = stage_signal_find(STG_CAVE_02, CAVE_02_REVEAL_KEY);
    if (!signal) {
        for (unsigned int i = 0; i < CAVE_02_REVEALS; i++) {
            node_morphs_fade(cave_02_reveals[i].node);
            cave_02_reveals[i].count = REVEAL_DOWN;
        }
        cave_02_riser[0].count = REVEAL_DOWN;
        channels_stop(REVEAL_SOUND);
        return 0;
    }
    for (unsigned int i = 0; i < CAVE_02_REVEALS; i++) {
        cave_02_reveals[i].count++;
        // @hack spelling: each bound stores count again, here and for the
        // riser. an if could skip the store when count is in range
        cave_02_reveals[i].count = cave_02_reveals[i].count > REVEAL_COUNT_MOST
                                       ? REVEAL_COUNT_MOST
                                       : cave_02_reveals[i].count;
        // @hack redundant: the count can only increase, so neither this lower
        // bound nor the riser's can take effect
        cave_02_reveals[i].count = cave_02_reveals[i].count < REVEAL_DOWN
                                       ? REVEAL_DOWN
                                       : cave_02_reveals[i].count;
        if (cave_02_reveals[i].delay == cave_02_reveals[i].count) {
            node_morph_select(cave_02_reveals[i].node, REVEAL_MORPH_KEY,
                              REVEAL_MORPH_WEIGHT_INDEX, 1.0F,
                              cave_02_reveals[i].morph_steps);
        } else if (cave_02_reveals[i].count == 0) {
            node_morphs_fade(cave_02_reveals[i].node);
        }
    }
    for (int i = 0; i < 1; i++) {
        cave_02_riser[i].count++;
        cave_02_riser[i].count = cave_02_riser[i].count > REVEAL_COUNT_MOST
                                     ? REVEAL_COUNT_MOST
                                     : cave_02_riser[i].count;
        cave_02_riser[i].count = cave_02_riser[i].count < REVEAL_DOWN
                                     ? REVEAL_DOWN
                                     : cave_02_riser[i].count;
    }
    // @bug logic: the dispatch counts a signal's first step before this runs,
    // and a paused step returns above. so steps is never 0 here, and the sound
    // never starts
    if (signal->steps == 0) {
        bank_sound_start(REVEAL_SOUND, SOUND_NO_UNIT);
    } else if (signal->steps == REVEAL_SOUND_STEPS) {
        channels_stop(REVEAL_SOUND);
    }
    return 0;
}

int cave_02_reveals_draw(Stage *stage)
{
    if (!stage_signal_find(STG_CAVE_02, CAVE_02_REVEAL_KEY)) {
        return 0;
    }
    matrix_stack_push();
    for (unsigned int i = 0; i < CAVE_02_REVEALS; i++) {
        if (cave_02_reveals[i].count < 0 ||
            cave_02_reveals[i].delay > cave_02_reveals[i].count) {
            continue;
        }
        ModelNode *node = cave_02_reveals[i].node;
        unsigned char *const &map_frame_at = &stage->map_frame;
        // @bug memory: if matrix_pool fills up, model_node_light and
        // node_mesh_queue can dereference a null matrix here or on the riser
        node->matrix = matrix_pool_add(&map_frames[*map_frame_at].to_world);
        node->alpha = 1.0F;
        if (!world_paused) {
            model_node_light(stage->model, node);
            if (node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        node->states = node_morphs_queue(node, node->states);
        if (cave_02_reveals[i].z_bias) {
            node->states = pass_states_z_bias_queue(node->states,
                                                    cave_02_reveals[i].z_bias);
        }
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    // @hack spelling: stage_slot is a reference to the address of stage, used
    // in place of stage itself
    Stage **const &stage_slot = &stage;
    const Riser *riser = cave_02_riser;
    if (riser->count >= 0 && riser->delay <= riser->count) {
        // the rise slows as it nears rise_to
        float risen = (float)(riser->count - riser->delay) / riser->rise_steps;
        if (risen > 1.0F) {
            risen = 1.0F;
        } else if (risen < 0.0F) {
            risen = 0.0F;
        }
        float left = 1.0F - risen;
        float height =
            (1.0F - left * left) * (riser->rise_to - riser->rise_from) +
            riser->rise_from;
        unsigned char *const &map_frame_at = &stage->map_frame;
        matrix_load(&map_frames[*map_frame_at].to_world);
        matrix_translate_xyz_gathered(riser->position[0], riser->position[1],
                                      riser->position[2]);
        matrix_translate_xyz_gathered(0.0F, height, 0.0F);
        // @hack redundant: a copy of what matrix_pool_add copies itself
        __declspec(align(16)) Matrix place;
        matrix_current_get(&place);
        ModelNode *node = riser->node;
        node->matrix = matrix_pool_add(&place);
        node->alpha = 1.0F;
        if (!world_paused) {
            model_node_light((*stage_slot)->model, node);
            if (node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    return 0;
}

int cave_02_reveals_end(Stage *stage)
{
    for (unsigned int i = 0; i < CAVE_02_REVEALS; i++) {
        model_node_remove(stage->model, cave_02_reveals[i].node);
        cave_02_reveals[i].node = 0;
        cave_02_reveals[i].count = REVEAL_DOWN;
    }
    for (int i = 0; i < 1; i++) {
        model_node_remove(stage->model, cave_02_riser[i].node);
        cave_02_riser[i].node = 0;
        cave_02_riser[i].count = REVEAL_DOWN;
    }
    stage_signal_clear(STG_CAVE_02, CAVE_02_REVEAL_KEY);
    return 0;
}

#define PUFF_GROWTH 0.04F // growth per axis per step

extern "C" {
void cave_04_puff_step(ParticleList *list, Particle *particle)
{
    cave_particle_fade(particle, FADE_ALPHA_MOST);
    particle->size.x += PUFF_GROWTH;
    particle->size.y += PUFF_GROWTH;
    particle->size.z += PUFF_GROWTH;
}
}

int cave_04_stretch_start(Stage *stage)
{
    for (unsigned int i = 0; i < CAVE_04_STRETCHES; i++) {
        // @bug memory: a full node pool leaves a null pointer as in
        // cave_02_reveals_start
        cave_04_stretches[i].nodes[0] =
            model_node_add(stage->model, cave_04_stretches[i].meshes[0]);
        cave_04_stretches[i].nodes[1] =
            model_node_add(stage->model, cave_04_stretches[i].meshes[1]);
        cave_04_stretches[i].nodes[2] =
            model_node_add(stage->model, cave_04_stretches[i].meshes[2]);
        cave_04_stretches[i].list = particle_list_take(
            stage->model, PARTICLE_DRAW_ANIMATED, cave_04_puff_step, 0);
        if (cave_04_stretches[i].list) {
            // @hack redundant: wind, which is clear already, and meshes_end,
            // which a puff doesn't use
            cave_04_stretches[i].list->wind = 0.0F;
            cave_04_stretches[i].list->meshes_end = PARTICLE_MESHES_REMOVE;
        }
    }
    return 0;
}

// the moves in which an object sheds puffs
#define PUFF_MOVE_FIRST 2
#define PUFF_MOVE_LAST 3
// y scale per unit of height from the object's origin to part 0
#define STRETCH_SCALE_Y 0.125F
#define PUFF_MESH 6
#define PUFF_DROP 0.25F // how far below part 0 a puff starts

int cave_04_stretch_step(Stage *stage)
{
    if (world_paused) {
        return 1;
    }
    matrix_stack_push();
    for (unsigned int i = 0; i < CAVE_04_STRETCHES; i++) {
        bool found = false;
        int n;
        for (n = 0; n < UNITS; n++) {
            if (units[n].family == UNIT_OBJECT &&
                cave_04_stretches[i].kind == units[n].kind) {
                found = true;
                break;
            }
        }
        if (!found) {
            cave_04_stretches[i].scale_y = 0.0F;
            continue;
        }
        Unit *unit = &units[n];
        matrix_load(&unit->matrices[UNIT_OWN_MATRICES]);
        cave_04_stretches[i].scale_y = matrix_current.m[13] * STRETCH_SCALE_Y;
        float *position;
        Matrix *part;
        if (unit->move == PUFF_MOVE_FIRST) {
            position = unit->position;
            part = &unit->matrices[UNIT_OWN_MATRICES];
        } else if (unit->move == PUFF_MOVE_LAST) {
            position = unit->position;
            part = &unit->matrices[UNIT_OWN_MATRICES];
        } else {
            continue;
        }
        matrix_load_at(unit->matrices, position);
        matrix_product(&matrix_current, part, &matrix_current);
        Vector point;
        point.x = matrix_current.m[12];
        point.y = matrix_current.m[13];
        point.z = matrix_current.m[14];
        if (!cave_04_stretches[i].list) {
            continue;
        }
        Vector no_throw = {0.0F};
        Particle puff;
        particle_reset(&puff);
        puff.fall = 0.25F;
        puff.life = 40;
        puff.trail_count = 0;
        puff.model = stage->model;
        puff.meshes = 0;
        puff.kind = 0;
        puff.faces_camera = 1;
        // @hack redundant: alpha set to what particle_reset left
        puff.alpha = 1.0F;
        puff.mesh = PUFF_MESH;
        puff.size.x = puff.size.y = puff.size.z =
            (random_fraction() + 1.0F) * 0.25F;
        puff.position.x = point.x;
        puff.position.y = point.y - PUFF_DROP;
        puff.position.z = point.z;
        puff.angles.z = random_fraction() * TURN_RADIANS;
        puff.spin.z = (random_fraction() - 0.5F) * SPIN_SPAN;
        int heading = rand() * (ANGLE_TURN / (RAND_MAX + 1));
        float radians = ANGLE_RADIANS(heading);
        puff.velocity.z = sin(radians);
        puff.velocity.x = cos(radians);
        vector_scale(&puff.velocity, &puff.velocity, 0.05F);
        particle_emit(cave_04_stretches[i].list, &puff, &no_throw.x);
    }
    matrix_stack_pop();
    return 0;
}

// the height the nodes stretch from, in the space of the stage's MapFrame
#define STRETCH_BASE_Y (-26.75F)

int cave_04_stretch_draw(Stage *stage)
{
    matrix_stack_push();
    for (unsigned int i = 0; i < CAVE_04_STRETCHES; i++) {
        for (int j = 0; j < STRETCH_NODES; j++) {
            ModelNode *node;
            switch (j) {
            case 0:
                node = cave_04_stretches[i].nodes[0];
                break;
            case 1:
                node = cave_04_stretches[i].nodes[1];
                break;
            case 2:
                node = cave_04_stretches[i].nodes[2];
                break;
            }
            matrix_load(&map_frames[stage->map_frame].to_world);
            matrix_translate_xyz(0.0F, STRETCH_BASE_Y, 0.0F);
            matrix_scale(1.0F, cave_04_stretches[i].scale_y, 1.0F);
            matrix_translate_xyz(0.0F, -STRETCH_BASE_Y, 0.0F);
            // @hack redundant: matrix_pool_add already copies the current
            // matrix
            __declspec(align(16)) Matrix matrix;
            matrix_current_get(&matrix);
            // @bug memory: the matrix is null where matrix_pool is spent, as in
            // cave_02_reveals_draw
            node->matrix = matrix_pool_add(&matrix);
            node->alpha = 1.0F;
            if (!world_paused) {
                model_node_light(stage->model, node);
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
                texture_animations_queue(&node->states, node->animations);
            }
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        }
    }
    matrix_stack_pop();
    return 0;
}

int cave_04_stretch_end(Stage *stage)
{
    for (unsigned int i = 0; i < CAVE_04_STRETCHES; i++) {
        model_node_remove(stage->model, cave_04_stretches[i].nodes[0]);
        cave_04_stretches[i].nodes[0] = 0;
        model_node_remove(stage->model, cave_04_stretches[i].nodes[1]);
        cave_04_stretches[i].nodes[1] = 0;
        model_node_remove(stage->model, cave_04_stretches[i].nodes[2]);
        cave_04_stretches[i].nodes[2] = 0;
        if (cave_04_stretches[i].list) {
            particle_list_free(cave_04_stretches[i].list);
        }
        cave_04_stretches[i].list = 0;
    }
    return 0;
}

extern "C" {
void cave_02_burst_particle_step(ParticleList *list, Particle *particle)
{
    cave_particle_fade(particle, FADE_ALPHA_MOST);
}
}

int cave_02_burst_start(Stage *stage)
{
    cave_02_burst_list = particle_list_take(
        stage->model, PARTICLE_DRAW_ANIMATED, cave_02_burst_particle_step, 0);
    if (cave_02_burst_list) {
        // @hack redundant: wind and meshes_end, as in cave_04_stretch_start
        cave_02_burst_list->wind = 0.0F;
        cave_02_burst_list->meshes_end = PARTICLE_MESHES_REMOVE;
    }
    return 0;
}

#define BURST_SCENE 0x47
#define BURST_FIRST_CLOCK 0x21
#define BURST_SECOND_CLOCK 0x78
#define BURST_PARTICLES 32
// each particle draws one of a run of meshes
#define BURST_FIRST_MESH 0x22
#define BURST_MESHES 4

int cave_02_burst_step(Stage *stage)
{
    if (scene_current != BURST_SCENE) {
        return 1;
    }
    if (world_paused) {
        return 1;
    }
    // w stays 0 at a step with no burst
    Vector point = {0.0F, 0.0F, 0.0F, 0.0F};
    matrix_push(&map_frames[stage->map_frame].to_world);
    switch (scene_clock) {
    case BURST_FIRST_CLOCK:
        point.x = 3.95F;
        point.y = -34.28F;
        point.z = 6.98F;
        point.w = 1.0F;
        matrix_current_transform_point_in_place(&point.x);
        break;
    case BURST_SECOND_CLOCK:
        point.x = 1.78F;
        point.y = -33.24F;
        point.z = 10.02F;
        point.w = 1.0F;
        matrix_current_transform_point_in_place(&point.x);
        break;
    }
    matrix_pop(1);
    // @hack type: point.w compares with 0.0, a double. 0.0F is the float form
    if (point.w == 0.0) {
        return 0;
    }
    Vector no_throw = {0.0F};
    Particle particle;
    particle_reset(&particle);
    particle.fall = 0.25F;
    // @hack redundant: alpha and faces_camera stored, as particle_reset did
    particle.alpha = 1.0F;
    particle.trail_count = 0;
    particle.model = stage->model;
    particle.meshes = 0;
    particle.kind = 0;
    particle.faces_camera = 0;
    vector_copy3(&particle.position, &point);
    for (int i = 0; i < BURST_PARTICLES; i++) {
        particle.mesh = rand() % BURST_MESHES + BURST_FIRST_MESH;
        particle.size.x = particle.size.y = particle.size.z =
            random_fraction() * 0.5F + 0.25F;
        particle.life = rand() % 20 + 60;
        particle.angles.y = random_fraction() * TURN_RADIANS;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.y = (random_fraction() - 0.5F) * SPIN_SPAN;
        particle.spin.z = (random_fraction() - 0.5F) * SPIN_SPAN;
        int heading = rand() * (ANGLE_TURN / (RAND_MAX + 1));
        particle.velocity.z = sin(heading * ANGLE_TO_RADIANS);
        particle.velocity.x = cos(heading * ANGLE_TO_RADIANS);
        vector_scale(&particle.velocity, &particle.velocity,
                     random_fraction() * 0.1F);
        particle_emit(cave_02_burst_list, &particle, &no_throw.x);
    }
    return 0;
}

int cave_02_burst_end(void)
{
    if (cave_02_burst_list) {
        particle_list_free(cave_02_burst_list);
    }
    cave_02_burst_list = 0;
    return 0;
}

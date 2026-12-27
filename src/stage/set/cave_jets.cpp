// the jets of STG_CAVE_05 and STG_CAVE_03, which signals turn on

#include <stdlib.h>
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/cave.h"
#include "stage/stage.h"
#include "unit/unit.h"

#define CAVE_05_JETS 3
#define CAVE_03_JETS 5
#define CAVE_05_JETS_ROOM 18
#define CAVE_03_JETS_ROOM 17
// the meshes of each stage's model that its jets and their puffs show
#define CAVE_05_JET_MESH 0x13
#define CAVE_05_PUFF_MESH 0x12
#define CAVE_03_JET_MESH 0x29
#define CAVE_03_PUFF_MESH 0x28
#define CAVE_05_JET_LOOP_SOUND (SOUND_BANK_MAP | MAP_CAVE << 8 | 5)
#define CAVE_03_JET_LOOP_SOUND (SOUND_BANK_MAP | MAP_CAVE << 8 | 7)
#define JET_FADE_STEP 0.1F
#define PUFF_ALPHA_MOST 0.75F
#define PUFF_SPIN_SPAN (0.15F * HALF_TURN_RADIANS) // a step, centred on 0

struct SignalJet {
    Vector from; // in the stage's map
    Vector toward; // puffs start at from + 0.5 * toward
    short key; // the key of the stage's signal that turns it on
    char pad_22[2];
    ModelNode *node;
    ParticleList *list; // the puffs', or null
    float alpha; // the node's, from 0 to 1
    unsigned char sounding; // 1 while the jet's loop plays
    char pad_31[0xf];
    Vector sound_position; // where its loop plays, in the world
};

// @hack spelling: both ternaries in jet_alpha_hold write alpha back when no
// clamp applies. an if for each bound avoids those writes
static inline void jet_alpha_hold(SignalJet *jet)
{
    jet->alpha = jet->alpha > 1.0F ? 1.0F : jet->alpha;
    jet->alpha = jet->alpha < 0.0F ? 0.0F : jet->alpha;
}

#define JET_SCALE 2.5F // across a jet's way, and not along it

// place a jet's node at from, its z along toward and its y straight up
//
// @hack link: forced in line for cave_05_jets_draw and cave_03_jets_draw
__forceinline void jet_place(Matrix *place, const Vector *from,
                             const Vector *toward)
{
    Vector way;
    vector_copy3(&way, toward);
    Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
    Vector side;
    vector_cross_inline(&side, &up, &way);
    vector_normalize(&side, &side);
    vector_normalize(&way, &way);
    matrix_base_get(place);
    place->m[0] = side.x * JET_SCALE;
    place->m[1] = side.y * JET_SCALE;
    place->m[2] = side.z * JET_SCALE;
    place->m[4] = up.x * JET_SCALE;
    place->m[5] = up.y * JET_SCALE;
    place->m[6] = up.z * JET_SCALE;
    floats3_copy(&place->m[8], &way.x);
    floats3_copy(&place->m[12], &from->x);
}

SignalJet cave_05_jets[CAVE_05_JETS] = {
#include "stage/set/cave_jets/cave_05_jets.inc"
};

SignalJet cave_03_jets[CAVE_03_JETS] = {
#include "stage/set/cave_jets/cave_03_jets.inc"
};

extern "C" {
void cave_05_puff_step(ParticleList *list, Particle *particle)
{
    cave_particle_fade(particle, PUFF_ALPHA_MOST);
    particle->size.x += 0.08F;
    particle->size.y += 0.08F;
    particle->size.z += 0.08F;
    vector_scale(&particle->velocity, &particle->velocity, 0.995F);
    particle->velocity.y += 0.0015F;
    particle->spin.z *= 0.95F;
}
}

int cave_05_jets_start(Stage *stage)
{
    SignalJet *jet = cave_05_jets;
    for (int i = 0; i < CAVE_05_JETS; i++, jet++) {
        // @bug memory: model_node_add returns null when no node is free. the
        // draw writes through it, and model_node_remove reads through it at the
        // end
        jet->node = model_node_add(stage->model, CAVE_05_JET_MESH);
        jet->list = particle_list_take(stage->model, PARTICLE_DRAW_ANIMATED,
                                       cave_05_puff_step, 0);
        if (jet->list) {
            // @hack redundant: wind stored as particle_list_take leaves it, and
            // meshes_end, which puffs don't use
            jet->list->wind = 0.0F;
            jet->list->meshes_end = PARTICLE_MESHES_REMOVE;
        }
        jet->alpha = 0.0F;
        jet->sounding = 0;
    }
    return 0;
}

#define CAVE_05_JET_CLOSING_SOUND (SOUND_BANK_MAP | MAP_CAVE << 8 | 4)

int cave_05_jets_step(Stage *stage)
{
    if (world_paused || map_current != MAP_CAVE ||
        !room_is_ready(CAVE_05_JETS_ROOM)) {
        return 1;
    }
    matrix_stack_push();
    Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
    SignalJet *jet = cave_05_jets;
    for (int i = 0; i < CAVE_05_JETS; i++, jet++) {
        if (!stage_signal_find(STG_CAVE_05, jet->key)) {
            jet->alpha -= JET_FADE_STEP;
            jet_alpha_hold(jet);
            if (jet->sounding == 1) {
                channels_stop_sound_at(CAVE_05_JET_LOOP_SOUND,
                                       &jet->sound_position);
                bank_sound_start_at(CAVE_05_JET_CLOSING_SOUND, SOUND_NO_UNIT, 0,
                                    &jet->sound_position);
                jet->sounding = 0;
            }
            continue;
        }
        jet->alpha += JET_FADE_STEP;
        jet_alpha_hold(jet);
        matrix_load(&map_frames[stage->map_frame].to_world);
        Vector from;
        Vector toward;
        vector_copy3(&from, &jet->from);
        vector_copy3(&toward, &jet->toward);
        matrix_current_transform_point_in_place(&from.x);
        matrix_current_transform_direction_in_place(&toward.x);
        Vector side;
        vector_cross_inline(&side, &up, &toward);
        Vector half;
        vector_scale(&half, &toward, 0.5F);
        vector_copy3(&jet->sound_position, &from);
        if (!jet->sounding) {
            bank_sound_start_at(CAVE_05_JET_LOOP_SOUND, SOUND_NO_UNIT, 0,
                                &jet->sound_position);
            jet->sounding = 1;
        }
        if (!jet->list) {
            continue;
        }
        Vector spread = {0.0F};
        Particle puff;
        particle_reset(&puff);
        // @hack redundant: color and alpha stored as particle_reset set them
        puff.life = 60;
        puff.trail_count = 0;
        puff.color = OPAQUE_WHITE;
        puff.fall = 0.0F;
        puff.model = stage->model;
        puff.meshes = 0;
        puff.kind = 0;
        puff.faces_camera = 1;
        puff.alpha = 1.0F;
        puff.mesh = CAVE_05_PUFF_MESH;
        puff.size.x = puff.size.y = puff.size.z =
            random_fraction() * 1.5F + 0.5F;
        vector_add(&puff.position, &half, &from);
        puff.angles.z = random_fraction() * TURN_RADIANS;
        puff.spin.z = (random_fraction() - 0.5F) * PUFF_SPIN_SPAN;
        vector_set_length(&puff.velocity, &toward,
                          random_fraction() * 0.125F + 0.1F);
        puff.velocity.y += (random_fraction() - 0.5F) * 0.02F;
        {
            Vector push;
            vector_scale(&push, &side, (random_fraction() - 0.5F) * 0.02F);
            const Vector *across = &push;
            vector_add(&puff.velocity, across, &puff.velocity);
        }
        particle_emit(jet->list, &puff, &spread.x);
    }
    matrix_pop(1);
    return 0;
}

int cave_05_jets_draw(Stage *stage)
{
    if (map_current != MAP_CAVE || !room_is_ready(CAVE_05_JETS_ROOM)) {
        return 1;
    }
    matrix_stack_push();
    SignalJet *jet = cave_05_jets;
    for (int i = 0; i < CAVE_05_JETS; i++, jet++) {
        matrix_load(&map_frames[stage->map_frame].to_world);
        Vector from;
        Vector toward;
        vector_copy3(&from, &jet->from);
        vector_copy3(&toward, &jet->toward);
        matrix_current_transform_point_in_place(&from.x);
        matrix_current_transform_direction_in_place(&toward.x);
        __declspec(align(16)) Matrix place;
        jet_place(&place, &from, &toward);
        ModelNode *node = jet->node;
        // @bug memory: a spent matrix_pool leaves a null matrix, which
        // model_node_light and node_mesh_queue read through
        node->matrix = matrix_pool_add(&place);
        node->alpha = jet->alpha;
        if (!world_paused) {
            model_node_light(stage->model, node);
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

int cave_05_jets_end(Stage *stage)
{
    SignalJet *jet = cave_05_jets;
    for (int i = 0; i < CAVE_05_JETS; i++, jet++) {
        model_node_remove(stage->model, jet->node);
        jet->node = 0;
        if (jet->list) {
            particle_list_free(jet->list);
        }
        jet->list = 0;
        stage_signal_clear(STG_CAVE_05, jet->key);
        if (jet->sounding) {
            channels_stop_sound_at(CAVE_05_JET_LOOP_SOUND,
                                   &jet->sound_position);
            jet->sounding = 0;
        }
    }
    return 0;
}

extern "C" {
void cave_03_puff_step(ParticleList *list, Particle *particle)
{
    cave_particle_fade(particle, PUFF_ALPHA_MOST);
    particle->size.x += 0.04F;
    particle->size.y += 0.04F;
    particle->size.z += 0.04F;
    vector_scale(&particle->velocity, &particle->velocity, 0.995F);
    particle->velocity.y += 0.0005F;
    particle->spin.z *= 0.95F;
}
}

int cave_03_jets_start(Stage *stage)
{
    SignalJet *jet = cave_03_jets;
    for (int i = 0; i < CAVE_03_JETS; i++, jet++) {
        // @bug memory: a null node, as in cave_05_jets_start
        jet->node = model_node_add(stage->model, CAVE_03_JET_MESH);
        jet->list = particle_list_take(stage->model, PARTICLE_DRAW_ANIMATED,
                                       cave_03_puff_step, 0);
        if (jet->list) {
            // @hack redundant: the next two stores, as in cave_05_jets_start
            jet->list->wind = 0.0F;
            jet->list->meshes_end = PARTICLE_MESHES_REMOVE;
        }
        jet->alpha = 0.0F;
        jet->sounding = 0;
    }
    return 0;
}

#define CAVE_03_NEAR_ROOM 14
#define CAVE_03_JET_CLOSING_SOUND (SOUND_BANK_MAP | MAP_CAVE << 8 | 6)

int cave_03_jets_step(Stage *stage)
{
    if (world_paused || map_current != MAP_CAVE ||
        !room_is_ready(CAVE_03_JETS_ROOM) ||
        (units[0].room != CAVE_03_JETS_ROOM &&
         units[0].room != CAVE_03_NEAR_ROOM)) {
        return 1;
    }
    matrix_stack_push();
    Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
    SignalJet *jet = cave_03_jets;
    for (int i = 0; i < CAVE_03_JETS; i++, jet++) {
        if (!stage_signal_find(STG_CAVE_03, jet->key)) {
            jet->alpha -= JET_FADE_STEP;
            jet_alpha_hold(jet);
            if (jet->sounding == 1) {
                channels_stop_sound_at(CAVE_03_JET_LOOP_SOUND,
                                       &jet->sound_position);
                bank_sound_start_at(CAVE_03_JET_CLOSING_SOUND, SOUND_NO_UNIT, 0,
                                    &jet->sound_position);
                jet->sounding = 0;
            }
            continue;
        }
        jet->alpha += JET_FADE_STEP;
        jet_alpha_hold(jet);
        matrix_load(&map_frames[stage->map_frame].to_world);
        Vector from;
        Vector toward;
        vector_copy3(&from, &jet->from);
        vector_copy3(&toward, &jet->toward);
        matrix_current_transform_point_in_place(&from.x);
        matrix_current_transform_direction_in_place(&toward.x);
        Vector side;
        vector_cross_inline(&side, &up, &toward);
        Vector half;
        vector_scale(&half, &toward, 0.5F);
        vector_copy3(&jet->sound_position, &from);
        if (!jet->sounding) {
            bank_sound_start_at(CAVE_03_JET_LOOP_SOUND, SOUND_NO_UNIT, 0,
                                &jet->sound_position);
            jet->sounding = 1;
        }
        if (rand() % 5 != 0 || !jet->list) {
            continue;
        }
        Vector spread = {0.0F};
        Particle puff;
        particle_reset(&puff);
        // @hack redundant: color and alpha stored as particle_reset leaves
        // them, as in cave_05_jets_step
        puff.life = 40;
        puff.trail_count = 0;
        puff.color = OPAQUE_WHITE;
        puff.fall = 0.0F;
        puff.model = stage->model;
        puff.meshes = 0;
        puff.kind = 0;
        puff.faces_camera = 1;
        puff.alpha = 1.0F;
        puff.mesh = CAVE_03_PUFF_MESH;
        puff.size.x = puff.size.y = puff.size.z =
            random_fraction() * 1.5F + 0.5F;
        vector_add(&puff.position, &half, &from);
        puff.angles.z = random_fraction() * TURN_RADIANS;
        puff.spin.z = (random_fraction() - 0.5F) * PUFF_SPIN_SPAN;
        vector_set_length(&puff.velocity, &toward,
                          random_fraction() * 0.05F + 0.025F);
        puff.velocity.y = (random_fraction() - 0.6F) * 0.01F;
        {
            Vector push;
            vector_scale(&push, &side, (random_fraction() - 0.5F) * 0.01F);
            const Vector *across = &push;
            vector_add(&puff.velocity, across, &puff.velocity);
        }
        particle_emit(jet->list, &puff, &spread.x);
    }
    matrix_pop(1);
    return 0;
}

int cave_03_jets_draw(Stage *stage)
{
    if (map_current != MAP_CAVE || !room_is_ready(CAVE_03_JETS_ROOM)) {
        return 1;
    }
    matrix_stack_push();
    SignalJet *jet = cave_03_jets;
    for (int i = 0; i < CAVE_03_JETS; i++, jet++) {
        matrix_load(&map_frames[stage->map_frame].to_world);
        Vector from;
        Vector toward;
        vector_copy3(&from, &jet->from);
        vector_copy3(&toward, &jet->toward);
        matrix_current_transform_point_in_place(&from.x);
        matrix_current_transform_direction_in_place(&toward.x);
        __declspec(align(16)) Matrix place;
        jet_place(&place, &from, &toward);
        ModelNode *node = jet->node;
        // @bug memory: a spent matrix_pool leaves a null matrix, which
        // model_node_light and node_mesh_queue read through
        node->matrix = matrix_pool_add(&place);
        node->alpha = jet->alpha;
        if (!world_paused) {
            model_node_light(stage->model, node);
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

int cave_03_jets_end(Stage *stage)
{
    SignalJet *jet = cave_03_jets;
    for (int i = 0; i < CAVE_03_JETS; i++, jet++) {
        model_node_remove(stage->model, jet->node);
        jet->node = 0;
        if (jet->list) {
            particle_list_free(jet->list);
        }
        jet->list = 0;
        stage_signal_clear(STG_CAVE_03, jet->key);
        if (jet->sounding) {
            channels_stop_sound_at(CAVE_03_JET_LOOP_SOUND,
                                   &jet->sound_position);
            jet->sounding = 0;
        }
    }
    return 0;
}

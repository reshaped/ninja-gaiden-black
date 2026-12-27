// the swarms: particles that drift from emitters about an object, spin and
// fade. in every mesh of a swarm, each part draws all the particles as quads
// that face the camera

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "camera/view.h"
#include "game/frame.h"
#include "game/play.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "object/feature.h"
#include "object/state.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece/particles.h"
#include "unit/unit.h"
#include "object/swarm/values.inc"

#define SWARM_NO_MESH (-1) // an entry of Swarm.meshes that names no mesh

#include "object/swarm.h"

void swarm_meshes_set_radius(int index, Swarm *swarm);
void swarm_step(int index, Swarm *swarm);
void swarm_queue(int index, Swarm *swarm);
void swarm_emit(Swarm *swarm, int index);
void swarm_pick_acceleration(const SwarmKind *kind, SwarmParticle *particle);
void swarm_draw(Swarm *swarm, Material *material);

// the swarm at an offset in section 1 of an object's file. the file's record
// has no room for native addresses, so arm64 uses the copy bound to it
#ifdef NGB_ARM64
#define SWARM_AT(file, offset) ngb::object_swarm(&(file)->pack, offset)
#else
#define SWARM_AT(file, offset) (Swarm *)model_file_section_1_at(file, offset)
#endif

// point the swarm at its tables
//
// @hack link: swarm_place uses __forceinline. inline alone would let the link
// leave it out of line in the features
static __forceinline void swarm_place(Unit *unit, Swarm *swarm)
{
    swarm->kind =
        (SwarmKind *)model_file_section_1_at(unit->file, swarm->kind_offset);
    swarm->emitters = (SwarmEmitter *)model_file_section_1_at(
        unit->file, swarm->emitters_offset);
    swarm->meshes =
        (int *)model_file_section_1_at(unit->file, swarm->meshes_offset);
    swarm->particles = (SwarmParticle *)pack_entry(&unit->file->pack,
                                                   swarm->particles_section);
#ifndef NGB_ARM64
    // the section holds 4-byte addresses. arm64 binds a list of its own
    swarm->shown =
        (SwarmParticle **)pack_entry(&unit->file->pack, swarm->shown_section);
#endif
}

// the share of its velocity a particle keeps each step
float swarm_velocity_keep = SWARM_VELOCITY_KEEP_INITIAL;

float unread_446158[6] = {
#include "object/swarm/unread_446158.inc"
};

int *swarm_feature_take(int index, int *feature)
{
    Unit *unit = &units[index];
    Swarm *swarm = SWARM_AT(unit->file, feature[1]);
    swarm->running = 0;
    swarm_place(unit, swarm);
    swarm->shown_count = 0;
    swarm_meshes_set_radius(index, swarm);
    return feature + FEATURE_WORDS;
}

int *swarm_feature_reset(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    Swarm *swarm = SWARM_AT(units[index].file, feature[1]);
    swarm->running = 0;
    swarm_place(&units[index], swarm);
    swarm->shown_count = 0;
    if (state->move_steps == 0) {
        unsigned int count = swarm->particle_count;
        SwarmParticle *particles = swarm->particles;
        for (unsigned int i = 0; i < count; i++) {
            particles[i].life = 0;
        }
    }
    return feature + FEATURE_WORDS;
}

int *swarm_feature_step(int index, int *feature)
{
    Unit *unit = &units[index];
    Swarm *swarm = SWARM_AT(unit->file, feature[1]);
    if (swarm->running == 0) {
        return feature + FEATURE_WORDS;
    }
    swarm_place(unit, swarm);
    swarm_step(index, swarm);
    return feature + FEATURE_WORDS;
}

int *swarm_feature_queue(int index, int *feature)
{
    Unit *unit = &units[index];
    Swarm *swarm = SWARM_AT(unit->file, feature[1]);
    if (swarm->shown_count == 0) {
        swarm->running = 0;
        return feature + FEATURE_WORDS;
    }
    swarm_place(unit, swarm);
    swarm_queue(index, swarm);
    return feature + FEATURE_WORDS;
}

int *swarm_feature_emit(int index, int *feature)
{
    Unit *unit = &units[index];
    Swarm *swarm = SWARM_AT(unit->file, feature[1]);
    swarm->running = 1;
    swarm_place(unit, swarm);
    swarm_emit(swarm, index);
    return feature + FEATURE_WORDS;
}

// wide enough to keep a mesh in view wherever its particles go
#define SWARM_MESH_RADIUS 100.0F

void swarm_meshes_set_radius(int index, Swarm *swarm)
{
    Model *model = units[index].model;
    unsigned int count = swarm->mesh_count;
    int *meshes = swarm->meshes;
    for (unsigned int i = 0; i < count; i++, meshes++) {
        if (*meshes != SWARM_NO_MESH) {
            model_file_mesh(model->file, *meshes)->sphere.w = SWARM_MESH_RADIUS;
        }
    }
}

// move each particle a step, and list those to draw
void swarm_step(int index, Swarm *swarm)
{
    Unit *unit = &units[index];
    SwarmKind *kind = swarm->kind;
    unsigned int count = swarm->particle_count;
    SwarmParticle **shown = swarm->shown;
    SwarmParticle *particle = swarm->particles;
    if (world_paused) {
        return;
    }
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    matrix_load_at(&unit->matrices[0], unit->position);
    swarm->shown_count = 0;
    for (unsigned int i = 0; i < count; i++, particle++) {
        if (!particle->life) {
            continue;
        }
        // no emitter uses this delay before motion starts
        if (particle->life > particle->start_life) {
            particle->life--;
            continue;
        }
        particle->position[0] += particle->velocity[0] * frame_step;
        particle->position[1] += particle->velocity[1] * frame_step;
        particle->position[2] += particle->velocity[2] * frame_step;
        particle->velocity[0] =
            (particle->acceleration[0] * frame_step + particle->velocity[0]) *
            swarm_velocity_keep;
        particle->velocity[1] =
            (particle->acceleration[1] * frame_step + particle->velocity[1]) *
            swarm_velocity_keep;
        particle->velocity[2] =
            (particle->acceleration[2] * frame_step + particle->velocity[2]) *
            swarm_velocity_keep;
        particle->scale += particle->growth;
        particle->angle += particle->spin;
        if (particle->life > particle->start_life - kind->fade_in) {
            particle->alpha = (float)(particle->start_life - particle->life) /
                              (float)kind->fade_in;
        } else if (particle->life < kind->fade_out) {
            particle->alpha = kind->fade_keep * particle->alpha;
        } else {
            particle->alpha = 1.0F;
        }
        if (particle->life & 1) {
            particle->flicker =
                kind->flicker_range * RANDOM_FRACTION() + kind->flicker_base;
        }
        if (particle->life % kind->pick_period == 0) {
            swarm_pick_acceleration(kind, particle);
        }
        shown[swarm->shown_count++] = particle;
        particle->life--;
    }
    matrix_load(&saved);
}

// each slot moves the next mesh this far toward the camera, even if the slot
// itself is SWARM_NO_MESH
#define SWARM_MESH_SPACING 0.1F

// queue each of the swarm's meshes at the object. each part of one calls
// swarm_draw as it draws
void swarm_queue(int index, Swarm *swarm)
{
    Unit *unit = &units[index];
    unsigned int count = swarm->mesh_count;
    int *meshes = swarm->meshes;
    if (!swarm->shown_count) {
        return;
    }
    if (steps_left().count) {
        return;
    }
    PassStates *list = 0;
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_commands_take(0);
    if (!command) {
        return;
    }
    command->kind = STATE_CALL_WITH_MATERIAL;
    command->stage = STATE_STAGE_MATERIAL;
    command->first = (StateWord)STATE_MATERIAL_CALLBACK(swarm_draw);
    command->second = (StateWord)swarm;
    command->next = states->draw;
    states->draw = command;
    command++;
    state_command_count = command - state_commands;
    if (state_command_count >= STATE_COMMANDS) {
        return;
    }
    Vector nearer;
    nearer.x = camera.position.x - unit->position[0];
    nearer.y = camera.position.y - unit->position[1];
    nearer.z = camera.position.z - unit->position[2];
    vector_set_length(&nearer, &nearer, SWARM_MESH_SPACING);
    __declspec(align(16)) Matrix matrix;
    matrix_copy(&matrix, &unit->matrices[0]);
    matrix._41 = unit->position[0];
    matrix._42 = unit->position[1];
    matrix._43 = unit->position[2];
    for (unsigned int i = 0; i < count; i++, meshes++) {
        if (*meshes != SWARM_NO_MESH) {
            mesh_queue(unit->model, list, *meshes, &matrix, 1.0F,
                       DRAW_GROUP_FRAME);
        }
        matrix._41 += nearer.x;
        matrix._42 += nearer.y;
        matrix._43 += nearer.z;
    }
}

// start particles from emitters active at the current step
void swarm_emit(Swarm *swarm, int index)
{
    __declspec(align(16)) Matrix saved;
    Vector position;
    Vector axis;
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    SwarmKind *kind = swarm->kind;
    unsigned int emitter_count = swarm->emitter_count;
    SwarmEmitter *emitter = swarm->emitters;
    unsigned int particle_count = swarm->particle_count;
    SwarmParticle *particle = swarm->particles;
    matrix_current_get(&saved);
    matrix_load_at(&unit->matrices[0], unit->position);
    unsigned int j = 0;
    for (unsigned int i = 0; i < emitter_count; i++, emitter++) {
        if (state->move_steps < emitter->start ||
            emitter->end < state->move_steps) {
            continue;
        }
        unsigned int count = (unsigned int)FLOAT_WORD(
            (emitter->count_range * RANDOM_FRACTION() + emitter->count_base));
        for (; j < particle_count && count; j++, particle++) {
            if (particle->life) {
                continue;
            }
            Vector velocity;
            position.x = emitter->position_range[0] * RANDOM_FRACTION() +
                         emitter->position_base[0];
            position.y = emitter->position_range[1] * RANDOM_FRACTION() +
                         emitter->position_base[1];
            position.z = emitter->position_range[2] * RANDOM_FRACTION() +
                         emitter->position_base[2];
            velocity.x = emitter->velocity_range[0] * RANDOM_FRACTION() +
                         emitter->velocity_base[0];
            velocity.y = emitter->velocity_range[1] * RANDOM_FRACTION() +
                         emitter->velocity_base[1];
            velocity.z = emitter->velocity_range[2] * RANDOM_FRACTION() +
                         emitter->velocity_base[2];
            axis.x = emitter->acceleration_range[0] * RANDOM_FRACTION() +
                     emitter->acceleration_base[0];
            axis.y = emitter->acceleration_range[1] * RANDOM_FRACTION() +
                     emitter->acceleration_base[1];
            axis.z = emitter->acceleration_range[2] * RANDOM_FRACTION() +
                     emitter->acceleration_base[2];
            matrix_transform_point(&matrix_current, &position.x, &position.x);
            matrix_transform_direction(&matrix_current, &velocity.x,
                                       &velocity.x);
            matrix_transform_direction(&matrix_current, &axis.x, &axis.x);
            particle->position[0] = position.x;
            particle->position[1] = position.y;
            particle->position[2] = position.z;
            particle->velocity[0] = velocity.x;
            particle->velocity[1] = velocity.y;
            particle->velocity[2] = velocity.z;
            particle->acceleration[0] = axis.x;
            particle->acceleration[1] = axis.y;
            particle->acceleration[2] = axis.z;
            particle->scale =
                kind->scale_range * RANDOM_FRACTION() + kind->scale_base;
            particle->growth =
                kind->growth_range * RANDOM_FRACTION() + kind->growth_base;
            particle->angle = TURN_RADIANS * RANDOM_FRACTION();
            particle->spin =
                kind->spin_range * RANDOM_FRACTION() + kind->spin_base;
            particle->alpha = 1.0F;
            particle->flicker =
                kind->flicker_range * RANDOM_FRACTION() + kind->flicker_base;
            particle->life = kind->life;
            particle->life += rand() % kind->life;
            particle->start_life = particle->life;
            count--;
        }
    }
    matrix_load(&saved);
}

// give particle an acceleration of kind's, turned by the current matrix
void swarm_pick_acceleration(const SwarmKind *kind, SwarmParticle *particle)
{
    Vector acceleration;
    acceleration.x = kind->acceleration_range[0] * RANDOM_FRACTION() +
                     kind->acceleration_base[0];
    acceleration.y = kind->acceleration_range[1] * RANDOM_FRACTION() +
                     kind->acceleration_base[1];
    acceleration.z = kind->acceleration_range[2] * RANDOM_FRACTION() +
                     kind->acceleration_base[2];
    // @hack redundant: a w that nothing reads
    acceleration.w = 0.0F;
    matrix_transform_direction(&matrix_current, &acceleration.x,
                               &acceleration.x);
    particle->acceleration[0] = acceleration.x;
    particle->acceleration[1] = acceleration.y;
    particle->acceleration[2] = acceleration.z;
}

// draw one camera-facing triangle strip per visible particle. leave the last
// strip in place for material_draw to draw after this call. the material must
// use its run's indices and leave one texture stage free for the particle
// colour. neither requirement is checked
//
// alternate between two matrices because world_set_cached compares addresses
void swarm_draw(Swarm *swarm, Material *material)
{
    SwarmParticle **shown = swarm->shown;
    if (swarm->shown_count == 0) {
        return;
    }
    unsigned int stage = material->stage_count;
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG1,
                                          D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLORARG2,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                          D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG1,
                                          D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAARG2,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                          D3DTOP_MODULATE);
    unsigned int next_stage = stage + 1;
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    if (next_stage < D3DTSS_MAXSTAGES) {
        texture_set_cached(next_stage, 0);
        texture_stage_state_set_cached_inline(next_stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(next_stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
    SwarmParticle *particle = *shown;
    __declspec(align(16)) Matrix matrices[2];
    int which = 0;
    Matrix *matrix = &matrices[which];
    const Matrix *rotation = &camera_matrices.rotation;
    which ^= 1;
    matrix_copy(matrix, rotation);
    for (int axis = 0; axis < 3; axis++) {
        matrix->m[12 + axis] = particle->position[axis];
    }
    matrix_rotate_z_radians_in(matrix, particle->angle);
    matrix_scale_xy_in(matrix, particle->scale, particle->scale);
    // @bug memory: the cache keeps a stack address after return. an odd
    // shown_count leaves matrices[0] cached. if the next part reuses that
    // address, world_set_cached skips the update. the first particle then
    // appears where the previous part drew its last particle
    world_set_cached(matrix);
    unsigned int color = (int)(particle->flicker * particle->alpha * 255.0F)
                             << 24 |
                         PARTICLE_FACTOR_WHITE;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    shown++;
    for (unsigned int i = 1; i < swarm->shown_count; i++, shown++) {
        D3DDevice_DrawIndexedVertices(
            D3DPT_TRIANGLESTRIP, material->index_bytes / sizeof(unsigned short),
            MATERIAL_INDICES(material->run->indices, material->index_offset,
                             material->index_bytes));
        particle = *shown;
        matrix = &matrices[which];
        which ^= 1;
        matrix_copy(matrix, rotation);
        for (int axis = 0; axis < 3; axis++) {
            matrix->m[12 + axis] = particle->position[axis];
        }
        {
            float c = cosf(particle->angle);
            float s = sinf(particle->angle);
            float x = matrix->m[0];
            float y = matrix->m[1];
            float z = matrix->m[2];

            float first_x = x * c;
            matrix->m[0] = matrix->m[4] * s + first_x;
            float first_y = y * c;
            matrix->m[1] = matrix->m[5] * s + first_y;
            float first_z = z * c;
            matrix->m[2] = matrix->m[6] * s + first_z;

            float second_x = matrix->m[4] * c;
            matrix->m[4] = (-s) * x + second_x;
            float second_y = matrix->m[5] * c;
            matrix->m[5] = (-s) * y + second_y;
            float second_z = matrix->m[6] * c;
            matrix->m[6] = (-s) * z + second_z;
        }
        matrix_scale_xy_in(matrix, particle->scale, particle->scale);
        world_set_cached(matrix);
        color = (int)(particle->flicker * particle->alpha * 255.0F) << 24 |
                PARTICLE_FACTOR_WHITE;
        render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    }
}

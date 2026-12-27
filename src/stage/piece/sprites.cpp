// the sprites of OCP2_SPRITES (stage/piece/ocp2.h), which rise and fade, and
// the default entries of the sprites and the jets

#include <d3d8.h>
#include <d3d8types.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "map/file.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/ocp2.h"
#include "stage/piece/particles.h"
#include "stage/stage.h"

void ocp2_sprites_draw(Ocp2Request *request, Material *material);

PieceParticle ocp2_default_sprites[OCP2_DEFAULTS] = {0};

Jet ocp2_default_jets[OCP2_DEFAULTS] = {0};

PieceParticleDraw ocp2_default_draws[OCP2_DEFAULTS] = {0};

void ocp2_default_sprites_fill(PieceParticleEntry *entry, int index)
{
    entry->particles = &ocp2_default_sprites[index];
    entry->draws = &ocp2_default_draws[index];
    entry->count = 1;
}

void ocp2_sprites_start(PieceParticleEntry *entry, Ocp2Request *request,
                        Stage *stage, int stage_index, int index)
{
    PieceParticleKind *kind = request->kinds;
    if (!kind->relocated) {
        if (kind->colors_address) {
            kind->colors_address += map_file_base();
        }
        kind->relocated = 1;
    }
    if (request->index < 0) {
        PieceParticle *particle = entry->particles;
        for (unsigned int i = 0; i < request->count; i++, particle++) {
            particle->kind = 0;
            particle->age = kind->life;
        }
    }
}

// start particle at random, as request's kind has it, turned from the current
// MapFrame's axes to the world's
void ocp2_sprite_start(PieceParticle *particle, const Ocp2Request *request)
{
    PieceParticleKind *kind = request->kinds;
    Vector position;
    Vector velocity;
    position.x = kind->position[0];
    position.y = kind->position[1];
    position.z = kind->position[2];
    position.w = 0.0F;
    velocity.x = (random_fraction() - 0.5F) * kind->wander;
    velocity.y = kind->lift;
    velocity.z = (random_fraction() - 0.5F) * kind->wander;
    velocity.w = 0.0F;
    float spread = kind->spread;
    floats4_transform(&position.x, &position.x,
                      &map_frames[map_frame_current].to_world);
    floats4_transform(&velocity.x, &velocity.x,
                      &map_frames[map_frame_current].to_world);
    particle->position.x = (random_fraction() - 0.5F) * spread + position.x;
    particle->position.y = (random_fraction() - 0.5F) * spread + position.y;
    particle->position.z = (random_fraction() - 0.5F) * spread + position.z;
    particle->position.w = 1.0F;
    particle->velocity.x = velocity.x;
    particle->velocity.y = velocity.y;
    particle->velocity.z = velocity.z;
    particle->velocity.w = 0.0F;
    particle->angle = random_fraction() * TURN_RADIANS;
    particle->spin = kind->spin_range * RANDOM_FRACTION() + kind->spin_base;
    particle->scale = kind->scale_range * RANDOM_FRACTION() + kind->scale_base;
    particle->growth =
        kind->growth_range * RANDOM_FRACTION() + kind->growth_base;
    particle->color = kind->colors[rand() % kind->color_count];
    particle->age = 0;
}

void ocp2_sprites_step(PieceParticleEntry *entry, Ocp2Request *request,
                       Stage *stage, int stage_index, int index)
{
    PieceParticleKind *kind = request->kinds;
    unsigned int starts =
        FLOAT_WORD(random_fraction() * kind->start_range + kind->start_base);
    Vector push;
    push.x = kind->push_x;
    push.y = 0.0F;
    push.z = kind->push_z;
    push.w = 0.0F;
    floats4_transform(&push.x, &push.x,
                      &map_frames[map_frame_current].to_world);
    PieceParticle *particle = entry->particles;
    PieceParticleDraw *draw = entry->draws;
    unsigned int draw_count = 0;
    for (unsigned int i = 0; i < request->count; i++, particle++) {
        if (particle->age < kind->life) {
            vector_add(&particle->position, &particle->position,
                       &particle->velocity);
            particle->angle += particle->age * particle->spin / kind->life;
            particle->scale += particle->growth;
            particle->velocity.y *= 1.0F - kind->drag;
            particle->velocity.y += kind->lift;
            if (random_fraction() < kind->push_chance) {
                particle->velocity.x += push.x;
                particle->velocity.z += push.z;
            }
            particle->age++;
            draw->particle = particle;
            draw->key = 0;
            draw++;
            draw_count++;
        } else if (starts > 0) {
            ocp2_sprite_start(particle, request);
            starts--;
        }
    }
    entry->draw_count = draw_count;
}

void particle_draws_clear(PieceParticleEntry *entry)
{
    entry->draw_count = 0;
}

void ocp2_sprites_queue(PieceParticleEntry *entry, Ocp2Request *request,
                        Stage *stage, int stage_index, int index)
{
    ModelNode *node = stage->pieces[index].node;
    if (steps_left().count) {
        return;
    }
    PassStates *states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(states->draw, command, STATE_CALL_WITH_MATERIAL,
                       STATE_STAGE_MATERIAL,
                       (StateWord)STATE_MATERIAL_CALLBACK(ocp2_sprites_draw),
                       (StateWord)request);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// draw all but the last sprite here. the mesh part's normal draw uses the last
// sprite's transform, or the node transform when the list is empty
void ocp2_sprites_draw(Ocp2Request *request, Material *material)
{
    PieceParticleEntry *entry = request->entry;
    PieceParticleKind *kind = request->kinds;
    unsigned int texture_stage = material->stage_count;
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLORARG1,
                                          D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLORARG2,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLOROP,
                                          D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAARG1,
                                          D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAARG2,
                                          D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAOP,
                                          D3DTOP_MODULATE);
    texture_stage++;
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    if (texture_stage < D3DTSS_MAXSTAGES) {
        texture_set_cached(texture_stage, 0);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
    if (entry->draw_count == 0) {
        return;
    }
    PieceParticleDraw *draw = entry->draws;
    PieceParticle *particle = draw->particle;
    // two, since world_set_cached skips a matrix at the last one's address
    __declspec(align(16)) Matrix matrices[2];
    const Matrix *rotation = &camera_matrices.rotation;
    const float *origin = &request->position.x;
    const float *at = &particle->position.x;
    int which = 0;
    Matrix *matrix = &matrices[which];
    which ^= 1;
    matrix_copy(matrix, rotation);
    matrix->m[12] = at[0] + origin[0];
    matrix->m[13] = at[1] + origin[1];
    matrix->m[14] = at[2] + origin[2];
    matrix_rotate_z_radians_in(matrix, particle->angle);
    matrix_scale_xy_in(matrix, particle->scale, particle->scale);
    // @bug memory: state_cache retains a stack address. after an odd count of
    // at least three sprites, the next part can draw its first sprite at the
    // previous part's last position
    world_set_cached(matrix);
    unsigned int alpha = particle_alpha(particle, kind);
    unsigned int rgb = particle->color;
    unsigned int color = alpha << 24 | rgb;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    // @hack redundant: a turn about the sprite's position that never runs
    if (0) {
        matrix_translate_xyz_in(at[0], at[1], at[2], matrix);
        matrix_rotate_z_radians_in(matrix, particle->angle);
        matrix_translate_xyz_in(-at[0], -at[1], -at[2], matrix);
    }
    draw++;
    for (unsigned int i = 1; i < entry->draw_count; i++, draw++) {
        particle = draw->particle;
        unsigned int index_count =
            material->index_bytes / sizeof(unsigned short);
        VertexRun *run = material->run;
        D3DResource *index_buffer = run->indices;
#ifdef NGB_ARM64
        const unsigned short *indices = MATERIAL_INDICES(
            index_buffer, material->index_offset, material->index_bytes);
#else
        unsigned int data = index_buffer->Data;
        const unsigned short *indices =
            (const unsigned short *)(data + material->index_offset);
#endif
        D3DDevice_DrawIndexedVertices(D3DPT_TRIANGLESTRIP, index_count,
                                      indices);
        matrix = &matrices[which];
        which ^= 1;
        matrix_copy(matrix, rotation);
        at = &particle->position.x;
        matrix->m[12] = at[0] + origin[0];
        matrix->m[13] = at[1] + origin[1];
        matrix->m[14] = at[2] + origin[2];
        matrix_rotate_z_radians_in(matrix, particle->angle);
        matrix_scale_xy_in(matrix, particle->scale, particle->scale);
        world_set_cached(matrix);
        unsigned int alpha = particle_alpha(particle, kind);
        unsigned int rgb = particle->color;
        color = alpha << 24 | rgb;
        render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    }
}

void ocp2_default_jets_fill(PieceParticleEntry *entry, int index)
{
    entry->jets = &ocp2_default_jets[index];
    entry->draws = &ocp2_default_draws[index];
    entry->count = 1;
}

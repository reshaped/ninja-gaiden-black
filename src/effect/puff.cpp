// the puffs, and the texture factor that colours and fades each as it draws

#include <d3d8types.h>
#include "camera/view.h"
#include "effect/puff.h"
#include "game/play.h"
#include "map/file.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/material.h"
#include "model/model.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "effect/puff/values.inc"

#define PUFFS 256

void puff_texture_factor_set(Puff *puff, Material *material);

// number of consecutive meshes starting at
// slow_banded_particles->meshes->first. each stays visible for last - first
// steps
int puff_mesh_count = PUFF_MESH_COUNT_INITIAL;

float texture_factor_fade_color[4] = {
#include "effect/puff/texture_factor_fade_color.inc"
};

Puff puffs[PUFFS] = {0};

// return a free puff, or null where all are in use
Puff *puff_find_free(void)
{
    Puff *puff = puffs;
    unsigned int i;
    for (i = 0; i < PUFFS; i++, puff++) {
        if (!puff->used) {
            break;
        }
    }
    return i == PUFFS ? 0 : puff;
}

// set the values that both puffs in puffs_add_pair share
//
// @hack redundant: set drag, position and scale here and again after each call
// instead of setting each once in the order Puff declares them
static inline void puff_pair_start(Puff *puff, float alpha)
{
    puff->drag = 0.13F;
    puff->rise = -0.002F;
    puff->position.x = 0.0F;
    puff->position.y = 0.0F;
    puff->position.z = 0.0F;
    puff->velocity.x = 0.0F;
    puff->velocity.y = 0.0F;
    puff->velocity.z = 0.0F;
    puff->animation_step = 0;
    puff->scale.x = 1.0F;
    puff->scale.y = 1.0F;
    puff->scale.z = 1.0F;
    puff->used = 1;
    puff->age = 0;
    puff->life = 120;
    puff->fade_from = 80;
    puff->alpha = alpha;
}

void puffs_add_pair(const float *position)
{
    Puff *puff = puff_find_free();
    if (!puff) {
        return;
    }
    puff_pair_start(puff, 0.33F);
    puff->drag = random_fraction() * 0.02F + 0.18F;
    // @hack redundant: rise and scale.z stored again as puff_pair_start
    // left them, for both puffs, and the second puff's scale.x too
    puff->rise = -0.002F;
    puff->position.x = (random_fraction() - 0.5F) * 0.05F + position[0];
    puff->position.y = (random_fraction() - 0.5F) * 0.01F + position[1];
    puff->position.z = (random_fraction() - 0.5F) * 0.05F + position[2];
    puff->scale.x = 2.0F;
    puff->scale.y = 2.0F;
    puff->scale.z = 1.0F;
    puff = puff_find_free();
    if (!puff) {
        return;
    }
    puff_pair_start(puff, 0.67F);
    puff->drag = random_fraction() * 0.02F + 0.11F;
    puff->rise = -0.002F;
    puff->position.x = (random_fraction() - 0.5F) * 0.05F + position[0];
    puff->position.y = (random_fraction() - 0.5F) * 0.01F + position[1];
    puff->position.z = (random_fraction() - 0.5F) * 0.05F + position[2];
    puff->scale.x = 1.0F;
    puff->scale.y = 1.4F;
    puff->scale.z = 1.0F;
}

void puff_add(const float *position, const float *velocity, float alpha,
              float size, float drag, float rise, int life, int fade_from)
{
    Puff *puff = puff_find_free();
    if (puff) {
        // @hack redundant: set position and velocity to 0 and scale to 1, then
        // overwrite all three. one assignment per field is enough
        puff->animation_step = 0;
        puff->position.x = 0.0F;
        puff->position.y = 0.0F;
        puff->position.z = 0.0F;
        puff->age = 0;
        puff->alpha = alpha;
        puff->drag = drag;
        puff->velocity.x = 0.0F;
        puff->velocity.y = 0.0F;
        puff->velocity.z = 0.0F;
        puff->scale.x = 1.0F;
        puff->scale.y = 1.0F;
        puff->scale.z = 1.0F;
        puff->rise = rise;
        puff->used = 1;
        puff->life = life;
        puff->fade_from = fade_from;
        puff->position.x = position[0];
        puff->position.y = position[1];
        puff->position.z = position[2];
        puff->velocity.x = velocity[0];
        puff->velocity.y = velocity[1];
        puff->velocity.z = velocity[2];
        puff->scale.x = size;
        puff->scale.y = size;
        puff->scale.z = 1.0F;
    }
}

void puffs_reset(void)
{
    // @hack link: advance puff alongside i instead of using puffs[i]. this
    // preserves the code in effect_systems_end, which inlines puffs_reset
    Puff *puff = puffs;
    for (int i = 0; i < PUFFS; i++, puff++) {
        puff->used = 0;
    }
}

void puffs_step(void)
{
    if (world_paused == 1) {
        return;
    }
    EffectMeshes *meshes = slow_banded_particles->meshes;
    short span = meshes->last - meshes->first;
    Puff *puff = puffs;
    for (int i = 0; i < PUFFS; i++, puff++) {
        if (puff->used) {
            if (puff->age < puff->life) {
                puff->age++;
            } else {
                puff->used = 0;
            }
            puff->velocity.x = puff->velocity.x - puff->drag * puff->velocity.x;
            puff->velocity.y =
                puff->velocity.y + (puff->rise - puff->drag * puff->velocity.y);
            puff->velocity.z = puff->velocity.z - puff->drag * puff->velocity.z;
            puff->position.x += puff->velocity.x;
            puff->position.y += puff->velocity.y;
            puff->position.z += puff->velocity.z;
            puff->animation_step =
                (puff->animation_step + 1) % (span * puff_mesh_count);
        }
    }
}

// a puff is drawn this far toward the camera from its position
#define PUFF_TOWARD_CAMERA 0.3F

void puff_meshes_queue(void)
{
    Vector toward;
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    matrix_load_base();
    Puff *puff = puffs;
    for (unsigned int i = 0; i < PUFFS; i++, puff++) {
        if (!puff->used) {
            continue;
        }
        __declspec(align(16)) Matrix matrix;
        matrix_base_get(&matrix);
        toward.x = camera.position.x - puff->position.x;
        toward.y = camera.position.y - puff->position.y;
        toward.z = camera.position.z - puff->position.z;
        vector_set_length(&toward, &toward, PUFF_TOWARD_CAMERA);
        matrix.m[12] = puff->position.x + toward.x;
        matrix.m[13] = puff->position.y + toward.y;
        matrix.m[14] = puff->position.z + toward.z;
        matrix_rotate_y_angle_in(&matrix, camera.angle_y);
        matrix_rotate_x_angle_in(&matrix, -camera.angle_x);
        float *m = matrix.m;
        for (int k = 0; k < 3; k++, m++) {
            m[0] *= puff->scale.x;
            m[4] *= puff->scale.y;
        }
        Model *model = slow_banded_particles->model;
        short first = slow_banded_particles->meshes->first;
        short span = slow_banded_particles->meshes->last - first;
        PassStates *list = 0;
        PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
        if (!states) {
            return;
        }
        StateCommand *command = state_command_next();
        if (!command) {
            return;
        }
        command->kind = STATE_CALL_WITH_MATERIAL;
        command->stage = STATE_STAGE_MATERIAL;
        command->first =
            (StateWord)STATE_MATERIAL_CALLBACK(puff_texture_factor_set);
        command->second = (StateWord)puff;
        command->next = states->draw;
        states->draw = command;
        // @hack spelling: compute the count from the pointer just past the
        // command instead of using state_command_count++
        command++;
        state_command_count = command - state_commands;
        if (state_command_count >= STATE_COMMANDS) {
            return;
        }
        mesh_queue(model, list, puff->animation_step / span + first, &matrix,
                   1.0F, DRAW_GROUP_FRAME);
    }
    matrix_load(&saved);
}

#define PUFF_FADE_IN_STEPS 2

// the StateCommandMaterialCall for a puff's mesh. in the first stage after the
// material stages, modulate the mesh by the fade colour at the puff's alpha.
// material must have fewer than D3DTSS_MAXSTAGES stages.
// puff_texture_factor_set doesn't check this limit
void puff_texture_factor_set(Puff *puff, Material *material)
{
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
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    float alpha = puff->alpha;
    if (puff->age > puff->fade_from) {
        alpha = (float)(puff->life - puff->age) /
                (float)(puff->life - puff->fade_from) * alpha;
    } else if (puff->age < PUFF_FADE_IN_STEPS) {
        alpha = (float)puff->age * alpha / PUFF_FADE_IN_STEPS;
    }
    Vector color;
    // @hack type: read texture_factor_fade_color as a Vector instead of copying
    // one float at a time
    vector_copy(&color, (Vector *)texture_factor_fade_color);
    color.w *= alpha;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color_pack(&color.x));
}

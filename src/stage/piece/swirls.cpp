// the swirls of OCP2_SWIRLS (stage/piece/ocp2.h), which wander in a box about
// the camera

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "d3d8/device.h"
#include "map/file.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "scene/scene.h"
#include "stage/piece.h"
#include "stage/piece/ocp2.h"
#include "stage/piece/particles.h"
#include "stage/piece/shown.h"
#include "stage/stage.h"

void ocp2_swirls_draw(Ocp2Request *request, Material *material);
void ocp2_swirl_start(const FleckSource *source, Fleck *swirl);
void ocp2_swirl_states_set(const FleckSource *source, Fleck *swirl, float scale,
                           const Matrix *from_view);

void ocp2_swirls_start(PieceParticleEntry *entry, Ocp2Request *request,
                       Stage *stage, int stage_index, int index)
{
    FleckSource *source = request->source;
    if (!source->relocated) {
        if (source->spans_address) {
            source->spans_address += map_file_base();
        }
        source->relocated = 1;
    }
    if (request->index < 0) {
        Fleck *swirl = entry->flecks;
        for (unsigned int i = 0; i < request->count; i++, swirl++) {
            ocp2_swirl_start(source, swirl);
        }
    }
}

void ocp2_swirls_step(PieceParticleEntry *entry, Ocp2Request *request,
                      Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (scene_state != SCENE_STARTING && scene_state != SCENE_RUNNING &&
        scene_state != SCENE_WAITING) {
        return;
    }
    FleckSource *source = request->source;
    if (source->spans) {
        // piece_spans_step reads the spans from the piece's data
        void *data = piece->data;
        piece->spans = source->spans;
        piece_spans_step(stage->pieces, stage_index, index);
        piece->data = data;
    }
    if (!piece->shown) {
        return;
    }
    PieceParticleDraw *draw = entry->draws;
    Fleck *swirl = entry->flecks;
    unsigned int draw_count = 0;
    Vector drift;
    vector_transform_inline(&drift, &source->drift, &camera_matrices.view);
    drift.z = 0.0F;
    for (unsigned int i = 0; i < request->count; i++, swirl++) {
        swirl->position.x += drift.x;
        swirl->position.y += drift.y;
        swirl->position.z += drift.z;
        float *velocity = &swirl->velocity.x;
        swirl->position.x += velocity[0];
        swirl->position.y += velocity[1];
        swirl->position.z += swirl->velocity.z;
        float *turns = &swirl->turns.x;
        velocity[0] += turns[0];
        velocity[1] += turns[1];
        velocity[2] += turns[2];
        if (--swirl->countdown == 0) {
            turns[0] = fleck_turn(source, velocity[0]);
            turns[1] = fleck_turn(source, velocity[1]);
            swirl->turns.z = 0.0F;
            swirl->countdown = source->period;
        }
        const float &width = source->extent[0];
        swirl->position.x -=
            (float)((int)swirl->position.x / (int)width) * width;
        swirl->position.y -=
            (float)((int)swirl->position.y / (int)source->extent[1]) *
            source->extent[1];
        if (swirl->position.x < 0.0F) {
            swirl->position.x += width;
        }
        if (swirl->position.y < 0.0F) {
            swirl->position.y += source->extent[1];
        }
        swirl->turn += swirl->spin;
        draw->fleck = swirl;
        draw->key = 0;
        draw++;
        draw_count++;
    }
    entry->draw_count = draw_count;
}

void ocp2_swirls_queue(PieceParticleEntry *entry, Ocp2Request *request,
                       Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    ModelNode *node = piece->node;
    if (!scene_is_playing()) {
        return;
    }
    if (!piece->shown) {
        return;
    }
    if (steps_left().count) {
        return;
    }
    PassStates *states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_commands_take(0);
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(states->draw, command, STATE_CALL_WITH_MATERIAL,
                       STATE_STAGE_MATERIAL,
                       (StateWord)STATE_MATERIAL_CALLBACK(ocp2_swirls_draw),
                       (StateWord)request);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// draw all but the last swirl here. the mesh part's normal draw uses the last
// swirl's world matrix and texture factor
void ocp2_swirls_draw(Ocp2Request *request, Material *material)
{
    PieceParticleEntry *entry = request->entry;
    FleckSource *source = request->source;
    particle_sprite_states_set(material->stage_count);
    if (!entry->draw_count) {
        return;
    }
    PieceParticleDraw *draw = entry->draws;
    // this keeps a swirl's size on the screen as the view's angle changes
    float scale = tan(camera.view_angle * 0.5F);
    __declspec(align(16)) Matrix from_view;
    matrix_inverse_rigid(&from_view, &camera_matrices.view);
    ocp2_swirl_states_set(source, draw->fleck, scale, &from_view);
    draw++;
    for (unsigned int i = 1; i < entry->draw_count; i++, draw++) {
        Fleck *swirl = draw->fleck;
        D3DDevice_DrawIndexedVertices(
            D3DPT_TRIANGLESTRIP, material->index_bytes / sizeof(unsigned short),
            MATERIAL_INDICES(material->run->indices, material->index_offset,
                             material->index_bytes));
        ocp2_swirl_states_set(source, swirl, scale, &from_view);
    }
}

// start swirl at random in the box. it never moves along the camera's z
void ocp2_swirl_start(const FleckSource *source, Fleck *swirl)
{
    swirl->position.x = source->extent[0] * RANDOM_FRACTION();
    swirl->position.y = source->extent[1] * RANDOM_FRACTION();
    swirl->position.z = source->depth;
    swirl->velocity.x = source->speed * RANDOM_FRACTION();
    swirl->velocity.y = source->speed * RANDOM_FRACTION();
    swirl->velocity.z = 0.0F;
    swirl->turns.x = fleck_turn(source, swirl->velocity.x);
    swirl->turns.y = fleck_turn(source, swirl->velocity.y);
    swirl->turns.z = 0.0F;
    swirl->countdown = source->period;
    swirl->size = RANDOM_RANGE(source->size_range[0], source->size_range[1]);
    swirl->strength =
        RANDOM_RANGE(source->strength_range[0], source->strength_range[1]);
    swirl->turn = RANDOM_RANGE(source->angle_range[0], source->angle_range[1]);
    swirl->spin = RANDOM_RANGE(source->spin_range[0], source->spin_range[1]);
}

// set the world and the texture factor that draw swirl. from_view takes the
// camera's space into the world
void ocp2_swirl_states_set(const FleckSource *source, Fleck *swirl, float scale,
                           const Matrix *from_view)
{
    matrix_push_base();
    float size = swirl->size * scale;
    // the box is centred on the camera
    Vector at;
    at.x = swirl->position.x - source->extent[0] * 0.5F;
    at.y = swirl->position.y - source->extent[1] * 0.5F;
    at.z = swirl->position.z - source->extent[2] * 0.5F;
    matrix_product(&matrix_current, from_view, &matrix_current);
    matrix_translate_xyz(at.x, at.y, at.z);
    matrix_rotate_z_radians(swirl->turn);
    matrix_scale(size, size, size);
    state_cache.transforms[D3DTS_WORLD] = &matrix_current;
    D3DDevice::SetTransform(D3DTS_WORLD, (const D3DMATRIX *)&matrix_current);
    matrix_pop(1);
    unsigned int factor =
        (int)(swirl->strength * 255.0F) << 24 | PARTICLE_FACTOR_WHITE;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, factor);
}

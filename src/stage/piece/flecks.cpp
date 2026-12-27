// the flecks of OCP2_FLECKS (stage/piece/ocp2.h), which drift and flicker in a
// box before the camera

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "map/file.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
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
#include "stage/piece/weather.h"
#include "stage/stage.h"

void ocp2_flecks_draw(Ocp2Request *request, Material *material);
void ocp2_fleck_start(const FleckSource *source, Fleck *fleck);
void ocp2_fleck_states_set(Fleck *fleck, const FleckSource *source,
                           float scale);

PieceParticleDraw ocp2_default_fleck_draws[OCP2_DEFAULTS] = {0};

Fleck ocp2_default_flecks[OCP2_DEFAULTS] = {0};

void ocp2_default_flecks_fill(PieceParticleEntry *entry, int index)
{
    entry->flecks = &ocp2_default_flecks[index];
    entry->draws = &ocp2_default_fleck_draws[index];
    entry->count = 1;
}

void ocp2_flecks_start(PieceParticleEntry *entry, Ocp2Request *request,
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
        Fleck *fleck = entry->flecks;
        for (unsigned int i = 0; i < request->count; i++, fleck++) {
            ocp2_fleck_start(source, fleck);
        }
    }
}

void ocp2_flecks_step(PieceParticleEntry *entry, Ocp2Request *request,
                      Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!scene_is_playing()) {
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
    Fleck *fleck = entry->flecks;
    PieceParticleDraw *draw = entry->draws;
    unsigned int draw_count = 0;
    // transform world coordinates into the box spanning zero to extent.
    // center the box on the view axis, starting depth units ahead of the camera
    __declspec(align(16)) Matrix into;
    matrix_copy_inline(&into, &matrix_base);
    matrix_translate_xyz_in((source->extent[0] * 0.5F),
                            source->extent[1] * 0.5F, -source->depth, &into);
    matrix_product(&into, &camera_matrices.view, &into);
    __declspec(align(16)) Matrix back;
    matrix_inverse_rigid(&back, &into);
    for (unsigned int i = 0; i < request->count; i++, fleck++) {
        vector_add(&fleck->position, &source->drift, &fleck->position);
        vector_add(&fleck->position, &fleck->position, &fleck->velocity);
        vector_add(&fleck->velocity, &fleck->velocity, &fleck->turns);
        if (--fleck->countdown == 0) {
            fleck->turns.x = fleck_turn(source, fleck->velocity.x);
            fleck->turns.y = fleck_turn(source, fleck->velocity.y);
            fleck->turns.z = fleck_turn(source, fleck->velocity.z);
            fleck->countdown = source->period;
        }
        point_wrap_in_box(&fleck->position.x, &into, &back, source->extent);
        draw->fleck = fleck;
        draw->key = 0;
        draw++;
        draw_count++;
    }
    entry->draw_count = draw_count;
}

void ocp2_flecks_queue(PieceParticleEntry *entry, Ocp2Request *request,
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
                       (StateWord)STATE_MATERIAL_CALLBACK(ocp2_flecks_draw),
                       (StateWord)request);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// draw the flecks as a part of the node draws: all but the last here, and the
// last by the part's own draw, with the states set here
void ocp2_flecks_draw(Ocp2Request *request, Material *material)
{
    PieceParticleEntry *entry = request->entry;
    FleckSource *source = request->source;
    particle_sprite_states_set(material->stage_count);
    if (!entry->draw_count) {
        return;
    }
    PieceParticleDraw *draw = entry->draws;
    // keep the fleck's screen size constant as the field of view changes
    float scale = tan(camera.view_angle * 0.5F);
    ocp2_fleck_states_set(draw->fleck, source, scale);
    draw++;
    for (unsigned int i = 1; i < entry->draw_count; i++, draw++) {
        Fleck *fleck = draw->fleck;
        D3DDevice_DrawIndexedVertices(
            D3DPT_TRIANGLESTRIP, material->index_bytes / sizeof(unsigned short),
            MATERIAL_INDICES(material->run->indices, material->index_offset,
                             material->index_bytes));
        ocp2_fleck_states_set(fleck, source, scale);
    }
}

// start fleck at random. the step wraps it from here into the box
void ocp2_fleck_start(const FleckSource *source, Fleck *fleck)
{
    fleck->position.x = RANDOM_FRACTION() * source->extent[0];
    fleck->position.y = RANDOM_FRACTION() * source->extent[1];
    fleck->position.z = RANDOM_FRACTION() * source->extent[2];
    fleck->velocity.x = RANDOM_FRACTION() * source->speed;
    fleck->velocity.y = RANDOM_FRACTION() * source->speed;
    fleck->velocity.z = RANDOM_FRACTION() * source->speed;
    fleck->turns.x = fleck_turn(source, fleck->velocity.x);
    fleck->turns.y = fleck_turn(source, fleck->velocity.y);
    fleck->turns.z = fleck_turn(source, fleck->velocity.z);
    fleck->countdown = source->period;
    fleck->size = RANDOM_RANGE(source->size_range[0], source->size_range[1]);
    fleck->strength =
        RANDOM_RANGE(source->strength_range[0], source->strength_range[1]);
    fleck->turn = 0.0F;
    fleck->spin = 0.0F;
}

// set the world and the texture factor that draw fleck, facing the camera. its
// turn, and how much of its size and strength it has, are picked again each
// draw, which makes it flicker
void ocp2_fleck_states_set(Fleck *fleck, const FleckSource *source, float scale)
{
    matrix_push_base();
    float random = random_fraction();
    float least = 1.0F - source->size_flicker;
    float size = ((1.0F - least) * random + least) * fleck->size * scale;
    matrix_load_at(&camera_matrices.rotation, &fleck->position.x);
    matrix_rotate_z_radians(random_fraction() * TURN_RADIANS);
    matrix_scale(size, size, size);
    transform_set(D3DTS_WORLD, &matrix_current);
    matrix_pop(1);
    random = RANDOM_FRACTION();
    least = 1.0F - source->strength_flicker;
    unsigned int factor =
        (int)(((1.0F - least) * random + least) * fleck->strength * 255.0F)
            << 24 |
        PARTICLE_FACTOR_WHITE;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, factor);
}

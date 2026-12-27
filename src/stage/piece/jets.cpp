// the jets of OCP2_JETS (stage/piece/ocp2.h) throw bursts of sprites from
// a point. the sprites fall, slow down, grow and fade. this file also
// defines ease_power (math/ease.h), the curve that sets how far out a sprite
// starts and how it grows

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "camera/water.h"
#include "game/play.h"
#include "map/file.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/ease.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/particle.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/glow.h"
#include "stage/piece/ocp2.h"
#include "stage/piece/particles.h"
#include "stage/stage.h"

void ocp2_jets_draw(Ocp2Request *request, Material *material);
void ocp2_jet_start(const JetSource *source, Jet *jet, const float *origin,
                    const Vector *direction);
void ocp2_jet_states_set(Jet *jet, const JetSource *source);

void ocp2_jets_start(PieceParticleEntry *entry, Ocp2Request *request,
                     Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    JetSource *source = request->jet;
    if (request->index < 0) {
        Jet *jet = entry->jets;
        for (unsigned int i = 0; i < request->count; i++) {
            jet[i].age = source->life;
        }
    }
    if (!source->relocated) {
        // @bug logic: relocating a zero offset makes a source without modes
        // read the start of the map data as its mode table
        source->modes_address += map_file_base();
        source->relocated = 1;
    }
    JetModes *modes = source->modes;
    if (!modes) {
        return;
    }
    int mode;
    int sort_key;
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
    case CAMERA_WATER_STAYED_UNDER:
        mode = modes->mode_under;
        sort_key = modes->sort_key_under;
        break;
    case CAMERA_WATER_STAYED_ABOVE:
    case CAMERA_WATER_LEFT:
        mode = modes->mode_above;
        sort_key = modes->sort_key_above;
        break;
    }
    int mesh_index = piece->mesh;
    Mesh *mesh = model_file_mesh(stage->model->file, mesh_index);
    // @bug memory: mesh goes untested here, though piece_ocp2_step tests it
    switch (mode) {
    case GLOW_HIDDEN:
        stage->pieces[index].shown = 0;
        break;
    case GLOW_FAR:
        piece->shown = 1;
        mesh->passes = MESH_PASS_FAR;
        for (unsigned int i = 0; i < mesh->part_count; i++) {
            MeshPart *part =
                &model_file_mesh(stage->model->file, mesh_index)->parts[i];
            part->pass = MESH_PASS_FAR;
            part->sort_key = sort_key;
        }
        break;
    case GLOW_MIDDLE:
        piece->shown = 1;
        mesh->passes = MESH_PASS_MIDDLE;
        for (unsigned int i = 0; i < mesh->part_count; i++) {
            MeshPart *part =
                &model_file_mesh(stage->model->file, mesh_index)->parts[i];
            part->pass = MESH_PASS_MIDDLE;
            part->sort_key = sort_key;
        }
        break;
    }
}

void ocp2_jets_step(PieceParticleEntry *entry, Ocp2Request *request,
                    Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    JetSource *source = request->jet;
    JetModes *modes = source->modes;
    if (modes && !world_paused) {
        int mode;
        int sort_key;
        switch (camera_water_state()) {
        case CAMERA_WATER_ENTERED:
        case CAMERA_WATER_STAYED_UNDER:
            mode = modes->mode_under;
            sort_key = modes->sort_key_under;
            break;
        case CAMERA_WATER_STAYED_ABOVE:
        case CAMERA_WATER_LEFT:
            mode = modes->mode_above;
            sort_key = modes->sort_key_above;
            break;
        }
        int mesh_index = piece->mesh;
        Mesh *mesh = model_file_mesh(stage->model->file, mesh_index);
        unsigned char pass;
        // @bug memory: mesh goes untested, though piece_ocp2_step tests it
        switch (mode) {
        case GLOW_HIDDEN:
            piece->shown = 0;
            break;
        case GLOW_FAR:
            piece->shown = 1;
            pass = MESH_PASS_FAR;
            mesh->passes = pass;
            for (unsigned int i = 0; i < mesh->part_count; i++) {
                MeshPart *part =
                    &model_file_mesh(stage->model->file, mesh_index)->parts[i];
                part->pass = pass;
                part->sort_key = sort_key;
            }
            break;
        case GLOW_MIDDLE:
            piece->shown = 1;
            pass = MESH_PASS_MIDDLE;
            mesh->passes = pass;
            for (unsigned int i = 0; i < mesh->part_count; i++) {
                MeshPart *part =
                    &model_file_mesh(stage->model->file, mesh_index)->parts[i];
                part->pass = pass;
                part->sort_key = sort_key;
            }
            break;
        }
    }
    if (!stage->pieces[index].shown) {
        return;
    }
    unsigned int burst =
        source->frames % source->period == 0 ? source->burst : 0;
    source->frames++;
    // the source's point, direction and axes in the world, for new jets
    Vector origin;
    Vector direction;
    __declspec(align(16)) Matrix axes;
    if (burst > 0) {
        Vector across;
        Vector along;
        matrix_push(&map_frames[stage->map_frame].to_world);
        point_transform_inline(&origin.x, &source->point.x, &matrix_current);
        matrix_transform_direction(&matrix_current, &direction.x,
                                   &source->direction.x);
        vector_normalize(&direction, &direction);
        matrix_transform_direction(&matrix_current, &across.x,
                                   &source->across.x);
        matrix_transform_direction(&matrix_current, &along.x, &source->along.x);
        matrix_pop(1);
        matrix_copy_inline(&axes, &matrix_base);
        floats3_copy(&axes.m[0], &across.x);
        floats3_copy(&axes.m[4], &direction.x);
        floats3_copy(&axes.m[8], &along.x);
    }
    Jet *jet = entry->jets;
    PieceParticleDraw *draw = entry->draws;
    unsigned int draw_count = 0;
    for (unsigned int i = 0; i < request->count; i++, jet++) {
        if (jet->age < source->life) {
            vector_add(&jet->position, &jet->position, &jet->velocity);
            jet->velocity.y -= source->fall * PARTICLE_FALL_RATE;
            vector_scale(&jet->velocity, &jet->velocity, source->keep);
            jet->age++;
            jet->turn += jet->spin;
            draw->jet = jet;
            draw->key = 0;
            draw++;
            draw_count++;
        } else if (burst > 0) {
            matrix_push(&axes);
            ocp2_jet_start(source, jet, &origin.x, &direction);
            matrix_pop(1);
            burst--;
            draw->jet = jet;
            draw->key = 0;
            draw++;
            draw_count++;
        }
    }
    entry->draw_count = draw_count;
}

void ocp2_jets_queue(PieceParticleEntry *entry, Ocp2Request *request,
                     Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    ModelNode *node = piece->node;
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
    STATE_COMMAND_PUSH(
        states->draw, command, STATE_CALL_WITH_MATERIAL, STATE_STAGE_MATERIAL,
        (StateWord)STATE_MATERIAL_CALLBACK(ocp2_jets_draw), (StateWord)request);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// draw the jets as a part of the node draws: all but the last here, and the
// last by the part's own draw, with the states set here
void ocp2_jets_draw(Ocp2Request *request, Material *material)
{
    PieceParticleEntry *entry = request->entry;
    JetSource *source = request->jet;
    if (!entry->draw_count) {
        return;
    }
    particle_sprite_states_set(material->stage_count);
    PieceParticleDraw *draw = entry->draws;
    ocp2_jet_states_set(draw->jet, source);
    draw++;
    for (unsigned int i = 1; i < entry->draw_count; i++, draw++) {
        Jet *jet = draw->jet;
        D3DDevice_DrawIndexedVertices(
            D3DPT_TRIANGLESTRIP, material->index_bytes / sizeof(unsigned short),
            MATERIAL_INDICES(material->run->indices, material->index_offset,
                             material->index_bytes));
        ocp2_jet_states_set(jet, source);
    }
}

// throw jet from about origin, along direction. matrix_current must turn the
// source's axes into the world, and move nothing
void ocp2_jet_start(const JetSource *source, Jet *jet, const float *origin,
                    const Vector *direction)
{
    float t = random_fraction();
    rand(); // a number drawn and never used
    float range[2] = {0.0F, 1.0F};
    float spread = ease_power(source->spread_ease, t, range);
    float degrees = t - 0.5F;
    degrees *= TURN_DEGREES / 2;
    int tilt = angle_from_degrees_by_reciprocal(degrees);
    Vector out;
    out.y = sinf(angle_radians(tilt));
    float radians = angle_radians(rand() * (ANGLE_TURN / (RAND_MAX + 1)));
    // @hack redundant: y stored unscaled, which the store below overwrites
    jet->position.y = out.y;
    out.z = sinf(radians);
    out.x = cosf(radians) * spread;
    out.z *= spread;
    // @hack spelling: z is stored before x, rather than x, y and z in turn
    jet->position.z = out.z;
    jet->position.x = out.x;
    jet->position.y = out.y * source->length;
    point_transform_inline(&jet->position.x, &jet->position.x, &matrix_current);
    jet->position.x += origin[0];
    jet->position.y += origin[1];
    jet->position.z += origin[2];
    float speed = (random_fraction() - 0.5F) * source->speed_spread * 2.0F +
                  source->speed;
    vector_scale(&jet->velocity, direction, speed);
    Vector swerve;
    swerve.x = out.x;
    swerve.y = out.y;
    swerve.z = out.z;
    swerve.x = (random_fraction() - 0.5F) * source->swerve_spread[0] * 2.0F +
               source->swerve[0] * swerve.x;
    swerve.y = 0.0F;
    swerve.z = (random_fraction() - 0.5F) * source->swerve_spread[1] * 2.0F +
               source->swerve[1] * swerve.z;
    point_transform_inline(&swerve.x, &swerve.x, &matrix_current);
    vector_add(&jet->velocity, &jet->velocity, &swerve);
    jet->sizes[0] =
        RANDOM_RANGE(source->start_sizes[0], source->start_sizes[1]);
    jet->sizes[1] = RANDOM_RANGE(source->end_sizes[0], source->end_sizes[1]);
    jet->age = 0;
    jet->turn =
        (random_fraction() * 2.0F - 1.0F) * source->turn_spread + source->turn;
    jet->spin =
        (random_fraction() * 2.0F - 1.0F) * source->spin_spread + source->spin;
}

// set the world and the texture factor that draw jet, whose size and alpha go
// by its age. it fades out close to the camera too
void ocp2_jet_states_set(Jet *jet, const JetSource *source)
{
    float sizes[2];
    sizes[0] = jet->sizes[0];
    sizes[1] = jet->sizes[1];
    float age = jet->age;
    jet->size = ease_power(source->size_ease, age / source->life, sizes);
    float alpha;
    if (source->fade_in > jet->age) {
        alpha = age / source->fade_in;
    } else if (source->fade_out > source->life - jet->age) {
        alpha = (float)(source->life - jet->age) / source->fade_out;
    } else {
        alpha = 1.0F;
    }
    if (alpha > source->alpha_high) {
        alpha = source->alpha_high;
    }
    if (source->alpha_low > alpha) {
        alpha = source->alpha_low;
    }
    Vector offset;
    offset.x = camera.position.x - jet->position.x;
    offset.y = camera.position.y - jet->position.y;
    offset.z = camera.position.z - jet->position.z;
    float distance_squared = vector_dot_inline(&offset, &offset);
    float fade = 1.0F;
    if (source->near > distance_squared) {
        fade = 0.0F;
    } else if (source->far > distance_squared) {
        fade = 1.0F -
               (source->far - distance_squared) / (source->far - source->near);
        if (fade > 1.0F) {
            fade = 1.0F;
        } else if (fade < 0.0F) {
            fade = 0.0F;
        }
    }
    jet->alpha = fade * alpha;
    matrix_stack_push();
    matrix_load_at(&camera_matrices.rotation, &jet->position.x);
    matrix_scale(jet->size, jet->size, jet->size);
    matrix_rotate_z_radians(jet->turn);
    transform_set(D3DTS_WORLD, &matrix_current);
    matrix_pop(1);
    unsigned int factor =
        (int)(jet->alpha * 255.0F) << 24 | PARTICLE_FACTOR_WHITE;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, factor);
}

// largest offset from EASE_POWER_IN or EASE_POWER_OUT
#define EASE_POWER_N_MAX 15

float ease_power(int mode, float t, const float *range)
{
    if (mode >= EASE_POWER_IN && mode <= EASE_POWER_IN + EASE_POWER_N_MAX) {
        unsigned int count = mode - EASE_POWER_IN + 1;
        float base = t;
        for (unsigned int i = 0; i < count; i++) {
            t *= base;
        }
    } else if (mode >= EASE_POWER_OUT &&
               mode <= EASE_POWER_OUT + EASE_POWER_N_MAX) {
        unsigned int count = mode - EASE_POWER_OUT + 1;
        t = 1.0F - t;
        float base = t;
        for (unsigned int i = 0; i < count; i++) {
            t *= base;
        }
        t = 1.0F - t;
    }
    return (range[1] - range[0]) * t + range[0];
}

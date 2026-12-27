// the FS01 pieces: starting, stepping and drawing the sprites a piece names

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "d3d8/state.h"
#include "file/pack.h"
#include "math/float_word.h"
#ifdef NGB_ARM64
#include "model_bindings.h"
#endif
#include "game/play.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "scene/scene.h"
#include "stage/piece.h"
#include "stage/piece/fs01.h"
#include "stage/piece/particles.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "system/main.h"

// the rows of fs01_handlers. FS01_WITH_TABLES is added for a request with both
// random tables, whose step only empties the list of draws
#define FS01_START 0
#define FS01_STEP 1
#define FS01_QUEUE 2
#define FS01_WITH_TABLES 3
#define FS01_ROWS 6

#define FS01_DEFAULTS 1

#define FS01_PARTICLE_KINDS 2

enum Fs01Kind {
    FS01_PLAIN,
    FS01_SORTED, // drawn farthest first
    FS01_GUST, // blown by fs01_gust once they are old
    FS01_CULLED, // culled by fs01_draw_culled in a span of scene_clock
    FS01_KINDS
};

// a PIECE_FS01 piece's data
struct Fs01Request {
    float position[4]; // the piece's, which the sprites are drawn about
    int started;
    int random; // set for a random int_index and float_index
    unsigned int count; // the sprites it runs, no more than the entry has
    int index; // the entry in the FS01 file. none is found below 0
    float sphere_radius; // the node is scaled to give its mesh this radius
    int kind; // an Fs01Kind
    // the two kinds of sprite: an offset in the map file's data until started
    // is set. it must not be 0, unchecked
    union {
#ifdef NGB_ARM64
        FileAddress kinds_address;
#else
        int kinds_address;
#endif
        PieceParticleKind *kinds;
    };
    PieceParticleEntry *entry; // each step finds it again
    // the stage model's random tables, or null for one that isn't of
    // RANDOM_TABLE_MASK + 1 numbers. nothing reads their numbers
    int *ints;
    float *floats;
    int int_index;
    int float_index;
};
#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<PieceParticleKind, 1> particle_kind_record =
    {96, {{44, offsetof(PieceParticleKind, colors), 4, 40}}};
extern constexpr ngb::PackedRecord<Fs01Request, 4> fs01_request_record = {
    64,
    {{40, offsetof(Fs01Request, kinds), 96 * FS01_PARTICLE_KINDS},
     {44, offsetof(Fs01Request, entry)},
     {48, offsetof(Fs01Request, ints)},
     {52, offsetof(Fs01Request, floats)}}};
#endif

// a kind's start, step or queue, for piece index of stage
typedef void (*Fs01Handler)(PieceParticleEntry *entry, Fs01Request *request,
                            Stage *stage, int stage_index, int index);

// override the usual push once a sprite passes life_scale / age_scale
// of its lifetime
struct Fs01Gust {
    unsigned int age_scale;
    unsigned int life_scale;
    float chance_scale; // scales the kind's push_chance
    float push_x; // along the world's axes
    float push_z;
};

void fs01_kind_start(PieceParticleEntry *entry, Fs01Request *request,
                     Stage *stage, int stage_index, int index);
void fs01_random_take(Stage *stage, int index, Fs01Request *request);
void fs01_particles_start(PieceParticleEntry *entry, Fs01Request *request,
                          Stage *stage, int stage_index, int index);
void fs01_particles_step(PieceParticleEntry *entry, Fs01Request *request,
                         Stage *stage, int stage_index, int index);
void fs01_particles_step_sorted(PieceParticleEntry *entry,
                                Fs01Request *request);
void fs01_particles_step_gust(PieceParticleEntry *entry, Fs01Request *request,
                              Stage *stage, int stage_index, int index);
void fs01_queue(PieceParticleEntry *entry, Fs01Request *request, Stage *stage,
                int stage_index, int index);
void fs01_draw(Fs01Request *request, Material *material);
void fs01_queue_culled(PieceParticleEntry *entry, Fs01Request *request,
                       Stage *stage, int stage_index, int index);
void fs01_draw_culled(Fs01Request *request, Material *material);
void fs01_cull_mesh_set(Mesh *mesh);

// return the stage model's FS01 file, or null for a model without one
static inline Pack *fs01_file(Stage *stage)
{
    Pack *extras = pack_child(&stage->model->file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    return pack_child(extras, MODEL_EXTRA_FS01);
}

// @hack spelling: D3DDevice_SetTextureStageState written out for states from
// D3DTSS_COLOROP up to D3DTSS_BUMPENVMAT00, not
// texture_stage_state_set_cached_inline
static inline void texture_stage_state_set_cached_flat(int texture_stage,
                                                       int state,
                                                       unsigned int value)
{
    if (value != state_cache.texture_stage_states[texture_stage][state]) {
        state_cache.texture_stage_states[texture_stage][state] = value;
        D3D__DirtyFlags |= D3DDIRTYFROMTEXTURESTATE[state];
        D3D__TextureState[texture_stage][state] = value;
    }
}

Fs01Handler fs01_handlers[FS01_ROWS][FS01_KINDS] = {
    {fs01_particles_start, fs01_particles_start, fs01_particles_start,
     fs01_particles_start},
    {fs01_particles_step, (Fs01Handler)fs01_particles_step_sorted,
     fs01_particles_step_gust, fs01_particles_step},
    {fs01_queue, fs01_queue, fs01_queue, fs01_queue_culled},
    {fs01_particles_start, fs01_particles_start, fs01_particles_start,
     fs01_particles_start},
    // particle_draws_clear takes the entry alone
    {(Fs01Handler)particle_draws_clear, (Fs01Handler)particle_draws_clear,
     (Fs01Handler)particle_draws_clear, (Fs01Handler)particle_draws_clear},
    {fs01_queue, fs01_queue, fs01_queue, fs01_queue_culled},
};

Fs01Gust fs01_gust = {
#include "stage/piece/fs01/fs01_gust.inc"
};

Mesh *fs01_cull_mesh; // the mesh fs01_draw_culled is drawing

PieceParticle fs01_default_particles[FS01_DEFAULTS] = {0};

PieceParticleDraw fs01_default_draws[FS01_DEFAULTS] = {0};

PieceParticleEntry fs01_defaults[FS01_DEFAULTS] = {0};

// the FS01 file's magic, as Pack.magic_words
#define FS01_MAGIC 0x31305346
#define FS01_VERSION 0x31303030

// return null for a missing entry or too few sprites. the file index has no
// upper bound check
PieceParticleEntry *fs01_entry_find(Fs01Request *request, Stage *stage)
{
    int index = request->index;
    if (index >= 0) {
        Pack *file = fs01_file(stage);
        if (!file) {
            return 0;
        }
        if (file->magic_words[0] != FS01_MAGIC) {
            return 0;
        }
        if (file->magic_words[1] != FS01_VERSION) {
            return 0;
        }
#ifdef NGB_ARM64
        PieceParticleEntry *entry = ngb::particle_entry(
            stage->model->file, MODEL_EXTRA_FS01, index, sizeof(PieceParticle));
#else
        PieceParticleEntry *entry =
            (PieceParticleEntry *)pack_child_at(file, index);
#endif
        if (!entry) {
            return 0;
        }
#ifndef NGB_ARM64
        if (!entry->relocated) {
            entry->particles_address += (int)entry;
            entry->draws_address += (int)entry;
            entry->relocated = 1;
        }
#endif
        return request->count <= entry->count ? entry : 0;
    } else {
        // default entry 0 cannot be selected by a negative index
        if (ABS(index) >= sizeof(fs01_defaults) / sizeof(fs01_defaults[0])) {
            return 0;
        }
        PieceParticleEntry *entry = &fs01_defaults[ABS(index)];
        if (!entry->relocated) {
            entry->particles = &fs01_default_particles[ABS(index)];
            entry->draws = &fs01_default_draws[ABS(index)];
            entry->count = 1;
            entry->relocated = 1;
        }
        return request->count <= entry->count ? entry : 0;
    }
}

void piece_fs01_start(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(stage->pieces, stage_index, index);
#ifdef NGB_ARM64
    piece->fs01 =
        ngb::bind_record<fs01_request_record>((Pack *)map_file, piece->data);
#endif
    Fs01Request *request = piece->fs01;
    piece->kind = PIECE_FS01;
    if (!request->started) {
        if (request->kinds_address) {
#ifdef NGB_ARM64
            request->kinds_address += map_file_base();
            request->kinds = ngb::bind_record<particle_kind_record>(
                (Pack *)map_file, request->kinds, FS01_PARTICLE_KINDS);
#else
            request->kinds_address +=
                *(int *)((char *)map_file + map_file->offsets);
#endif
        }
        request->started = 1;
    }
#ifdef NGB_ARM64
    Mesh *mesh = model_file_mesh(stage->model->file, piece->mesh);
#else
    Mesh *mesh = (Mesh *)pack_child_at(
        pack_child_at(&stage->model->file->pack, MODEL_SECTION_MESHES),
        piece->mesh);
#endif
    // @hack redundant: __assume(mesh != 0) before mesh->parts[0], not the
    // access alone
    __assume(mesh != 0);
    // @bug memory: mesh goes untested here, though piece_fs01_step tests it
    mesh->parts[0].material->stencil_enable = FALSE;
    PieceParticleEntry *entry = fs01_entry_find(request, stage);
    if (!entry) {
        return;
    }
    request->entry = entry;
    request->position[0] = piece->position.x;
    request->position[1] = piece->position.y;
    request->position[2] = piece->position.z;
    request->position[3] = 1.0F;
    fs01_random_take(stage, index, request);
    fs01_kind_start(entry, request, stage, stage_index, index);
    piece_fs01_step(stage, stage_index, index);
}

void fs01_kind_start(PieceParticleEntry *entry, Fs01Request *request,
                     Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    if (request->random) {
        request->int_index = rand() & RANDOM_TABLE_MASK;
        request->float_index = rand() & RANDOM_TABLE_MASK;
    }
    if (request->ints && request->floats) {
        fs01_handlers[FS01_WITH_TABLES + FS01_START][request->kind](
            entry, request, stage, stage_index, index);
    } else {
        fs01_handlers[FS01_START][request->kind](entry, request, stage,
                                                 stage_index, index);
    }
}

void piece_fs01_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    Fs01Request *request = piece->fs01;
    fs01_random_take(stage, index, request);
    Mesh *mesh = model_file_mesh(stage->model->file, piece->mesh);
    ModelNode *node = piece->node;
    if (!node->matrix) {
        return;
    }
    if (mesh) {
        node->scale = request->sphere_radius / mesh->sphere.w;
    }
    PieceParticleEntry *entry = fs01_entry_find(request, stage);
    if (!entry) {
        return;
    }
    request->entry = entry;
    request->position[0] = piece->position.x;
    request->position[1] = piece->position.y;
    request->position[2] = piece->position.z;
    request->position[3] = 1.0F;
    Vector sphere;
    // @hack redundant: sphere_visible given &depth, which nothing reads, not a
    // null pointer
    float depth;
    // @bug memory: mesh goes untested here, though the scale above tests it
    vector_scale_all(&sphere, &mesh->sphere, node->scale);
    if (!sphere_visible(node->matrix, &sphere, &depth)) {
        return;
    }
    if (request->ints && request->floats) {
        if (!world_paused && system_state.frame_count != entry->frame) {
            fs01_handlers[FS01_WITH_TABLES + FS01_STEP][request->kind](
                entry, request, stage, stage_index, index);
            entry->frame = system_state.frame_count;
        }
        fs01_handlers[FS01_WITH_TABLES + FS01_QUEUE][request->kind](
            entry, request, stage, stage_index, index);
    } else {
        if (!world_paused && system_state.frame_count != entry->frame) {
            fs01_handlers[FS01_STEP][request->kind](entry, request, stage,
                                                    stage_index, index);
            entry->frame = system_state.frame_count;
        }
        fs01_handlers[FS01_QUEUE][request->kind](entry, request, stage,
                                                 stage_index, index);
    }
}

// take the stage model's random tables for request. a model without any leaves
// request's as they were
void fs01_random_take(Stage *stage, int index, Fs01Request *request)
{
    if (!stage->pieces[index].used) {
        return;
    }
    RandomTables tables;
    if (model_file_random_tables(&tables, stage->model->file)) {
        request->ints = tables.ints_mask == RANDOM_TABLE_MASK ? tables.ints : 0;
        request->floats =
            tables.floats_mask == RANDOM_TABLE_MASK ? tables.floats : 0;
    }
}

// ready the two kinds of sprite. no request with an index below 0 gets here,
// since it finds no entry
void fs01_particles_start(PieceParticleEntry *entry, Fs01Request *request,
                          Stage *stage, int stage_index, int index)
{
    PieceParticleKind *kind = request->kinds;
    for (int i = 0; i < FS01_PARTICLE_KINDS; i++, kind++) {
        if (!kind->relocated) {
            if (kind->colors_address) {
                kind->colors_address += map_file_base();
            }
            kind->relocated = 1;
        }
    }
    if (request->index < 0) {
        PieceParticleKind *first = request->kinds;
        PieceParticle *particle = entry->particles;
        for (unsigned int i = 0; i < request->count; i++, particle++) {
            particle->kind = 0;
            particle->age = first->life;
        }
    }
}

// spawn a random sprite of kind_index. the kind's position and velocity are
// along the map's axes, and the particle's along the world's. both positions
// are measured from the request's
void fs01_particle_start(PieceParticle *particle, Fs01Request *request,
                         int kind_index)
{
    PieceParticleKind *kind = &request->kinds[kind_index];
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
    particle->kind = kind_index;
    particle->age = 0;
}

// update the live sprites and queue their draws. restart each expired sprite
// as the first kind with room left in this step's quota
void fs01_particles_step(PieceParticleEntry *entry, Fs01Request *request,
                         Stage *stage, int stage_index, int index)
{
    PieceParticleKind *kinds = request->kinds;
    unsigned int starts[FS01_PARTICLE_KINDS];
    Vector pushes[FS01_PARTICLE_KINDS];
    PieceParticleKind *kind = kinds;
    for (unsigned int i = 0; i < FS01_PARTICLE_KINDS; i++, kind++) {
        starts[i] = FLOAT_WORD(random_fraction() * kind->start_range +
                               kind->start_base);
        pushes[i].x = kind->push_x;
        pushes[i].y = 0.0F;
        pushes[i].z = kind->push_z;
        pushes[i].w = 0.0F;
        floats4_transform(&pushes[i].x, &pushes[i].x,
                          &map_frames[map_frame_current].to_world);
    }
    PieceParticle *particle = entry->particles;
    PieceParticleDraw *draw = entry->draws;
    unsigned int draw_count = 0;
    for (unsigned int i = 0; i < request->count; i++, particle++) {
        kind = &kinds[particle->kind];
        if (particle->age < kind->life) {
            vector_add(&particle->position, &particle->position,
                       &particle->velocity);
            particle->angle += particle->age * particle->spin / kind->life;
            particle->scale += particle->growth;
            particle->velocity.y *= 1.0F - kind->drag;
            particle->velocity.y += kind->lift;
            if (random_fraction() < kind->push_chance) {
                particle->velocity.x += pushes[particle->kind].x;
                particle->velocity.z += pushes[particle->kind].z;
            }
            particle->age++;
            draw->particle = particle;
            draw->key = 0;
            draw++;
            draw_count++;
        } else {
            for (unsigned int j = 0; j < FS01_PARTICLE_KINDS; j++) {
                if (starts[j] > 0) {
                    fs01_particle_start(particle, request, j);
                    starts[j]--;
                    break;
                }
            }
        }
    }
    entry->draw_count = draw_count;
}

int particle_draws_compare(const void *a, const void *b)
{
    return ((const PieceParticleDraw *)b)->key -
           ((const PieceParticleDraw *)a)->key;
}

// fs01_particles_step, with the draws sorted farthest first
void fs01_particles_step_sorted(PieceParticleEntry *entry, Fs01Request *request)
{
    // @hack redundant: request stored in both fields of copy, the pair copied
    // to requests and one pointer assigned to itself, not request used directly
    struct Requests {
        Fs01Request *for_offset;
        Fs01Request *for_start;
    };
    Requests copy = {request, request};
    Requests requests = copy;
    PieceParticleKind *kinds = requests.for_start->kinds;
    if (requests.for_start == request) {
        requests.for_start = request;
    }
    unsigned int starts[FS01_PARTICLE_KINDS];
    Vector pushes[FS01_PARTICLE_KINDS];
    Vector offset;
    PieceParticleKind *kind = kinds;
    for (unsigned int k = 0; k < FS01_PARTICLE_KINDS; k++, kind++) {
        starts[k] = FLOAT_WORD(random_fraction() * kind->start_range +
                               kind->start_base);
        const Matrix *matrix = &map_frames[map_frame_current].to_world;
        pushes[k].x = kind->push_x;
        pushes[k].y = 0.0F;
        pushes[k].z = kind->push_z;
        pushes[k].w = 0.0F;
        // @hack redundant: a second pointer, used, set again under a test that
        // can't fail, not matrix alone
        const Matrix *used = matrix;
        if (kind) {
            used = matrix;
        }
        floats4_transform(&pushes[k].x, &pushes[k].x, used);
    }
    // @hack redundant: the draws and request pointers copied into a Loop and
    // the pair copied again, not entry->draws and request used directly
    struct Loop {
        PieceParticleDraw *draws;
        Fs01Request *request;
    };
    Loop copied = {entry->draws, requests.for_start};
    Loop loop = copied;
    PieceParticleDraw *draw = loop.draws;
    PieceParticle *particle = entry->particles;
    unsigned int draw_count = 0;
    unsigned int i = 0;
    if (i < loop.request->count) {
        do {
            PieceParticleKind *particle_kind = &kinds[particle->kind];
            unsigned int age = particle->age;
            if (age < particle_kind->life) {
                vector_add(&particle->position, &particle->position,
                           &particle->velocity);
                particle->angle += age * particle->spin / particle_kind->life;
                particle->scale += particle->growth;
                particle->velocity.y *= 1.0F - particle_kind->drag;
                particle->velocity.y += particle_kind->lift;
                if (particle_kind->push_chance > random_fraction()) {
                    particle->velocity.x += pushes[particle->kind].x;
                    particle->velocity.z += pushes[particle->kind].z;
                }
                particle->age++;
                draw->particle = particle;
                // @hack spelling: offset summed, then moved by the camera's
                // position, not one expression for each axis
                offset.w = 0.0F;
                offset.x =
                    requests.for_offset->position[0] + particle->position.x;
                offset.y =
                    requests.for_offset->position[1] + particle->position.y;
                offset.z =
                    requests.for_offset->position[2] + particle->position.z;
                offset.x -= camera.position.x;
                offset.y -= camera.position.y;
                offset.z -= camera.position.z;
                draw->distance = vector_dot_inline(&offset, &offset);
                draw++;
                draw_count++;
            } else {
                for (unsigned int j = 0; j < FS01_PARTICLE_KINDS; j++) {
                    if (starts[j] > 0) {
                        fs01_particle_start(particle, requests.for_start, j);
                        starts[j]--;
                        break;
                    }
                }
            }
            ++i;
            ++particle;
        } while (i < request->count);
    }
    entry->draw_count = draw_count;
    qsort(entry->draws, draw_count, sizeof(PieceParticleDraw),
          particle_draws_compare);
}

// fs01_particles_step, with fs01_gust's push for old sprites
void fs01_particles_step_gust(PieceParticleEntry *entry, Fs01Request *request,
                              Stage *stage, int stage_index, int index)
{
    PieceParticleKind *kinds = request->kinds;
    unsigned int starts[FS01_PARTICLE_KINDS];
    Vector pushes[FS01_PARTICLE_KINDS];
    PieceParticleKind *kind = kinds;
    for (unsigned int i = 0; i < FS01_PARTICLE_KINDS; i++, kind++) {
        starts[i] = FLOAT_WORD(random_fraction() * kind->start_range +
                               kind->start_base);
        pushes[i].x = kind->push_x;
        pushes[i].y = 0.0F;
        pushes[i].z = kind->push_z;
        pushes[i].w = 0.0F;
        floats4_transform(&pushes[i].x, &pushes[i].x,
                          &map_frames[map_frame_current].to_world);
    }
    PieceParticle *particle = entry->particles;
    PieceParticleDraw *draw = entry->draws;
    unsigned int draw_count = 0;
    for (unsigned int i = 0; i < request->count; i++, particle++) {
        kind = &kinds[particle->kind];
        unsigned int age = particle->age;
        if (age < kind->life) {
            vector_add(&particle->position, &particle->position,
                       &particle->velocity);
            particle->angle += age * particle->spin / kind->life;
            particle->scale += particle->growth;
            particle->velocity.y *= 1.0F - kind->drag;
            particle->velocity.y += kind->lift;
            if (age * fs01_gust.age_scale < kind->life * fs01_gust.life_scale) {
                if (kind->push_chance > rand() / (RAND_MAX + 1.0F)) {
                    particle->velocity.x += pushes[particle->kind].x;
                    particle->velocity.z += pushes[particle->kind].z;
                }
            } else if (random_fraction() <
                       kind->push_chance * fs01_gust.chance_scale) {
                particle->velocity.x += fs01_gust.push_x;
                particle->velocity.z += fs01_gust.push_z;
            }
            particle->age++;
            draw->particle = particle;
            draw->key = 0;
            draw++;
            draw_count++;
        } else {
            for (unsigned int j = 0; j < FS01_PARTICLE_KINDS; j++) {
                if (starts[j] > 0) {
                    fs01_particle_start(particle, request, j);
                    starts[j]--;
                    break;
                }
            }
        }
    }
    entry->draw_count = draw_count;
}

void fs01_queue(PieceParticleEntry *entry, Fs01Request *request, Stage *stage,
                int stage_index, int index)
{
    PassStates **list = &stage->pieces[index].node->states;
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
        (StateWord)STATE_MATERIAL_CALLBACK(fs01_draw), (StateWord)request);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// draw the sprites as a part of the node draws: all but the last here, and the
// last by the part's own draw, with the states set here
void fs01_draw(Fs01Request *request, Material *material)
{
    PieceParticleEntry *entry = request->entry;
    PieceParticleKind *kinds = request->kinds;
    particle_sprite_states_set(material->stage_count);
    if (entry->draw_count == 0) {
        return;
    }
    PieceParticleDraw *draw = entry->draws;
    PieceParticle *particle = draw->particle;
    PieceParticleKind *kind = &kinds[particle->kind];
    // two, since world_set_cached skips a matrix at the last one's address
    __declspec(align(16)) Matrix matrices[2];
    const Matrix *rotation = &camera_matrices.rotation;
    const float *origin = request->position;
    // @hack redundant: an array of 45 null pointers that nothing reads, rather
    // than no array
    void *unread[45] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    int which = 0;
    Matrix *matrix = &matrices[which];
    which ^= 1;
    matrix_copy(matrix, rotation);
    matrix->m[12] = particle->position.x + origin[0];
    matrix->m[13] = particle->position.y + origin[1];
    matrix->m[14] = particle->position.z + origin[2];
    matrix_rotate_z_radians_in(matrix, particle->angle);
    matrix_scale_xy_in(matrix, particle->scale, particle->scale);
    // @bug memory: state_cache retains a stack address. after an odd count of
    // at least three sprites, the next part can draw its first sprite at the
    // previous part's last position
    world_set_cached(matrix);
    unsigned int alpha = particle_alpha(particle, kind);
    unsigned int color = alpha << 24 | particle->color;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    draw++;
    for (unsigned int i = 1; i < entry->draw_count; i++, draw++) {
        particle = draw->particle;
        kind = &kinds[particle->kind];
        unsigned int index_count =
            material->index_bytes / sizeof(unsigned short);
        const unsigned short *indices =
            MATERIAL_INDICES(material->run->indices, material->index_offset,
                             material->index_bytes);
        D3DDevice_DrawIndexedVertices(D3DPT_TRIANGLESTRIP, index_count,
                                      indices);
        matrix = &matrices[which];
        which ^= 1;
        matrix_copy(matrix, rotation);
        matrix->m[12] = particle->position.x + origin[0];
        matrix->m[13] = particle->position.y + origin[1];
        matrix->m[14] = particle->position.z + origin[2];
        matrix_rotate_z_radians_in(matrix, particle->angle);
        matrix_scale_xy_in(matrix, particle->scale, particle->scale);
        world_set_cached(matrix);
        unsigned int alpha = particle_alpha(particle, kind);
        unsigned int rgb = particle->color;
        color = alpha << 24 | rgb;
        render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    }
}

// sphere_visible with no depth, and a negative radius tested as any other
int sphere_visible_any_radius(const Matrix *matrix, const Vector *sphere)
{
    __declspec(align(16)) Matrix placed;
    Vector view;
    matrix_product(&placed, matrix, &camera_matrices.view);
    point_transform_inline(&view.x, &sphere->x, &placed);
    if (view.z + sphere->w < camera.view_near) {
        return 0;
    }
    if (view.z - sphere->w > camera.view_far) {
        return 0;
    }
    float half_angle = camera.view_angle * 0.5F;
    float ahead = sin(half_angle) * sphere->w;
    float half_width = cos(half_angle) * sphere->w;
    if (ahead + view.z < 0.0F) {
        float radius_squared = sphere->w * sphere->w;
        if (view.x * view.x + view.z * view.z > radius_squared) {
            return 0;
        }
        if (view.y * view.y + view.z * view.z > radius_squared) {
            return 0;
        }
        return 1;
    }
    view.z += ahead;
    Vector low;
    Vector high;
    vector_copy(&low, &view);
    vector_copy(&high, &view);
    low.x -= half_width;
    low.y -= half_width;
    high.x += half_width;
    high.y += half_width;
    point_transform(&low.x, &low.x, &camera_matrices.projection);
    point_transform(&high.x, &high.x, &camera_matrices.projection);
    // low and high lie at one depth, and so have one w
    float inverse = 1.0F / low.w;
    low.x *= inverse;
    low.y *= inverse;
    high.x *= inverse;
    high.y *= inverse;
    if (high.x < -1.0F || low.x > 1.0F || high.y < -1.0F || low.y > 1.0F) {
        return 0;
    }
    return 1;
}

void fs01_queue_culled(PieceParticleEntry *entry, Fs01Request *request,
                       Stage *stage, int stage_index, int index)
{
    ModelNode *node = stage->pieces[index].node;
    Mesh *mesh = model_file_mesh(stage->model->file, stage->pieces[index].mesh);
    if (steps_left().count) {
        return;
    }
    PassStates *states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    // @bug memory: two commands, where the pool is tested for one. with one
    // left, the second is written past its end, over the frame's first
    // PassStates
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(states->before, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(fs01_cull_mesh_set),
                       (StateWord)mesh);
    command++;
    STATE_COMMAND_PUSH(states->draw, command, STATE_CALL_WITH_MATERIAL,
                       STATE_STAGE_MATERIAL,
                       (StateWord)STATE_MATERIAL_CALLBACK(fs01_draw_culled),
                       (StateWord)request);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
}

// the span of scene_clock in which sprites are culled
#define FS01_CULL_FIRST 0xf0
#define FS01_CULL_END 0x226
// scales the mesh's sphere, which a sprite is culled by
#define FS01_CULL_RADIUS_SCALE 6.8F

// fs01_draw, without the sprites out of view in the span above. the last is
// drawn by the part itself, in view or not
void fs01_draw_culled(Fs01Request *request, Material *material)
{
    PieceParticleEntry *entry = request->entry;
    PieceParticleKind *kinds = request->kinds;
    unsigned int texture_stage = material->stage_count;
    texture_stage_state_set_cached_flat(texture_stage, D3DTSS_COLORARG1,
                                        D3DTA_TFACTOR);
    texture_stage_state_set_cached_flat(texture_stage, D3DTSS_COLORARG2,
                                        D3DTA_CURRENT);
    texture_stage_state_set_cached_flat(texture_stage, D3DTSS_COLOROP,
                                        D3DTOP_MODULATE);
    texture_stage_state_set_cached_flat(texture_stage, D3DTSS_ALPHAARG1,
                                        D3DTA_TFACTOR);
    texture_stage_state_set_cached_flat(texture_stage, D3DTSS_ALPHAARG2,
                                        D3DTA_CURRENT);
    texture_stage_state_set_cached_flat(texture_stage, D3DTSS_ALPHAOP,
                                        D3DTOP_MODULATE);
    texture_stage++;
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    if (texture_stage < D3DTSS_MAXSTAGES) {
        texture_set_cached(texture_stage, 0);
        texture_stage_state_set_cached_flat(texture_stage, D3DTSS_COLOROP,
                                            D3DTOP_DISABLE);
        texture_stage_state_set_cached_flat(texture_stage, D3DTSS_ALPHAOP,
                                            D3DTOP_DISABLE);
    }
    if (entry->draw_count == 0) {
        return;
    }
    PieceParticleDraw *draw = entry->draws;
    PieceParticle *particle = draw->particle;
    PieceParticleKind *kind = &kinds[particle->kind];
    __declspec(align(16)) Matrix matrices[2];
    // @hack redundant: an array of 146 null pointers that nothing reads, rather
    // than no array
    void *unread[146] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    int which = 0;
    Matrix *matrix = &matrices[which];
    which ^= 1;
    matrix_copy(matrix, &camera_matrices.rotation);
    matrix->m[12] = particle->position.x + request->position[0];
    matrix->m[13] = particle->position.y + request->position[1];
    matrix->m[14] = particle->position.z + request->position[2];
    matrix_rotate_z_radians_in(matrix, particle->angle);
    matrix_scale_xy_in(matrix, particle->scale, particle->scale);
    // @bug memory: the next part's first sprite may be drawn at the last one's
    // place, as in fs01_draw
    world_set_cached(matrix);
    unsigned int color = particle_alpha(particle, kind) << 24 | particle->color;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    draw++;
    for (unsigned int i = 1; i < entry->draw_count; i++, draw++) {
        bool seen = true;
        if (scene_clock >= FS01_CULL_FIRST && scene_clock < FS01_CULL_END) {
            Vector sphere;
            vector_copy(&sphere, &fs01_cull_mesh->sphere);
            sphere.w *= FS01_CULL_RADIUS_SCALE;
            if (!sphere_visible_any_radius(matrix, &sphere)) {
                seen = false;
            }
        }
        particle = draw->particle;
        kind = &kinds[particle->kind];
        if (seen) {
            D3DDevice_DrawIndexedVertices(
                D3DPT_TRIANGLESTRIP,
                material->index_bytes / sizeof(unsigned short),
                MATERIAL_INDICES(material->run->indices, material->index_offset,
                                 material->index_bytes));
        }
        matrix = &matrices[which];
        which ^= 1;
        matrix_copy(matrix, &camera_matrices.rotation);
        matrix->m[12] = particle->position.x + request->position[0];
        matrix->m[13] = particle->position.y + request->position[1];
        matrix->m[14] = particle->position.z + request->position[2];
        matrix_rotate_z_radians_in(matrix, particle->angle);
        matrix_scale_xy_in(matrix, particle->scale, particle->scale);
        world_set_cached(matrix);
        color = particle_alpha(particle, kind) << 24 | particle->color;
        render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
    }
}

void fs01_cull_mesh_set(Mesh *mesh)
{
    fs01_cull_mesh = mesh;
}

// the OCP2 pieces: finding the entry a piece names and running it by kind

#include <stdlib.h>
#include "file/pack.h"
#ifdef NGB_ARM64
#include "model_bindings.h"
#endif
#include "game/play.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/mesh_queue.h"
#include "stage/piece.h"
#include "stage/piece/ocp2.h"
#include "stage/piece/particles.h"
#include "stage/piece/shown.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "system/main.h"

// ocp2_handlers' rows. a request with ints and floats adds OCP2_WITH_TABLES
#define OCP2_START 0
#define OCP2_STEP 1
#define OCP2_QUEUE 2
#define OCP2_WITH_TABLES 3
#define OCP2_ROWS 6

// give default entry index the kind's particle and draw
typedef void (*Ocp2DefaultFill)(PieceParticleEntry *entry, int index);
// a kind's start, step or queue, for piece index of stage
typedef void (*Ocp2Handler)(PieceParticleEntry *entry, Ocp2Request *request,
                            Stage *stage, int stage_index, int index);

void ocp2_kind_start(PieceParticleEntry *entry, Ocp2Request *request,
                     Stage *stage, int stage_index, int index);
void ocp2_random_take(Stage *stage, int index, Ocp2Request *request);

// return the stage model's OCP2 file, or null for a model without one
static inline Pack *ocp2_file(Stage *stage)
{
    Pack *extras = pack_child(&stage->model->file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    return pack_child(extras, MODEL_EXTRA_OCP2);
}

Ocp2DefaultFill ocp2_default_fills[OCP2_KINDS] = {
    ocp2_default_sprites_fill,
    ocp2_default_jets_fill,
    ocp2_default_flecks_fill,
    ocp2_default_flecks_fill,
};

Ocp2Handler ocp2_handlers[OCP2_ROWS][OCP2_KINDS] = {
    {ocp2_sprites_start, ocp2_jets_start, ocp2_flecks_start, ocp2_swirls_start},
    {ocp2_sprites_step, ocp2_jets_step, ocp2_flecks_step, ocp2_swirls_step},
    {ocp2_sprites_queue, ocp2_jets_queue, ocp2_flecks_queue, ocp2_swirls_queue},
    {ocp2_sprites_start, ocp2_jets_start, ocp2_flecks_start, ocp2_swirls_start},
    // particle_draws_clear takes the entry alone
    {(Ocp2Handler)particle_draws_clear, ocp2_jets_step, ocp2_flecks_step,
     ocp2_swirls_step},
    {ocp2_sprites_queue, ocp2_jets_queue, ocp2_flecks_queue, ocp2_swirls_queue},
};

PieceParticleEntry ocp2_defaults[OCP2_DEFAULTS] = {0};

// the OCP2 file's magic, as Pack.magic_words
#define OCP2_MAGIC 0x3250434f
#define OCP2_VERSION 0x31303030

// return null for a missing entry or too few particles. the file index has no
// upper bound check
PieceParticleEntry *ocp2_entry_find(Ocp2Request *request, Stage *stage)
{
    int index = request->index;
    if (index >= 0) {
        Pack *file = ocp2_file(stage);
        if (!file) {
            return 0;
        }
        if (file->magic_words[0] != OCP2_MAGIC) {
            return 0;
        }
        if (file->magic_words[1] != OCP2_VERSION) {
            return 0;
        }
#ifdef NGB_ARM64
        PieceParticleEntry *entry = ngb::particle_entry(
            stage->model->file, MODEL_EXTRA_OCP2, index,
            (request->kind == OCP2_FLECKS || request->kind == OCP2_SWIRLS)
                ? sizeof(Fleck)
                : sizeof(Jet));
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
        // no negative index selects the sole default entry at index 0
        if (ABS(index) >= sizeof(ocp2_defaults) / sizeof(ocp2_defaults[0])) {
            return 0;
        }
        PieceParticleEntry *entry = &ocp2_defaults[ABS(index)];
        if (!entry->relocated) {
            ocp2_default_fills[request->kind](entry, ABS(index));
            entry->relocated = 1;
        }
        return request->count <= entry->count ? entry : 0;
    }
}

void piece_ocp2_start(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(stage->pieces, stage_index, index);
#ifdef NGB_ARM64
    piece->ocp2 = ngb::bind_ocp2((Pack *)map_file, piece->data);
#endif
    Ocp2Request *request = piece->ocp2;
    piece->kind = PIECE_OCP2;
    if (!request->relocated) {
        if (request->source_address) {
            request->source_address += map_file_base();
        }
        if (request->boxes) {
            request->boxes =
                (CameraBoxes *)((char *)request->boxes + map_file_base());
            if (!request->boxes->relocated) {
                request->boxes->boxes =
                    (CameraBox *)((char *)request->boxes->boxes +
                                  map_file_base());
                request->boxes->relocated = 1;
            }
        }
        request->relocated = 1;
    }
    if (request->boxes) {
        request->boxes->frame = 0;
        switch (request->boxes->kind) {
        case CAMERA_BOXES_INSIDE:
            request->boxes->shows = 1;
            piece->shown = 1;
            break;
        case CAMERA_BOXES_OUTSIDE:
            request->boxes->shows = 0;
            piece->shown = 0;
            break;
        default:
            request->boxes->shows = 1;
            piece->shown = 1;
            break;
        }
    }
    PieceParticleEntry *entry = ocp2_entry_find(request, stage);
    if (!entry) {
        return;
    }
    request->entry = entry;
    request->position.x = piece->position.x;
    request->position.y = piece->position.y;
    request->position.z = piece->position.z;
    request->position.w = 1.0F;
    ocp2_random_take(stage, index, request);
    ocp2_kind_start(entry, request, stage, stage_index, index);
    piece_ocp2_step(stage, stage_index, index);
}

void ocp2_kind_start(PieceParticleEntry *entry, Ocp2Request *request,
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
        ocp2_handlers[OCP2_WITH_TABLES + OCP2_START][request->kind](
            entry, request, stage, stage_index, index);
    } else {
        ocp2_handlers[OCP2_START][request->kind](entry, request, stage,
                                                 stage_index, index);
    }
}

void piece_ocp2_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    Ocp2Request *request = piece->ocp2;
    ocp2_random_take(stage, index, request);
    Mesh *mesh = model_file_mesh(stage->model->file, piece->mesh);
    ModelNode *node = piece->node;
    if (!node->matrix) {
        return;
    }
    if (request->boxes) {
        // piece_boxes_step reads the boxes from the piece's data
        piece->data = request->boxes;
        piece_boxes_step(stage->pieces, stage_index, index);
        piece->data = request;
        if (!request->boxes->shows) {
            return;
        }
    }
    if (mesh) {
        node->scale = request->sphere_radius / mesh->sphere.w;
    }
    PieceParticleEntry *entry = ocp2_entry_find(request, stage);
    if (!entry) {
        return;
    }
    request->entry = entry;
    request->position.x = piece->position.x;
    request->position.y = piece->position.y;
    request->position.z = piece->position.z;
    request->position.w = 1.0F;
    Vector sphere;
    // @hack redundant: nothing reads depth, yet sphere_visible gets its address
    // rather than a null pointer
    float depth;
    // @bug memory: mesh goes untested here, though the scale above tests it
    vector_scale_all(&sphere, &mesh->sphere, node->scale);
    if (!sphere_visible(node->matrix, &sphere, &depth)) {
        return;
    }
    if (request->ints && request->floats) {
        if (!world_paused && system_state.frame_count != entry->frame) {
            ocp2_handlers[OCP2_WITH_TABLES + OCP2_STEP][request->kind](
                entry, request, stage, stage_index, index);
            entry->frame = system_state.frame_count;
        }
        ocp2_handlers[OCP2_WITH_TABLES + OCP2_QUEUE][request->kind](
            entry, request, stage, stage_index, index);
    } else {
        if (!world_paused && system_state.frame_count != entry->frame) {
            ocp2_handlers[OCP2_STEP][request->kind](entry, request, stage,
                                                    stage_index, index);
            entry->frame = system_state.frame_count;
        }
        ocp2_handlers[OCP2_QUEUE][request->kind](entry, request, stage,
                                                 stage_index, index);
    }
}

// take the stage model's random tables for request. a model without any leaves
// request's as they were
void ocp2_random_take(Stage *stage, int index, Ocp2Request *request)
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

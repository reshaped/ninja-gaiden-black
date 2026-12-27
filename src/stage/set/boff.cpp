// STG_BOFF_01 to _03, STG_RM_BOF02 and STG_BOFF_05 (stage/set/boff.h)

#include <math.h>
#include <stddef.h>
#include "camera/view.h"
#include "effect/water.h"
#include "file/loaded.h"
#include "game/frame.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/room.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/stage_mesh.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/reflector.h"
#include "render/stencil.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/dock.h"
#include "stage/ids.h"
#include "stage/piece.h"
#include "stage/set/boff.h"
#include "stage/set/tower.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/boff/values.inc"

#define BOFF_SOUND (SOUND_BANK_MAP | MAP_BOFF_01 << 8 | 9)

#define BOFF_EMITTERS 3
#define EMITTERS_OFF_KEY 0
#define FIRST_EMITTER_ONLY_KEY 1

// the shadow of a CHAR_S_MUR and an ITEM_SM_SW
struct TwoUnitProjector {
    ShadowProjector projector;
    char character; // each is an index in units, or -1 for none
    char item;
};

// a mesh that receives shadows while the player is in its rooms
struct RoomMesh {
    unsigned short mesh;
    unsigned char unk_2; // the start sets it to 1. nothing reads it
    unsigned char marked; // set while it receives them
    unsigned char *rooms; // as Unit.room numbers them, or null for none
    int room_count;
};

#define ROOM_MESHES 7

// a node that faces the camera, drawn while scale and alpha are above 0
struct StretchedFacingNode {
    Vector position; // in the world
    Vector turn; // off facing the camera, in radians
    float scale;
    float alpha;
    float toward_camera; // how far from position it is drawn
    float stretch; // what its scale along y is multiplied by
    ModelNode *node;
    char pad_34[0xc];
};

#define RM_BOFF_02_NODES 12

void boff_emitters_start(void);
void boff_emitters_bind(Stage *stage);
void boff_emitters_step(Stage *stage);
void boff_emitters_release(void);
void boff_water_start(Stage *stage, StageMessage *message);
void boff_water_end(Stage *stage);
void boff_01_meshes_mark(Stage *stage);
void boff_02_room_meshes_reset(Stage *stage);
void boff_02_room_meshes_step(Stage *stage);
void boff_03_meshes_mark(Stage *stage);
int boff_05_shadow_want(TwoUnitProjector *shadow);
int boff_05_shadow_list(TwoUnitProjector *shadow);
int boff_05_shadow_draw(TwoUnitProjector *shadow);
void boff_05_shadow_end(TwoUnitProjector *shadow);

// sound position in the stage's MapFrame
Vector boff_sound_point = {
#include "stage/set/boff/boff_sound_point.inc"
};

EmitterBlock boff_emitters[BOFF_EMITTERS] = {
#include "stage/set/boff/boff_emitters.inc"
};

ReflectorDesc boff_reflector = {
#include "stage/set/boff/boff_reflector.inc"
};

WaterSurfaceDesc boff_water_first = {
#include "stage/set/boff/boff_water_first.inc"
};

TurnedBox boff_water_second_boxes = {
#include "stage/set/boff/boff_water_second_boxes.inc"
};

WaterSurfaceDesc boff_water_second = {
#include "stage/set/boff/boff_water_second.inc"
};

#define MARKED_MESHES 5

unsigned short boff_01_marked_meshes[MARKED_MESHES] = {
#include "stage/set/boff/boff_01_marked_meshes.inc"
};

unsigned char boff_02_mesh_0_rooms[6] = {
#include "stage/set/boff/boff_02_mesh_0_rooms.inc"
};

unsigned char boff_02_mesh_1_rooms[11] = {
#include "stage/set/boff/boff_02_mesh_1_rooms.inc"
};

unsigned char boff_02_mesh_2_rooms[9] = {
#include "stage/set/boff/boff_02_mesh_2_rooms.inc"
};

unsigned char boff_02_mesh_3_rooms[15] = {
#include "stage/set/boff/boff_02_mesh_3_rooms.inc"
};

unsigned char boff_02_mesh_4_rooms[2] = {
#include "stage/set/boff/boff_02_mesh_4_rooms.inc"
};

unsigned char boff_02_mesh_5_rooms[5] = {
#include "stage/set/boff/boff_02_mesh_5_rooms.inc"
};

RoomMesh boff_02_room_meshes[ROOM_MESHES] = {
#include "stage/set/boff/boff_02_room_meshes.inc"
};

unsigned short boff_03_marked_meshes[MARKED_MESHES] = {
#include "stage/set/boff/boff_03_marked_meshes.inc"
};

TwoUnitProjector boff_05_shadow = {
    {NULL, BOFF_05_SHADOW_IMAGE, (ProjectorTest)boff_05_shadow_want,
     (ProjectorTest)boff_05_shadow_list, (ProjectorTest)boff_05_shadow_draw,
     (ProjectorEnd)boff_05_shadow_end},
    BOFF_05_SHADOW_CHARACTER_INITIAL,
    BOFF_05_SHADOW_ITEM_INITIAL};

// boff_sound_point in the world, as the sound last started
Vector boff_sound_position;

// the emitters' own periods. boff_emitters_step puts others in their place
short boff_emitter_periods[BOFF_EMITTERS];

unsigned char boff_sound_started = 0;

// set from the sound's fade in to its fade out
unsigned char boff_sound_near = 0;

// whether the emitters ran at the last step the world wasn't paused
unsigned char boff_emitters_running = 0;

StretchedFacingNode rm_boff_02_nodes[RM_BOFF_02_NODES] = {0};

int boff_step(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_BOFF_01:
        dock_step(stage, 0);
        boff_emitters_step(stage);
        break;
    case STG_BOFF_02:
        boff_02_room_meshes_step(stage);
        break;
    case STG_BOFF_03:
        tower_tilt_step();
        break;
    }
    return 0;
}

int boff_loaded(ModelFile *file, StageMessage *message)
{
    if (message->id == STG_BOFF_01) {
        boff_emitters_start();
    }
    return 0;
}

// the meshes of the dock's particles, by kind
#define BOFF_01_DOCK_KIND_2_MESH 0x20
#define BOFF_01_DOCK_KIND_1_MESH 0x21
#define BOFF_01_DOCK_KIND_0_MESH 0x22
#define BOFF_01_DOCK_UNK_1C 0x23
// the textures of the dock's pass (stage/dock.h)
#define BOFF_01_PASS_SCROLLED_TEXTURE 70
#define BOFF_01_PASS_TEXTURE 71
// how far the scrolled texture moves down a draw, in texture coordinates
#define BOFF_01_PASS_SCROLL_V 0.005F

int boff_start(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_BOFF_01:
        dock_take(stage, message->index);
        dock_particles_set_inline(
            stage, BOFF_01_DOCK_KIND_2_MESH, BOFF_01_DOCK_KIND_1_MESH,
            BOFF_01_DOCK_KIND_0_MESH, BOFF_01_DOCK_UNK_1C);
        dock_pass_set(
            stage, model_texture(stage->model, BOFF_01_PASS_SCROLLED_TEXTURE),
            model_texture(stage->model, BOFF_01_PASS_TEXTURE));
        dock_pass_scroll_set(stage, 0, 0.0F, BOFF_01_PASS_SCROLL_V);
        boff_water_start(stage, message);
        boff_01_meshes_mark(stage);
        boff_emitters_bind(stage);
        break;
    case STG_BOFF_02:
        boff_materials_draw_clear(stage);
        boff_02_room_meshes_reset(stage);
        break;
    case STG_BOFF_03:
        boff_03_meshes_mark(stage);
        break;
    }
    return 0;
}

int boff_end(Stage *stage, StageMessage *message)
{
    if (message->id == STG_BOFF_01) {
        dock_release(stage);
        boff_water_end(stage);
    }
    return 0;
}

int boff_released(ModelFile *file, StageMessage *message)
{
    if (message->id == STG_BOFF_01) {
        boff_emitters_release();
    }
    return 0;
}

int boff_materials_draw_clear(Stage *stage)
{
    for (int i = 0; i < stage->count; i++) {
        ModelNode *node = stage->pieces[i].node;
        if (node && node->mesh) {
            Mesh *mesh = node->mesh;
            for (int j = 0; j < mesh->part_count_signed; j++) {
                Material *material = mesh->parts[j].material;
                if (material->draw == MATERIAL_DRAW_PUSH_BUFFER_INDICES) {
                    material->draw = MATERIAL_DRAW_PUSH_BUFFER;
                }
            }
        }
    }
    return 0;
}

// take the emitters' lists. boff_emitters_step gives them their models, once
// there is a stage
void boff_emitters_start(void)
{
    for (unsigned int i = 0; i < BOFF_EMITTERS; i++) {
        EmitterBlock *emitter = &boff_emitters[i];
        emitter->steps = 0;
        // @hack type: draw is an unsigned char rather than a short
        unsigned char draw =
            emitter->draws_singly ? PARTICLE_DRAW_MESHES : PARTICLE_DRAW_QUEUED;
        emitter->list = particle_list_take(0, draw, emitter_particle_step, 0);
        if (emitter->list) {
            emitter->list->wind = emitter->wind;
            emitter->list->key.depth = emitter->depth;
            emitter->list->meshes_end = PARTICLE_MESHES_REMOVE;
            emitter->list->last_index_limit = emitter->last_index_limit;
        }
        boff_emitter_periods[i] = emitter->period;
    }
    boff_emitters_running = 0;
}

// start the sound silent. boff_emitters_step fades it in
//
// @hack link: __forceinline rather than inline keeps the call in line in
// boff_emitters_bind and boff_emitters_step
static __forceinline void boff_sound_start(Stage *stage)
{
    matrix_push(&map_frames[stage->map_frame].to_world);
    matrix_transform_point(&matrix_current, &boff_sound_position.x,
                           &boff_sound_point.x);
    matrix_pop(1);
    bank_sound_start_at(BOFF_SOUND, SOUND_NO_UNIT, 0, &boff_sound_position);
    channels_fade(BOFF_SOUND, 0, 0, 1);
    boff_sound_started = 1;
    boff_sound_near = 0;
}

// give the particles in play the stage's models, and start the sound
void boff_emitters_bind(Stage *stage)
{
    if (!boff_sound_started) {
        boff_sound_start(stage);
    }
    for (unsigned int i = 0; i < BOFF_EMITTERS; i++) {
        EmitterBlock *emitter = &boff_emitters[i];
        Model *model = emitter_model(stage, emitter);
        if (emitter->list) {
            for (Particle *particle = emitter->list->first; particle;
                 particle = particle->next) {
                if (particle->used) {
                    particle->model = model;
                }
            }
        }
    }
}

// third emitter's position in map space. within NEAR_DISTANCE the first two
// emitters take over
#define NEAR_POINT 11.56F, 7.0F, -131.54F
#define NEAR_DISTANCE 15.0F
// periods for the close pair and for the first emitter running alone
#define NEAR_FIRST_PERIOD 4
#define NEAR_SECOND_PERIOD 2
#define ALONE_PERIOD 6
// an emitter with this period emits at its first step only (stage/block.h)
#define PERIOD_OFF (-1)
// on MAP_BOFF_01 the emitters run only while this room is ready
#define EMITTERS_ROOM 32
// the steps run at once as the emitters start, so that their particles are
// already in the air
#define WARM_STEPS 30
// the lists' place in DRAW_MIDDLE while the camera is in water
#define IN_WATER_ORDER 18
// the sound fades in as the player comes nearer than SOUND_NEAR, and out as the
// player goes farther than SOUND_FAR
#define SOUND_NEAR 45.0F
#define SOUND_FAR 60.0F
#define SOUND_FADE_FRAMES 120
// the same, while the player is in STG_CAVE_01
#define CAVE_SOUND_NEAR 19.0F
#define CAVE_SOUND_FAR 24.0F
#define CAVE_SOUND_FADE_FRAMES 90

// return how far the camera is from NEAR_POINT
//
// @hack link: boff_camera_distance is a separate __forceinline function, though
// its statements could sit in boff_emitters_step. the split holds
// volumes_kind_at and its callers in place
static __forceinline float boff_camera_distance(Stage *stage)
{
    Vector point = {NEAR_POINT, 1.0F};
    floats4_transform(&point.x, &point.x,
                      &map_frames[stage->map_frame].to_world);
    Vector offset;
    vector_subtract(&offset, &point, &camera.position);
    return sqrt(vector_dot_inline(&offset, &offset));
}

void boff_emitters_step(Stage *stage)
{
    if (world_paused) {
        return;
    }
    bool running = !stage_signal_find(STG_BOFF_01, EMITTERS_OFF_KEY);
    if (map_current == MAP_BOFF_01) {
        running = running && room_is_ready(EMITTERS_ROOM);
    } else if (map_current != MAP_CAVE) {
        running = false;
    }
    for (int i = 0; i < BOFF_EMITTERS; i++) {
        boff_emitters[i].period = boff_emitter_periods[i];
    }
    if (stage_signal_find(STG_BOFF_01, FIRST_EMITTER_ONLY_KEY)) {
        boff_emitters[0].period = ALONE_PERIOD;
        boff_emitters[1].period = PERIOD_OFF;
        boff_emitters[2].period = PERIOD_OFF;
    } else if (boff_camera_distance(stage) < NEAR_DISTANCE) {
        boff_emitters[0].period = NEAR_FIRST_PERIOD;
        boff_emitters[1].period = NEAR_SECOND_PERIOD;
        boff_emitters[2].period = PERIOD_OFF;
    }
    for (unsigned int i = 0; i < BOFF_EMITTERS; i++) {
        EmitterBlock *emitter = &boff_emitters[i];
        if (emitter->list) {
            if (!emitter->list->model) {
                emitter->list->model = emitter_model(stage, emitter);
            }
            if (volumes_kind_at(&camera.position.x, 0, 0, 0, 0) ==
                VOLUME_WATER) {
                emitter->list->bucket = DRAW_MIDDLE;
                emitter->list->key_is_order = 1;
                emitter->list->key.order = IN_WATER_ORDER;
            } else {
                emitter->list->bucket = DRAW_FAR_FIRST;
                emitter->list->key_is_order = 0;
                emitter->list->key.depth = emitter->depth;
            }
        }
        if (running) {
            emitter_block_step(stage, emitter);
        }
    }
    // particle_list_step without wind, units, meshes or effects
    if (running && !boff_emitters_running) {
        for (int step = 0; step < WARM_STEPS; step++) {
            for (unsigned int i = 0; i < BOFF_EMITTERS; i++) {
                EmitterBlock *emitter = &boff_emitters[i];
                if (emitter->list) {
                    Particle *next;
                    for (Particle *particle = emitter->list->first; particle;
                         particle = next) {
                        next = particle->next;
                        if (!particle->used) {
                            continue;
                        }
                        if (!particle->model) {
                            particle_list_remove(emitter->list, particle);
                            continue;
                        }
                        vector_copy3(&particle->last_position,
                                     &particle->position);
                        // @hack spelling: floats3_add in place of vector_add
                        floats3_add(&particle->position.x,
                                    &particle->position.x,
                                    &particle->velocity.x);
                        vector_add(&particle->angles, &particle->angles,
                                   &particle->spin);
                        particle->age++;
                        // @hack type: the age test casts the short life to
                        // unsigned short. the cast could go
                        if (particle->life > 0 &&
                            particle->age >= (unsigned short)particle->life) {
                            particle_list_remove(emitter->list, particle);
                            continue;
                        }
                        if (emitter->list->step) {
                            emitter->list->step(emitter->list, particle);
                        }
                        if (particle->used) {
                            // @hack spelling: fall * -PARTICLE_FALL_RATE goes
                            // through drop and is added to velocity.y.
                            // velocity.y could subtract fall *
                            // PARTICLE_FALL_RATE directly
                            float drop = particle->fall * -PARTICLE_FALL_RATE;
                            particle->velocity.y += drop;
                        }
                    }
                }
                emitter_block_step(stage, emitter);
            }
        }
    }
    boff_emitters_running = running;
    if (boff_sound_started) {
        float distance = vector_distance_inline(&units[0].positions[0],
                                                &boff_sound_position);
        float far = SOUND_FAR;
        int frames = SOUND_FADE_FRAMES;
        float near = SOUND_NEAR;
        if (units[0].stage == STG_CAVE_01) {
            near = CAVE_SOUND_NEAR;
            far = CAVE_SOUND_FAR;
            frames = CAVE_SOUND_FADE_FRAMES;
        }
        if (distance < near && !boff_sound_near) {
            channels_fade(BOFF_SOUND, 100, FADE_FROM_CURRENT, frames);
            boff_sound_near = 1;
        } else if (distance > far && boff_sound_near == 1) {
            channels_fade(BOFF_SOUND, 0, FADE_FROM_CURRENT, frames);
            boff_sound_near = 0;
        }
    }
    // start the sound again once no channel plays it
    int channel = 0;
    do {
        if (channels[channel].buffer &&
            channel_uses[channel].sound == BOFF_SOUND) {
            return;
        }
        channel++;
    } while (channel < SOUND_CHANNELS);
    boff_sound_start(stage);
}

void boff_emitters_release(void)
{
    for (unsigned int i = 0; i < BOFF_EMITTERS; i++) {
        emitter_block_stop(&boff_emitters[i]);
    }
    stage_signal_clear(STG_BOFF_01, EMITTERS_OFF_KEY);
    if (boff_sound_started) {
        channels_stop(BOFF_SOUND);
        boff_sound_started = 0;
        boff_sound_near = 0;
    }
}

void boff_water_start(Stage *stage, StageMessage *message)
{
    int index = message->index;
    reflector_start(stage->model->file, &boff_reflector);
    water_surface_take(stage, &boff_water_first, index);
    water_surface_take(stage, &boff_water_second, index);
}

void boff_water_end(Stage *stage)
{
    reflector_block_stop(stage, &boff_reflector);
    water_surface_drop(stage->model->file, boff_water_first.key);
    water_surface_drop(stage->model->file, boff_water_second.key);
}

void boff_01_meshes_mark(Stage *stage)
{
    for (unsigned int i = 0; i < MARKED_MESHES; i++) {
        stage_mesh_stencil_set(stage, boff_01_marked_meshes[i],
                               STENCIL_RECEIVES_SHADOW);
    }
}

void boff_02_room_meshes_reset(Stage *stage)
{
    for (unsigned int i = 0; i < ROOM_MESHES; i++) {
        boff_02_room_meshes[i].unk_2 = 1;
        boff_02_room_meshes[i].marked = 0;
        stage_mesh_stencil_clear(stage, boff_02_room_meshes[i].mesh,
                                 STENCIL_SHADOW_BITS);
    }
}

void boff_02_room_meshes_step(Stage *stage)
{
    for (unsigned int i = 0; i < ROOM_MESHES; i++) {
        int mark = 0;
        if (map_current != MAP_BOFF_01) {
            mark = 1;
        } else {
            for (int j = 0; j < boff_02_room_meshes[i].room_count; j++) {
                if (units[0].room == boff_02_room_meshes[i].rooms[j]) {
                    mark = 1;
                    break;
                }
            }
        }
        if (mark && !boff_02_room_meshes[i].marked) {
            stage_mesh_stencil_set(stage, boff_02_room_meshes[i].mesh,
                                   STENCIL_RECEIVES_SHADOW);
            boff_02_room_meshes[i].marked = 1;
        } else if (boff_02_room_meshes[i].marked && !mark) {
            stage_mesh_stencil_clear(stage, boff_02_room_meshes[i].mesh,
                                     STENCIL_SHADOW_BITS);
            boff_02_room_meshes[i].marked = 0;
        }
    }
}

void boff_03_meshes_mark(Stage *stage)
{
    for (unsigned int i = 0; i < MARKED_MESHES; i++) {
        stage_mesh_stencil_set(stage, boff_03_marked_meshes[i],
                               STENCIL_RECEIVES_SHADOW);
    }
}

int rm_boff_02_start(Stage *stage)
{
    for (unsigned int i = 0; i < RM_BOFF_02_NODES; i++) {
        Vector *position = &rm_boff_02_nodes[i].position;
        // @hack type: mesh uses unsigned short in place of int
        unsigned short mesh;
        switch (i) {
        case 0:
        case 11:
            mesh = 0;
            break;
        case 1:
            mesh = 4;
            break;
        case 2:
            mesh = 6;
            break;
        case 3:
            mesh = 7;
            break;
        case 4:
            mesh = 8;
            break;
        case 5:
            mesh = 9;
            break;
        case 6:
            mesh = 1;
            break;
        case 7:
            mesh = 2;
            break;
        case 8:
            mesh = 3;
            break;
        default:
            mesh = 5;
            break;
        }
        rm_boff_02_nodes[i].node = model_node_add(stage->model, mesh);
        vector_set(position, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&rm_boff_02_nodes[i].turn, 0.0F, 0.0F, 0.0F, 0.0F);
        rm_boff_02_nodes[i].scale = 0.0F;
        rm_boff_02_nodes[i].alpha = 0.0F;
        rm_boff_02_nodes[i].toward_camera = 0.0F;
        rm_boff_02_nodes[i].stretch = 1.0F;
    }
    return 0;
}

int rm_boff_02_end(Stage *stage)
{
    for (unsigned int i = 0; i < RM_BOFF_02_NODES; i++) {
        if (rm_boff_02_nodes[i].node) {
            model_node_remove(stage->model, rm_boff_02_nodes[i].node);
            rm_boff_02_nodes[i].node = 0;
        }
    }
    frame_rate_request_60();
    return 0;
}

// in SCENE_BOFF_BURST, nodes 0 and 11 flicker together. nodes 4 and 5 spin.
// after FLICKER_END_CLOCK, node 1 replaces node 11. nodes 6 through 8 fade
// in at zero scale, so they stay invisible. nodes 9 and 10 never appear
//
// run at 30 fps from SLOW_CLOCK to BURST_CLOCK
#define SLOW_CLOCK 60
#define BURST_CLOCK 601
#define FLICKER_END_CLOCK 660
#define SHRINK_CLOCK 676 // node 1 shrinks and fades from here on
#define FADE_CLOCK 690 // node 0 fades from here on
// in APPEAR_SCENE, nodes 6 to 8 fade in from APPEAR_CLOCK, and grow at
// GROWN_CLOCK
#define APPEAR_SCENE 0x52
#define APPEAR_CLOCK 241
#define GROWN_CLOCK 701
// scene node positions in the stage's MapFrame
#define BURST_POINT -149.95F, 16.26F, -21.12F
#define APPEAR_POINT -153.17F, 14.79F, -23.24F
// how far toward the camera nodes 0, 4, 5 and 11 stand from BURST_POINT
#define BURST_TOWARD_CAMERA 4.0F
#define SPIN (DEGREES_TO_RADIANS / 2) // radians per step

static inline void level_step(float *level, float step)
{
    *level += step;
    level_clamp_in_place(level);
}

int rm_boff_02_step(Stage *stage)
{
    if (world_paused) {
        return 1;
    }
    matrix_stack_push();
    if (scene_current == SCENE_BOFF_BURST) {
        if (scene_clock == SLOW_CLOCK) {
            frame_rate_request_30();
        } else if (scene_clock == BURST_CLOCK) {
            frame_rate_request_60();
        }
        if (scene_clock >= BURST_CLOCK) {
            if (scene_clock == BURST_CLOCK) {
                Vector point = {BURST_POINT, 1.0F};
                matrix_load(&map_frames[stage->map_frame].to_world);
                matrix_current_transform_point_in_place(&point.x);
                vector_copy3(&rm_boff_02_nodes[0].position, &point);
                vector_copy3(&rm_boff_02_nodes[1].position, &point);
                vector_copy3(&rm_boff_02_nodes[2].position, &point);
                vector_copy3(&rm_boff_02_nodes[3].position, &point);
                vector_copy3(&rm_boff_02_nodes[4].position, &point);
                vector_copy3(&rm_boff_02_nodes[5].position, &point);
                vector_copy3(&rm_boff_02_nodes[11].position, &point);
                Vector toward;
                vector_subtract(&toward, &camera.position, &point);
                // @hack redundant: toward.x read, and not used
                (void)toward.x;
                vector_set_length(&toward, &toward, BURST_TOWARD_CAMERA);
                vector_add(&rm_boff_02_nodes[0].position,
                           &rm_boff_02_nodes[0].position, &toward);
                vector_copy3(&rm_boff_02_nodes[11].position,
                             &rm_boff_02_nodes[0].position);
                vector_subtract(&toward, &camera.position,
                                &rm_boff_02_nodes[4].position);
                vector_set_length(&toward, &toward, BURST_TOWARD_CAMERA);
                vector_add(&rm_boff_02_nodes[4].position,
                           &rm_boff_02_nodes[4].position, &toward);
                vector_subtract(&toward, &camera.position,
                                &rm_boff_02_nodes[5].position);
                vector_set_length(&toward, &toward, BURST_TOWARD_CAMERA);
                vector_add(&rm_boff_02_nodes[5].position,
                           &rm_boff_02_nodes[5].position, &toward);
                rm_boff_02_nodes[2].alpha = 1.0F;
                rm_boff_02_nodes[2].scale = 0.8F;
                rm_boff_02_nodes[3].alpha = 1.0F;
                rm_boff_02_nodes[3].scale = 0.8F;
                rm_boff_02_nodes[4].alpha = 1.0F;
                rm_boff_02_nodes[4].scale = 1.0F;
                rm_boff_02_nodes[5].alpha = 1.0F;
                rm_boff_02_nodes[5].scale = 1.0F;
                rm_boff_02_nodes[0].scale = 1.0F;
                rm_boff_02_nodes[11].scale = 10.0F;
                for (int i = 6; i <= 8; i++) {
                    rm_boff_02_nodes[i].alpha = 0.0F;
                }
            }
            rm_boff_02_nodes[4].turn.z -= SPIN;
            rm_boff_02_nodes[5].turn.z += SPIN;
            if (scene_clock <= FLICKER_END_CLOCK) {
                rm_boff_02_nodes[0].alpha = random_fraction() * 0.6F + 0.2F;
                // @hack redundant: a clamp of an alpha already 0.2 to 0.8
                level_clamp_in_place(&rm_boff_02_nodes[0].alpha);
                rm_boff_02_nodes[11].alpha = rm_boff_02_nodes[0].alpha;
                rm_boff_02_nodes[4].alpha = random_fraction() * 0.75F + 0.25F;
                // @hack redundant: a clamp of an alpha already 0.25 to 1
                level_clamp_in_place(&rm_boff_02_nodes[4].alpha);
                rm_boff_02_nodes[5].alpha = rm_boff_02_nodes[4].alpha;
            } else {
                if (scene_clock == FLICKER_END_CLOCK + 1) {
                    rm_boff_02_nodes[1].alpha = 0.5F;
                    rm_boff_02_nodes[1].scale = 2.0F;
                    rm_boff_02_nodes[1].stretch = 0.75F;
                    rm_boff_02_nodes[11].alpha = 0.0F;
                }
                level_step(&rm_boff_02_nodes[2].scale, -0.04F);
                level_step(&rm_boff_02_nodes[3].scale, -0.04F);
                level_step(&rm_boff_02_nodes[4].scale, -0.04F);
                level_step(&rm_boff_02_nodes[5].scale, -0.04F);
                if (scene_clock >= SHRINK_CLOCK) {
                    level_step(&rm_boff_02_nodes[1].stretch, -0.05F);
                    level_step(&rm_boff_02_nodes[1].alpha, -0.025F);
                }
                if (scene_clock >= FADE_CLOCK) {
                    level_step(&rm_boff_02_nodes[0].alpha, -0.03F);
                } else if (scene_clock >= SHRINK_CLOCK) {
                    rm_boff_02_nodes[0].alpha = 1.0F;
                }
            }
        } else {
            Vector point = {BURST_POINT, 1.0F};
            matrix_load(&map_frames[stage->map_frame].to_world);
            matrix_current_transform_point_in_place(&point.x);
            vector_copy3(&rm_boff_02_nodes[6].position, &point);
            vector_copy3(&rm_boff_02_nodes[7].position, &point);
            vector_copy3(&rm_boff_02_nodes[8].position, &point);
            rm_boff_02_nodes[6].scale = 0.0F;
            rm_boff_02_nodes[7].scale = 0.0F;
            rm_boff_02_nodes[8].scale = 0.0F;
            level_step(&rm_boff_02_nodes[6].alpha, 0.05F);
            level_step(&rm_boff_02_nodes[7].alpha, 0.05F);
            level_step(&rm_boff_02_nodes[8].alpha, 0.05F);
        }
    } else if (scene_current == APPEAR_SCENE) {
        if (scene_clock >= APPEAR_CLOCK) {
            Vector point = {APPEAR_POINT, 1.0F};
            matrix_load(&map_frames[stage->map_frame].to_world);
            matrix_current_transform_point_in_place(&point.x);
            // @hack link: unrolling nodes 6 through 8 keeps one
            // frame_rate_request_30 call out of line
            vector_copy3(&rm_boff_02_nodes[6].position, &point);
            vector_copy3(&rm_boff_02_nodes[7].position, &point);
            vector_copy3(&rm_boff_02_nodes[8].position, &point);
            if (scene_clock >= GROWN_CLOCK) {
                rm_boff_02_nodes[6].scale = 1.0F;
                rm_boff_02_nodes[7].scale = 1.0F;
                rm_boff_02_nodes[8].scale = 1.0F;
            } else {
                rm_boff_02_nodes[6].scale = 0.8F;
                rm_boff_02_nodes[7].scale = 0.8F;
                rm_boff_02_nodes[8].scale = 0.8F;
            }
            level_step(&rm_boff_02_nodes[6].alpha, 0.005F);
            level_step(&rm_boff_02_nodes[7].alpha, 0.005F);
            level_step(&rm_boff_02_nodes[8].alpha, 0.005F);
        }
        if (scene_clock == 0) {
            frame_rate_request_30();
        }
    }
    if (scene_current == SCENE_NONE) {
        frame_rate_request_60();
    }
    matrix_pop(1);
    return 0;
}

int rm_boff_02_draw(Stage *stage)
{
    matrix_push(0);
    for (unsigned int i = 0; i < RM_BOFF_02_NODES; i++) {
        if (rm_boff_02_nodes[i].node && rm_boff_02_nodes[i].alpha > 0.0F &&
            rm_boff_02_nodes[i].scale > 0.0F) {
            matrix_load_base();
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_y_radians(rm_boff_02_nodes[i].turn.y);
            matrix_rotate_x(-camera.angle_x);
            matrix_rotate_x_radians(rm_boff_02_nodes[i].turn.x);
            matrix_rotate_z_radians(rm_boff_02_nodes[i].turn.z);
            matrix_scale(rm_boff_02_nodes[i].scale,
                         rm_boff_02_nodes[i].stretch *
                             rm_boff_02_nodes[i].scale,
                         rm_boff_02_nodes[i].scale);
            Vector toward;
            vector_subtract(&toward, &camera.position,
                            &rm_boff_02_nodes[i].position);
            vector_set_length(&toward, &toward,
                              rm_boff_02_nodes[i].toward_camera);
            Vector point;
            vector_add(&point, &rm_boff_02_nodes[i].position, &toward);
            matrix_move(&point.x);
            Matrix matrix;
            matrix_current_get(&matrix);
            ModelNode *node = rm_boff_02_nodes[i].node;
            node->matrix = matrix_pool_add(&matrix);
            node->alpha = rm_boff_02_nodes[i].alpha;
            if (!world_paused) {
                model_node_light(stage->model, node);
                if (node->animations) {
                    texture_animations_tick(node->animations);
                }
            }
            texture_animations_queue(&node->states, node->animations);
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        }
    }
    matrix_pop(1);
    return 0;
}

// use the first node of each mesh in this range for CHAR_S_MUR's shadow.
// ITEM_SM_SW contributes the first node of just one mesh
#define CHARACTER_FIRST_MESH 0x28
#define CHARACTER_MESHES 19
#define CHARACTER_CASTERS_MAX 31
#define ITEM_MESH 1

// return 1 if a CHAR_S_MUR with a model is in play, even with no ITEM_SM_SW
int boff_05_shadow_want(TwoUnitProjector *shadow)
{
    int found = 0;
    if (shadow->character == -1) {
        Unit *unit = units;
        for (int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_S_MUR &&
                unit->model) {
                shadow->character = i;
                shadow->projector.model = unit->model->file;
                found = 1;
                break;
            }
        }
    } else {
        Unit *unit = &units[shadow->character];
        found = unit->family == UNIT_CHARACTER && unit->kind == CHAR_S_MUR &&
                unit->model && !unit->fresh;
        if (!found) {
            shadow->item = -1;
            shadow->character = -1;
        }
    }
    if (found) {
        shadow->item = -1;
        Unit *unit = units;
        for (int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_ITEM && unit->kind == ITEM_SM_SW &&
                unit->model) {
                shadow->item = i;
                break;
            }
        }
    } else {
        shadow->item = -1;
    }
    return found;
}

int boff_05_shadow_list(TwoUnitProjector *shadow)
{
    if (shadow->character == -1) {
        return 0;
    }
    ShadowCaster casters[CHARACTER_CASTERS_MAX + 2];
    Unit *unit = &units[shadow->character];
    ShadowCaster *caster = casters;
    for (int i = 0; i < CHARACTER_MESHES; i++, caster++) {
        caster->model = unit->model;
        caster->node = model_node_first(unit->model, CHARACTER_FIRST_MESH + i);
        // @hack redundant: a test for CHARACTER_CASTERS_MAX, which
        // CHARACTER_MESHES never reaches
        if (i >= CHARACTER_CASTERS_MAX) {
            break;
        }
    }
    if (shadow->item != -1) {
        Unit *item_unit = &units[shadow->item];
        caster->model = item_unit->model;
        caster->node = model_node_first(item_unit->model, ITEM_MESH);
        caster++;
    }
    caster->model = 0;
    caster->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

// aim the light at point from distance units back along direction.
// return 0 for a null direction and 1 otherwise
static inline int boff_05_shadow_aim(const Vector *point,
                                     const Vector *direction, float distance)
{
    Vector target;
    vector_copy3(&target, point);
    // @hack redundant: the code tests direction, which is never null
    //
    // @hack spelling: 0 == direction is a long form of !direction
    if (0 == direction) {
        return 0;
    }
    Vector eye;
    shadow_light_behind(&eye, &target, direction, distance);
    shadow_light_store(&eye, &target);
    shadow_casters_update();
    return 1;
}

int boff_05_shadow_draw(TwoUnitProjector *shadow)
{
    if (shadow->character == -1) {
        return 0;
    }
    return boff_05_shadow_aim(&units[shadow->character].points[0],
                              &shadow_direction, SHADOW_EYE_DISTANCE);
}

void boff_05_shadow_end(TwoUnitProjector *shadow)
{
    shadow->character = -1;
    shadow->item = -1;
    shadow->projector.model = 0;
}

int boff_05_start(void)
{
    shadow_mode = SHADOW_MODE_IDLE;
    boff_05_shadow.projector.model = 0;
    boff_05_shadow.character = -1;
    boff_05_shadow.item = -1;
    return 0;
}

int boff_05_step(void)
{
    shadow_projector_step(&boff_05_shadow.projector, &boff_05_shadow);
    return 0;
}

int boff_05_end(void)
{
    shadow_projector_end(&boff_05_shadow.projector, &boff_05_shadow);
    return 0;
}

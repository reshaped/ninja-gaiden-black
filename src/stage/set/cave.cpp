// handlers and shadows for the cave stages (stage/set/cave.h), plus the tremor
// and screen distortion in STG_CAVE_99

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <xgraphics.h>
#include "camera/rig.h"
#include "camera/view.h"
#include "character/state.h"
#include "collision/probe.h"
#include "d3d8/format.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/state.h"
#include "effect/water.h"
#include "game/frame.h"
#include "game/play.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/draw_queue.h"
#include "render/linear_texture.h"
#include "render/reflector.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "sound/play.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/dock.h"
#include "stage/ids.h"
#include "stage/set/cave.h"
#include "stage/stage.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/cave/values.inc"

#define TREMOR_SOUND (SOUND_BANK_MAP | MAP_CAVE << 8)

// distortion texture indices in the stage model
#define NOISE_TEXTURE 9
#define WARP_TEXTURE 8 // the screen is drawn warped into it
#define PATCH_TEXTURE 10 // the shape of a patch, in its alpha

// a patch that shows the warped screen while its room (map/room.h) is ready
struct DistortionPoint {
    Vector position; // in the space of the current MapFrame
    float alpha; // from 0 to 1. it fades out near the camera
    unsigned char room;
    char pad_15[0xb];
};

#define DISTORTION_POINTS 90

int cave_tremor_start(Stage *stage);
int cave_tremor_end(void);
int cave_tremor_step(Stage *stage);
int cave_distortion_make(Stage *stage);
int cave_distortion_scroll(void);
int cave_distortion_queue(Stage *stage);
int cave_distortion_release(void);
int cave_01_start(Stage *stage, StageMessage *message);
int cave_01_end(Stage *stage);
int cave_02_shadow_want(void);
int cave_02_shadow_list(void);
int cave_02_shadow_draw(void);
int cave_04_shadow_want(void);
int cave_04_shadow_list(void);
int cave_04_shadow_draw(void);
int cave_05_shadow_want(void);
int cave_05_shadow_list(void);
int cave_05_shadow_draw(void);

ShadowProjector cave_02_shadow = {NULL,
                                  CAVE_02_SHADOW_IMAGE,
                                  (ProjectorTest)cave_02_shadow_want,
                                  (ProjectorTest)cave_02_shadow_list,
                                  (ProjectorTest)cave_02_shadow_draw,
                                  NULL};

ShadowProjector cave_04_shadow = {NULL,
                                  CAVE_04_SHADOW_IMAGE,
                                  (ProjectorTest)cave_04_shadow_want,
                                  (ProjectorTest)cave_04_shadow_list,
                                  (ProjectorTest)cave_04_shadow_draw,
                                  NULL};

ShadowProjector cave_05_shadow = {NULL,
                                  CAVE_05_SHADOW_IMAGE,
                                  (ProjectorTest)cave_05_shadow_want,
                                  (ProjectorTest)cave_05_shadow_list,
                                  (ProjectorTest)cave_05_shadow_draw,
                                  NULL};

D3DPIXELSHADERDEF cave_distortion_program = {
#include "stage/set/cave/cave_distortion_program.inc"
};

DistortionPoint cave_distortion_points[DISTORTION_POINTS] = {
#include "stage/set/cave/cave_distortion_points.inc"
};

int cave_distortion_point_count = CAVE_DISTORTION_POINT_COUNT_INITIAL;

ReflectorDesc cave_01_reflector = {
#include "stage/set/cave/cave_01_reflector.inc"
};

WaterSurfaceDesc cave_01_water_first = {
#include "stage/set/cave/cave_01_water_first.inc"
};

// the box of cave_01_water_second. nothing takes that surface, which has
// cave_01_water_first's key
TurnedBox cave_01_water_second_box = {
#include "stage/set/cave/cave_01_water_second_box.inc"
};

WaterSurfaceDesc cave_01_water_second = {
#include "stage/set/cave/cave_01_water_second.inc"
};

// the centre of the view in WARP_TEXTURE, in texture coordinates
float cave_distortion_offset_v = CAVE_DISTORTION_OFFSET_V_INITIAL;
float cave_distortion_offset_u = CAVE_DISTORTION_OFFSET_U_INITIAL;

PatchVertex cave_distortion_quad[4] = {
#include "stage/set/cave/cave_distortion_quad.inc"
};

// after uploading pixel shader constant 0, clamp x to [0, 1] and copy it to
// y, z and w for later draws
Vector cave_distortion_level = {
#include "stage/set/cave/cave_distortion_level.inc"
};

int cave_04_shadow_unit;

// the render target as a texture. the draws use the two in turn
D3DTexture cave_distortion_frames[2];

int cave_04_shadow_other;

int cave_05_shadow_unit;

int cave_02_shadow_unit;

PixelShader *cave_distortion_shader;

// the file of the stage's model, for the queued draw
ModelFile *cave_distortion_file;

ParticleList *cave_tremor_list = 0;

// the frames left of the tremor, or TREMOR_NONE
int cave_tremor_timer = 0;

int cave_tremor_users = 0; // the tremor's starts not yet ended

char cave_distortion_frame = 0;

int cave_distortion_users = 0; // the distortion's starts not yet ended

// how far down the noise has scrolled, from 0 to 1
float cave_distortion_scroll_offset = 0;

// set from the distortion's first start to its last end
unsigned char cave_distortion_ready = 0;

// system_state.frame_count as the tremor last stepped
int cave_tremor_frame;

int cave_start(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_CAVE_01:
        cave_01_start(stage, message);
        break;
    case STG_CAVE_02:
        shadow_mode = SHADOW_MODE_IDLE;
        cave_02_reveals_start(stage);
        cave_02_burst_start(stage);
        break;
    case STG_CAVE_03:
        cave_03_jets_start(stage);
        break;
    case STG_CAVE_04:
        shadow_mode = SHADOW_MODE_IDLE;
        cave_04_stretch_start(stage);
        break;
    case STG_CAVE_05:
        shadow_mode = SHADOW_MODE_IDLE;
        cave_05_jets_start(stage);
        break;
    case STG_CAVE_99:
        cave_distortion_make(stage);
        cave_99_large_list_start(stage);
        cave_99_sprays_start(stage);
        cave_tremor_start(stage);
        cave_99_last_list_start(stage);
        break;
    }
    return 0;
}

int cave_step(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_CAVE_01:
        dock_step(stage, 0);
        break;
    case STG_CAVE_02:
        shadow_projector_step(&cave_02_shadow, 0);
        cave_02_reveals_step();
        cave_02_burst_step(stage);
        break;
    case STG_CAVE_03:
        cave_03_jets_step(stage);
        break;
    case STG_CAVE_04:
        shadow_projector_step(&cave_04_shadow, 0);
        cave_04_stretch_step(stage);
        break;
    case STG_CAVE_05:
        shadow_projector_step(&cave_05_shadow, 0);
        cave_05_jets_step(stage);
        break;
    case STG_CAVE_99:
        cave_distortion_scroll();
        cave_99_scene_4b_sprays_emit(stage);
        cave_99_scene_4c_sprays_emit(stage);
        cave_tremor_step(stage);
        cave_99_unit_sprays_emit(stage);
        break;
    }
    return 0;
}

int cave_draw(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_CAVE_02:
        cave_02_reveals_draw(stage);
        break;
    case STG_CAVE_03:
        cave_03_jets_draw(stage);
        break;
    case STG_CAVE_04:
        cave_04_stretch_draw(stage);
        break;
    case STG_CAVE_05:
        cave_05_jets_draw(stage);
        break;
    case STG_CAVE_99:
        cave_distortion_queue(stage);
        break;
    }
    return 0;
}

// STG_CAVE_03 signal key unused by its jets
#define CAVE_03_END_KEY 10

int cave_end(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_CAVE_01:
        cave_01_end(stage);
        break;
    case STG_CAVE_02:
        shadow_projector_end(&cave_02_shadow, 0);
        cave_02_reveals_end(stage);
        cave_02_burst_end();
        break;
    case STG_CAVE_03:
        cave_03_jets_end(stage);
        stage_signal_clear(STG_CAVE_03, CAVE_03_END_KEY);
        break;
    case STG_CAVE_04:
        shadow_projector_end(&cave_04_shadow, 0);
        cave_04_stretch_end(stage);
        break;
    case STG_CAVE_05:
        shadow_projector_end(&cave_05_shadow, 0);
        cave_05_jets_end(stage);
        break;
    case STG_CAVE_99:
        cave_distortion_release();
        cave_99_large_list_end();
        cave_99_sprays_end();
        cave_tremor_end();
        cave_99_last_list_end();
        break;
    }
    return 0;
}

// the tremor's particles: debris that falls, and the puffs it sheds
#define PUFF_MESH 7
#define DEBRIS_MESH 8

#define DEBRIS_FASTEST_FALL (-0.08F) // before a step's fall is added
// a step's spin is up to half of this, either way
#define PUFF_SPIN (TURN_RADIANS / 40)
#define PUFF_ALPHA 0.25F

// debris sheds a puff at a chance of 1 in 4 a step. a puff grows, and its alpha
// is PUFF_ALPHA times what cave_particle_fade sets for a maximum_alpha of 1
void cave_tremor_particle_step(ParticleList *list, Particle *particle)
{
    if (particle->mesh == DEBRIS_MESH) {
        if ((rand() & 3) == 0) {
            Vector spread = {0.0F};
            Particle shed;
            particle_reset(&shed);
            // @hack redundant: alpha here and velocity below, set to what
            // particle_reset left
            shed.alpha = 1.0F;
            vector_copy3(&shed.position, &particle->position);
            shed.life = 60;
            shed.trail_count = 0;
            shed.fall = 0.0F;
            shed.model = particle->model;
            shed.meshes = 0;
            shed.kind = 0;
            shed.faces_camera = 1;
            shed.mesh = PUFF_MESH;
            shed.velocity.x = shed.velocity.y = shed.velocity.z = 0.0F;
            shed.size.x = shed.size.y = shed.size.z = 0.5F;
            shed.angles.z = random_fraction() * TURN_RADIANS;
            shed.spin.z = (random_fraction() - 0.5F) * PUFF_SPIN;
            particle_emit(list, &shed, &spread.x);
        }
        // @hack spelling: both ternaries store velocity.y even inside the
        // bounds. two if statements could store only when clamping
        particle->velocity.y =
            particle->velocity.y > 0.0F ? 0.0F : particle->velocity.y;
        particle->velocity.y = particle->velocity.y < DEBRIS_FASTEST_FALL
                                   ? DEBRIS_FASTEST_FALL
                                   : particle->velocity.y;
    } else {
        int life = particle->life;
        float level;
        if (life / 10 > particle->signed_age) {
            level = particle->age * (1.0F / life) * 10.0F;
        } else if (life * 4 / 5 < particle->signed_age) {
            level = (1.0F - particle->age * (1.0F / life)) * 5.0F;
        } else {
            level = 1.0F;
        }
        if (level > 1.0F) {
            level = 1.0F;
        } else if (level < 0.0F) {
            level = 0.0F;
        }
        particle->alpha = level * PUFF_ALPHA;
        particle->size.x += 0.02F;
        particle->size.y += 0.02F;
        particle->size.z += 0.02F;
        particle->spin.z *= 0.95F;
    }
}

#define TREMOR_NONE (-1)

// allocate the shared tremor particle list once. return 0 on allocation and 1
// if already allocated or unavailable
int cave_tremor_start(Stage *stage)
{
    if (cave_tremor_users > 0) {
        cave_tremor_users++;
        return 1;
    }
    cave_tremor_list = particle_list_take(stage->model, PARTICLE_DRAW_QUEUED,
                                          cave_tremor_particle_step, 0);
    if (!cave_tremor_list) {
        return 1;
    }
    // @hack redundant: wind is already clear. debris and puffs ignore
    // meshes_end
    cave_tremor_list->wind = 0.0F;
    short *limit = &cave_tremor_list->last_index_limit;
    *limit *= 2;
    cave_tremor_list->meshes_end = PARTICLE_MESHES_REMOVE;
    cave_tremor_list->key.depth = 6.0F;
    cave_tremor_timer = TREMOR_NONE;
    cave_tremor_users = 1;
    return 0;
}

// undo a start. the last frees the list and stops the sound. return 1 while
// starts remain, and 0 after the last
int cave_tremor_end(void)
{
    if (--cave_tremor_users > 0) {
        return 1;
    }
    if (cave_tremor_list) {
        particle_list_free(cave_tremor_list);
        cave_tremor_list = 0;
    }
    channels_stop(TREMOR_SOUND);
    return 0;
}

#define TREMOR_RUMBLE 0x1f3
#define TREMOR_SECONDS 5
#define TREMOR_ODDS 300 // a frame starts one at a chance of 1 in this
// a frame of a tremor's first three quarters drops debris at a chance of 1 in
// this, while fewer than DEBRIS_GOBUS CHAR_GOBU are in play
#define DEBRIS_ODDS 16
#define DEBRIS_GOBUS 2
// drop debris from a surface above a point near the camera target. limit
// both the horizontal search radius and the height above the target
#define DEBRIS_REACH 10.0F
#define DEBRIS_HEIGHT 15.0F
// a step's spin is up to half of this, either way
#define DEBRIS_SPIN (0.15F * HALF_TURN_RADIANS)

// run one tremor per frame across all stages. requires an enabled player in
// STG_CAVE_03, _04 or _05 outside scenes. return 0 if it ran, 1 otherwise
int cave_tremor_step(Stage *stage)
{
    if (units[0].stage != STG_CAVE_03 && units[0].stage != STG_CAVE_04 &&
        units[0].stage != STG_CAVE_05) {
        return 1;
    }
    if (cave_tremor_frame == system_state.frame_count) {
        return 1;
    }
    cave_tremor_frame = system_state.frame_count;
    if (scene_current != SCENE_NONE) {
        return 1;
    }
    if (world_paused) {
        return 1;
    }
    Unit *player = character_in_range(0);
    if (!player) {
        return 1;
    }
    if (!character_states[player->record].enabled) {
        return 1;
    }
    int gobus = 0;
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_GOBU) {
            gobus++;
        }
    }
    if (cave_tremor_timer < 0) {
        if (rand() % TREMOR_ODDS == 0) {
            CameraWaveSettings waves;
            memset(&waves, 0, sizeof(waves));
            // @hack redundant: origin.w here and scale_to below, which the
            // memset has cleared
            waves.origin.w = 0.0F;
            waves.mask = 1 << CAMERA_WAVE_TARGET_UP | 1 << CAMERA_WAVE_EYE_UP;
            waves.period = 6;
            waves.steps = steps_per_second * TREMOR_SECONDS;
            waves.amplitude = 0.05F;
            waves.scale_from = 1.0F;
            waves.scale_to = 0.0F;
            waves.jitter = 0.2F;
            camera_rig_waves_set(camera_system.current, &waves);
            rumble_request_set(player_pads[0], TREMOR_RUMBLE, RUMBLE_BACKGROUND,
                               RUMBLE_NO_OWNER, 0);
            // @bug logic: a count of steps, as the waves take, goes to a timer
            // of frames. at two steps a frame, the sound and the falls last
            // twice as long as the waves
            cave_tremor_timer = steps_per_second * TREMOR_SECONDS;
            bank_sound_start(TREMOR_SOUND, SOUND_NO_UNIT);
            return 0;
        }
    } else {
        cave_tremor_timer--;
        if (steps_per_second == cave_tremor_timer) {
            channels_fade(TREMOR_SOUND, 0, FADE_FROM_CURRENT, steps_per_second);
        } else if (cave_tremor_timer == 0) {
            channels_stop(TREMOR_SOUND);
        }
        if (cave_tremor_list && rand() % DEBRIS_ODDS == 0 &&
            gobus < DEBRIS_GOBUS &&
            steps_per_second * TREMOR_SECONDS / 4 < cave_tremor_timer) {
            Vector from;
            Vector spread = {0.0F};
            vector_copy3(&from, &camera.target);
            float radius = random_fraction() * DEBRIS_REACH;
            float angle = angle_radians(rand() * (ANGLE_TURN / (RAND_MAX + 1)));
            Vector to;
            Vector point;
            from.x += cos(angle) * radius;
            from.z += sin(angle) * radius;
            vector_copy3(&to, &from);
            to.y += DEBRIS_HEIGHT;
            if (probe_segment_stage(0, &from.x, &to.x, &point, 0, 0, 0)) {
                Particle falling;
                particle_reset(&falling);
                falling.fall = 0.4F;
                // @hack redundant: alpha set to what particle_reset left
                falling.alpha = 1.0F;
                falling.life = 90;
                falling.trail_count = 0;
                falling.model = stage->model;
                falling.meshes = 0;
                falling.kind = 0;
                falling.faces_camera = 1;
                falling.mesh = DEBRIS_MESH;
                vector_copy3(&falling.position, &point);
                falling.size.x = falling.size.y = falling.size.z =
                    (random_fraction() + 1.0F) * 0.125F;
                falling.angles.z = random_fraction() * TURN_RADIANS;
                falling.spin.z = (random_fraction() - 0.5F) * DEBRIS_SPIN;
                falling.source_model = stage->model;
                particle_emit(cave_tremor_list, &falling, &spread.x);
            }
        }
    }
    return 0;
}

#define NOISE_PIXELS 0x4000

// create the shared distortion resources once. return 1 if already initialized,
// 0 otherwise
int cave_distortion_make(Stage *stage)
{
    if (++cave_distortion_users > 1) {
        return 1;
    }
    D3DSurface *drawn = D3D__pDevice->buffers[0];
    D3DResource_AddRef(drawn);
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(drawn, &description);
    unsigned int width = width_rounded(description.Width);
    unsigned int data = drawn->Data;
    unsigned int pixel_bytes = XGBytesPerPixelFromFormat(description.Format);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &cave_distortion_frames[0], data,
                       width * pixel_bytes);
    D3DResource_Release(drawn);
    D3DSurface *shown = D3D__pDevice->buffers[1];
    D3DResource_AddRef(shown);
    data = shown->Data;
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &cave_distortion_frames[1], data,
                       width * pixel_bytes);
    D3DResource_Release(shown);
    pixel_shader_create(&cave_distortion_program, &cave_distortion_shader);
    cave_distortion_ready = 1;
    D3DTexture *noise = model_file_texture(stage->model->file, NOISE_TEXTURE);
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2_inline(noise, 0);
    // @bug memory: surface goes untested. a heap with no room leaves it null
    D3DResource_BlockUntilNotBusy(surface);
    unsigned int address, row_bytes, slice, format, size;
    texture_level_layout((D3DTexture *)surface, 0, 0, &address, &row_bytes,
                         &slice, &format, &size);
#ifdef NGB_ARM64
    // address counts from the model's texture data, as Data does
    unsigned int *pixels = (unsigned int *)ngb::resource_data(noise);
#else
    unsigned int *pixels = (unsigned int *)address;
#endif
    for (int i = 0; i < NOISE_PIXELS; i++) {
        // @bug arithmetic: rand() never exceeds 0x7fff. each pixel has the
        // form 0x0000xxff with only seven random bits in xx
        pixels[i] = rand() & 0xff000000;
        pixels[i] |= rand() & 0xff0000;
        pixels[i] |= (rand() & 0xff00) | 0xff;
    }
    D3DResource_Release(surface);
    return 0;
}

int cave_distortion_scroll(void)
{
    if (!world_paused) {
        cave_distortion_scroll_offset += 0.004F;
        if (cave_distortion_scroll_offset > 1.0F) {
            cave_distortion_scroll_offset -= 1.0F;
        }
    }
    return 0;
}

#define SAVED_RENDER_STATES 14
// a patch nearer the camera than this fades out, to nothing at half of it
#define PATCH_NEAR 4.0F

// warp the screen into WARP_TEXTURE using noise. draw camera-facing patches
// sampling the image behind them.
//
// restore the render target, states, shaders and textures. leave transforms and
// pixel shader constant 0 changed, with the stage 0 texture transform at
// identity
void cave_distortion_draw(ModelFile **file)
{
    D3DTexture *noise = model_file_texture(*file, NOISE_TEXTURE);
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    StateValue saved[SAVED_RENDER_STATES] = {
        {D3DRS_CULLMODE, 0},         {D3DRS_ZENABLE, 0},
        {D3DRS_ZWRITEENABLE, 0},     {D3DRS_STENCILENABLE, 0},
        {D3DRS_ALPHABLENDENABLE, 0}, {D3DRS_ALPHATESTENABLE, 0},
        {D3DRS_COLORWRITEENABLE, 0}, {D3DRS_BLENDOP, 0},
        {D3DRS_SRCBLEND, 0},         {D3DRS_DESTBLEND, 0},
        {D3DRS_LIGHTING, 0},         {D3DRS_VERTEXBLEND, 0},
        {D3DRS_TEXTUREFACTOR, 0},    {D3DRS_FOGENABLE, 0},
    };
    unsigned int i = 0;
    do {
        saved[i].value = state_cache.render_states[saved[i].state];
        i++;
    } while (i < SAVED_RENDER_STATES);
    VertexShaderHandle saved_vertex_shader = state_cache.vertex_shader;
    PixelShader *saved_pixel_shader = state_cache.pixel_shader;
    D3DTexture *saved_textures[D3DTSS_MAXSTAGES];
    unsigned int addresses[D3DTSS_MAXSTAGES][3];
    unsigned int color_ops[D3DTSS_MAXSTAGES], color_args_0[D3DTSS_MAXSTAGES],
        color_args_1[D3DTSS_MAXSTAGES], color_args_2[D3DTSS_MAXSTAGES];
    unsigned int alpha_ops[D3DTSS_MAXSTAGES], alpha_args_0[D3DTSS_MAXSTAGES],
        alpha_args_1[D3DTSS_MAXSTAGES], alpha_args_2[D3DTSS_MAXSTAGES];
    unsigned int result_args[D3DTSS_MAXSTAGES],
        transform_flags[D3DTSS_MAXSTAGES], texcoord_indexes[D3DTSS_MAXSTAGES],
        alpha_kills[D3DTSS_MAXSTAGES];
    int texture_stage = 0;
    do {
        saved_textures[texture_stage] = state_cache.textures[texture_stage];
        addresses[texture_stage][0] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_ADDRESSU];
        addresses[texture_stage][1] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_ADDRESSV];
        addresses[texture_stage][2] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_ADDRESSW];
        color_ops[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_COLOROP];
        color_args_0[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_COLORARG0];
        color_args_1[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_COLORARG1];
        color_args_2[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_COLORARG2];
        alpha_ops[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_ALPHAOP];
        alpha_args_0[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_ALPHAARG0];
        alpha_args_1[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_ALPHAARG1];
        alpha_args_2[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_ALPHAARG2];
        result_args[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_RESULTARG];
        transform_flags[texture_stage] =
            state_cache.texture_stage_states[texture_stage]
                                            [D3DTSS_TEXTURETRANSFORMFLAGS];
        texcoord_indexes[texture_stage] =
            state_cache
                .texture_stage_states[texture_stage][D3DTSS_TEXCOORDINDEX];
        alpha_kills[texture_stage] =
            state_cache.texture_stage_states[texture_stage][D3DTSS_ALPHAKILL];
        texture_stage++;
    } while (texture_stage < D3DTSS_MAXSTAGES);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE,
                                   D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    render_state_set_cached(D3DRS_FOGENABLE, 0);

    D3DTexture *warp = model_file_texture(*file, WARP_TEXTURE);
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2_inline(warp, 0);
    D3DDevice_SetRenderTarget(surface, NULL);
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    XGSetTextureHeader(
        description.Width, description.Height, 1, description.Format,
        &cave_distortion_frames[cave_distortion_frame], target->Data,
        linear_pitch(description.Format, description.Width));

    // the first texture coordinates scroll the noise. the next two use x and y
    // for distortion strength. their z components select the screen column and
    // vertically flipped row, respectively
    WarpVertex quad[4] = {
        {{-0.5F, 254.5F, 0.0F, 1.0F},
         0.0F,
         cave_distortion_scroll_offset,
         {WARP_REACH_ACROSS, 0.0F, 0.0F},
         {0.0F, WARP_REACH_DOWN, 0.0F},
         0.0F,
         0.0F},
        {{510.5F, 254.5F, 0.0F, 1.0F},
         WARP_NOISE_SPAN,
         cave_distortion_scroll_offset,
         {WARP_REACH_ACROSS, 0.0F, WARP_SCREEN_WIDTH},
         {0.0F, WARP_REACH_DOWN, 0.0F},
         1.0F,
         0.0F},
        {{-0.5F, -0.5F, 0.0F, 1.0F},
         0.0F,
         cave_distortion_scroll_offset + WARP_NOISE_SPAN,
         {WARP_REACH_ACROSS, 0.0F, 0.0F},
         {0.0F, WARP_REACH_DOWN, WARP_SCREEN_HEIGHT},
         0.0F,
         1.0F},
        {{510.5F, -0.5F, 0.0F, 1.0F},
         WARP_NOISE_SPAN,
         cave_distortion_scroll_offset + WARP_NOISE_SPAN,
         {WARP_REACH_ACROSS, 0.0F, WARP_SCREEN_WIDTH},
         {0.0F, WARP_REACH_DOWN, WARP_SCREEN_HEIGHT},
         1.0F,
         1.0F},
    };
    vertex_shader_set_cached_inline(WARP_VERTEX_FORMAT);
    pixel_shader_set_cached(cave_distortion_shader);
    // @hack redundant: these two states set again, to the same values
    render_state_set_cached(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    texture_set_cached(0, noise);
    texture_set_cached(1, noise);
    texture_set_cached(2, &cave_distortion_frames[cave_distortion_frame]);
    texture_set_cached(3, NULL);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSW, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSW, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(2, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(3, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(3, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(3, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 1);
    texture_stage_state_set_cached(2, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(2, D3DTSS_COLORARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(2, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(2, D3DTSS_TEXCOORDINDEX, 2);
    texture_stage_state_set_cached(3, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(3, D3DTSS_COLORARG0, D3DTA_CURRENT);
    texture_stage_state_set_cached(3, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(3, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(3, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(3, D3DTSS_ALPHAARG0, D3DTA_CURRENT);
    texture_stage_state_set_cached(3, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(3, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(3, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(3, D3DTSS_TEXCOORDINDEX, 3);
    D3DDevice_SetPixelShaderConstant(0, &cave_distortion_level.x, 1);
    if (cave_distortion_level.x > 1.0F) {
        cave_distortion_level.x = 1.0F;
    } else if (cave_distortion_level.x < 0.0F) {
        cave_distortion_level.x = 0.0F;
    }
    cave_distortion_level.y = cave_distortion_level.z =
        cave_distortion_level.w = cave_distortion_level.x;
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, quad, sizeof(WarpVertex));
    // @bug memory: surface goes untested. a heap with no room leaves it null
    D3DResource_Release(surface);
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(target);
    D3DResource_Release(depth);

    // @hack redundant: many of the states from here to the patches are set
    // again, to the warp's values
    vertex_shader_set_cached_inline(PATCH_VERTEX_FORMAT);
    pixel_shader_set_cached(saved_pixel_shader);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 0);
    texture_set_cached(0, warp);
    texture_set_cached(1, model_file_texture(*file, PATCH_TEXTURE));
    texture_set_cached(2, NULL);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSW, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_ALPHAARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_COUNT3 | D3DTTFF_PROJECTED);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX,
                                          D3DTSS_TCI_CAMERASPACEPOSITION);
    // project a view-space point into WARP_TEXTURE coordinates
    {
        __declspec(align(16)) Matrix projected;
        matrix_base_get(&projected);
        projected.m[8] = cave_distortion_offset_u;
        projected.m[9] = cave_distortion_offset_v;
        projected.m[0] = camera_matrices.projection.m[0] * 0.5F;
        projected.m[5] = camera_matrices.projection.m[5] * 0.5F;
        transform_set(D3DTS_TEXTURE0, &projected);
    }
    texture_stage_state_set_cached(1, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG0, D3DTA_CURRENT);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG1, D3DTA_CURRENT);
    texture_stage_state_set_cached(1, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAOP, D3DTOP_MODULATE2X);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG0, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
    texture_stage_state_set_cached(1, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 1);
    texture_stage_state_set_cached(1, D3DTSS_ALPHAKILL, D3DTALPHAKILL_ENABLE);
    texture_stage_state_set_cached(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached(2, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    __declspec(align(16)) Matrix facing;
    matrix_push_base_inline();
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    matrix_current_get(&facing);
    matrix_pop(1);
    transform_set_cached(D3DTS_VIEW, &camera_matrices.view);
    transform_set_cached(D3DTS_PROJECTION, &camera_matrices.projection);
    for (int point = 0; point < cave_distortion_point_count; point++) {
        if (!room_is_ready(cave_distortion_points[point].room)) {
            continue;
        }
        Vector at;
        vector_transform(&at, &cave_distortion_points[point].position,
                         &map_frames[map_frame_current].to_world);
        at.w = 1.0F;
        float alpha = cave_distortion_points[point].alpha;
        float distance = vector_distance(&at, &camera.position);
        if (distance < PATCH_NEAR) {
            float near_alpha = (distance - PATCH_NEAR / 2) * (2 / PATCH_NEAR);
            if (near_alpha < 0.0F) {
                near_alpha = 0.0F;
            }
            if (alpha > near_alpha) {
                alpha = near_alpha;
            }
        }
        render_state_set_cached(
            D3DRS_TEXTUREFACTOR,
            D3DCOLOR_ARGB((unsigned int)FLOAT_WORD((alpha * 255.0F)), 0xff,
                          0xff, 0xff));
        facing.m[12] = at.x;
        facing.m[13] = at.y;
        facing.m[14] = at.z;
        transform_set(D3DTS_WORLD, &facing);
        D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, cave_distortion_quad,
                                 sizeof(cave_distortion_quad[0]));
    }
    // @bug memory: state_cache retains stack addresses for base and, after a
    // patch, facing. reusing either address can skip a later transform update
    {
        __declspec(align(16)) Matrix base;
        matrix_base_get(&base);
        transform_set(D3DTS_TEXTURE0, &base);
    }

    for (unsigned int i = 0; i < SAVED_RENDER_STATES; i++) {
        render_state_set_cached(saved[i].state, saved[i].value);
    }
    vertex_shader_set_cached_inline(saved_vertex_shader);
    pixel_shader_set_cached(saved_pixel_shader);
    for (int texture_stage = 0; texture_stage < D3DTSS_MAXSTAGES;
         texture_stage++) {
        texture_set_cached(texture_stage, saved_textures[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_ADDRESSU,
                                       addresses[texture_stage][0]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_ADDRESSV,
                                       addresses[texture_stage][1]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_ADDRESSW,
                                       addresses[texture_stage][2]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_COLOROP,
                                       color_ops[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_COLORARG0,
                                       color_args_0[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_COLORARG1,
                                       color_args_1[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_COLORARG2,
                                       color_args_2[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_ALPHAOP,
                                       alpha_ops[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_ALPHAARG0,
                                       alpha_args_0[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_ALPHAARG1,
                                       alpha_args_1[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_ALPHAARG2,
                                       alpha_args_2[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_RESULTARG,
                                       result_args[texture_stage]);
        texture_stage_state_set_cached(texture_stage,
                                       D3DTSS_TEXTURETRANSFORMFLAGS,
                                       transform_flags[texture_stage]);
        texture_stage_state_set_cached_inline(texture_stage,
                                              D3DTSS_TEXCOORDINDEX,
                                              texcoord_indexes[texture_stage]);
        texture_stage_state_set_cached(texture_stage, D3DTSS_ALPHAKILL,
                                       alpha_kills[texture_stage]);
    }
    cave_distortion_frame = !cave_distortion_frame;
}

// queue at depth 0 in DRAW_FAR_FIRST. return 1 if uninitialized or disabled on
// this map and 0 otherwise
int cave_distortion_queue(Stage *stage)
{
    if (!cave_distortion_ready) {
        return 1;
    }
    if (map_current != MAP_CAVE && map_current != MAP_MISSION_67 &&
        map_current != MAP_MISSION_14 && map_current != MAP_MISSION_15) {
        return 1;
    }
    cave_distortion_file = stage->model->file;
    DrawItem item;
    item.argument = (DrawArgument)&cave_distortion_file;
    item.function = DRAW_CALLBACK(cave_distortion_draw);
    item.key.depth = 0.0F;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    return 0;
}

// undo a start. the last deletes the pixel shader. return 1 while starts
// remain, and 0 after the last
int cave_distortion_release(void)
{
    if (--cave_distortion_users > 0) {
        return 1;
    }
    D3DDevice_DeletePixelShader(cave_distortion_shader);
    cave_distortion_ready = 0;
    return 0;
}

// the meshes of the dock's particles, by kind
#define CAVE_01_DOCK_KIND_2_MESH 8
#define CAVE_01_DOCK_KIND_1_MESH 9
#define CAVE_01_DOCK_KIND_0_MESH 10
#define CAVE_01_DOCK_UNK_1C 11
// the textures of the dock's pass (stage/dock.h)
#define CAVE_01_PASS_SCROLLED_TEXTURE 29
#define CAVE_01_PASS_TEXTURE 30
// how far the scrolled texture moves down a draw, in texture coordinates
#define CAVE_01_PASS_SCROLL_V 0.005F

int cave_01_start(Stage *stage, StageMessage *message)
{
    int index = message->index;
    dock_take(stage, index);
    dock_particles_set_inline(stage, CAVE_01_DOCK_KIND_2_MESH,
                              CAVE_01_DOCK_KIND_1_MESH,
                              CAVE_01_DOCK_KIND_0_MESH, CAVE_01_DOCK_UNK_1C);
    dock_pass_set_inline(
        stage, model_texture(stage->model, CAVE_01_PASS_SCROLLED_TEXTURE),
        model_texture(stage->model, CAVE_01_PASS_TEXTURE));
    dock_pass_scroll_set(stage, 0, 0.0F, CAVE_01_PASS_SCROLL_V);
    reflector_start(stage->model->file, &cave_01_reflector);
    water_surface_take(stage, &cave_01_water_first, index);
    return 0;
}

int cave_01_end(Stage *stage)
{
    reflector_block_stop(stage, &cave_01_reflector);
    water_surface_drop(stage->model->file, cave_01_water_first.key);
    dock_release(stage);
    return 0;
}

// a CHAR_FURAU casts STG_CAVE_02's shadow with these meshes' first nodes
#define FURAU_FIRST_MESH 28
#define FURAU_MESHES 28
// how far back along shadow_direction the light stands from the unit, here and
// below
#define FURAU_EYE_DISTANCE 35.0F

int cave_02_shadow_want(void)
{
    int found = 0;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_FURAU &&
            unit->model) {
            found = PROJECTOR_START;
            cave_02_shadow_unit = i;
            cave_02_shadow.model = units[i].model->file;
            break;
        }
    }
    return found;
}

int cave_02_shadow_list(void)
{
    ShadowCaster casters[FURAU_MESHES + 1];
    ShadowCaster *end = shadow_casters_from_unit(
        casters, &units[cave_02_shadow_unit], FURAU_FIRST_MESH, FURAU_MESHES);
    end->model = 0;
    end->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

int cave_02_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &units[cave_02_shadow_unit].points[0]);
    shadow_light_behind(&eye, &point, &shadow_direction, FURAU_EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

// two units would cast STG_CAVE_04's shadow, each with a run of meshes. but it
// never starts, and nothing sets the units
#define CAVE_04_FIRST_MESH 25
#define CAVE_04_MESHES 23
#define CAVE_04_OTHER_FIRST_MESH 32
#define CAVE_04_OTHER_MESHES 32
#define CAVE_04_EYE_DISTANCE 35.0F

int cave_04_shadow_want(void)
{
    return 0;
}

int cave_04_shadow_list(void)
{
    ShadowCaster casters[CAVE_04_MESHES + CAVE_04_OTHER_MESHES + 1];
    ShadowCaster *end =
        shadow_casters_from_unit(casters, &units[cave_04_shadow_unit],
                                 CAVE_04_FIRST_MESH, CAVE_04_MESHES);
    end = shadow_casters_from_unit(end, &units[cave_04_shadow_other],
                                   CAVE_04_OTHER_FIRST_MESH,
                                   CAVE_04_OTHER_MESHES);
    end->model = 0;
    end->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

int cave_04_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &units[cave_04_shadow_unit].points[0]);
    shadow_light_behind(&eye, &point, &shadow_direction, CAVE_04_EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

// a CHAR_F_UNA casts STG_CAVE_05's shadow with these meshes' first nodes
#define F_UNA_FIRST_MESH 15
#define F_UNA_MESHES 15
#define F_UNA_AIM_PART 7 // the light looks at it
#define F_UNA_EYE_DISTANCE 50.0F

int cave_05_shadow_want(void)
{
    int found = 0;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_F_UNA &&
            unit->model) {
            found = PROJECTOR_START;
            cave_05_shadow_unit = i;
            cave_05_shadow.model = units[i].model->file;
            break;
        }
    }
    return found;
}

int cave_05_shadow_list(void)
{
    ShadowCaster casters[F_UNA_MESHES + 1];
    ShadowCaster *end = shadow_casters_from_unit(
        casters, &units[cave_05_shadow_unit], F_UNA_FIRST_MESH, F_UNA_MESHES);
    end->model = 0;
    end->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

int cave_05_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &units[cave_05_shadow_unit].points[F_UNA_AIM_PART]);
    shadow_light_behind(&eye, &point, &shadow_direction, F_UNA_EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

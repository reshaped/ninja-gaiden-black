// the light and glows of STG_MAKAI_01, the tilting map of _11, and the drops of
// _21 and _22. _22 also has a strip and a pulse

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "camera/rig.h"
#include "camera/view.h"
#include "character/state.h"
#include "game/play.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "lighting/effect_light.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "map/ids.h"
#include "math/angle.h"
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
#include "model/node_slot.h"
#include "model/stage_mesh.h"
#include "object/drive.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/segment_strip.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "screen/shade.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "sound/play.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/makai.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/makai/values.inc"

#define REPEATED_SOUND (SOUND_BANK_MAP | MAP_MAKAI << 8)
#define SOUND_PERIOD 120 // in unpaused steps

#define SHADE_TEXTURE 55 // the first of the shade's three

// STG_MAKAI_21's drops rise outside SCENE_MAKAI_21_SPRAYS. _22's always fall
#define DROP_RADIUS 30.0F // about the world's y axis
#define DROP_FALL_START 50.0F
#define DROP_RISE_START (-25.0F)
#define DROP_COURSE (DROP_FALL_START - DROP_RISE_START)
#define DROP_LIFE 300

#define GLOWS 3

struct MeshNode {
    int mesh;
    ModelNode *node;
};

void makai_11_tilt_step(void);
void makai_drops_start(Stage *stage, StageMessage *message);
void makai_drops_emit(Stage *stage, StageMessage *message);
int makai_s_kot_shadow_want(void);
int makai_s_kot_shadow_list(void);
int makai_s_kot_shadow_draw(void);
int makai_11_shadow_want(void);
int makai_11_shadow_list(void);
int makai_11_shadow_draw(void);
int makai_22_pulse_step(void);
void makai_22_strip_ends_update(Stage *stage);
void makai_22_shade_and_strip_draw(Stage *stage);
void makai_22_strip_start(Stage *stage);

// no handler steps this shadow, so it is never cast
ShadowProjector makai_s_kot_shadow = {NULL,
                                      MAKAI_S_KOT_SHADOW_IMAGE,
                                      (ProjectorTest)makai_s_kot_shadow_want,
                                      (ProjectorTest)makai_s_kot_shadow_list,
                                      (ProjectorTest)makai_s_kot_shadow_draw,
                                      NULL};

ShadowProjector makai_11_shadow = {NULL,
                                   MAKAI_11_SHADOW_IMAGE,
                                   (ProjectorTest)makai_11_shadow_want,
                                   (ProjectorTest)makai_11_shadow_list,
                                   (ProjectorTest)makai_11_shadow_draw,
                                   NULL};

MeshNode makai_01_glows[GLOWS] = {
#include "stage/set/makai/makai_01_glows.inc"
};

// the light follows the first CHAR_MARUB. its red channel flickers
PointLight makai_01_light = {
#include "stage/set/makai/makai_01_light.inc"
};

// the index of the effect light, or -1 if none was free
int makai_01_light_index = MAKAI_01_LIGHT_INDEX_INITIAL;

unsigned short makai_22_strip_mesh = MAKAI_22_STRIP_MESH_INITIAL;

ModelNode *makai_22_strip_node;

// 1 if the last step placed the strip, for a CHAR_REI in play
unsigned char makai_22_strip_ready;

// the stage's receiver rules, for both buffers
unsigned short makai_11_rules[47] = {
#include "stage/set/makai/makai_11_rules.inc"
};

// the shadows' casters, by index in units
int makai_s_koh_unit;

int makai_11_shadow_unit;

int makai_s_kot_unit;

SegmentStrip makai_22_strip;

ModelNode *makai_01_node = 0;

Unit *makai_11_marub = 0;

Vector makai_shade_constant = {0};

Vector makai_shade_tint = {0};

ParticleList *makai_21_drops = 0;

ParticleList *makai_22_drops = 0;

// start the next pulse when the countdown goes negative
int makai_22_pulse_countdown = 0;

ParticleList *makai_21_scene_2c_sprays = 0;

ParticleList *makai_22_scene_2d_sprays = 0;

ParticleList *makai_22_scene_5d_drops = 0;

ParticleList *makai_22_scene_3a_ring = 0;

unsigned int makai_11_sound_steps;

unsigned int makai_01_sound_steps;

// the address of the stage's list, or null for a stage with no drops
static inline ParticleList **makai_drops(StageMessage *message)
{
    switch (message->id) {
    case STG_MAKAI_21:
        return &makai_21_drops;
    case STG_MAKAI_22:
        return &makai_22_drops;
    }
    return 0;
}

static inline void makai_drops_end(StageMessage *message)
{
    ParticleList **list = makai_drops(message);
    // @hack spelling: the null test reads 0 == list rather than !list
    if (0 == list) {
        return;
    }
    if (*list) {
        particle_list_free(*list);
        *list = 0;
    }
}

int makai_01_step(Stage *stage, StageMessage *message)
{
    if (!world_paused) {
        if (makai_01_sound_steps % SOUND_PERIOD == 0) {
            bank_sound_start(REPEATED_SOUND, SOUND_NO_UNIT);
        }
        makai_01_sound_steps++;
    }
    return 0;
}

#define LIGHT_SCENE 0x5f
#define LIGHT_OTHER_SCENE 0x69
#define LIGHT_STEPS 900
#define LIGHT_PART 8 // of the first CHAR_MARUB
#define LIGHT_POINT 0.504F, 0.014F, 0.046F // in the part's space
#define GLOWS_TOWARD_CAMERA 0.2F // from the light

// the light's red swings about 1 by a slow sine, and flickers by another, 29.5
// times as fast
int makai_01_draw(Stage *stage, StageMessage *message)
{
    if (scene_current != LIGHT_SCENE && scene_current != LIGHT_OTHER_SCENE) {
        return 0;
    }
    if (scene_clock > LIGHT_STEPS) {
        return 0;
    }
    matrix_load_base();
    matrix_scale(0.8F, 0.8F, 0.8F);
    struct {
        Vector offset;
        Matrix place;
    } draw;
    matrix_current_get(&draw.place);
    // @bug memory: a full matrix pool gives the node a null matrix, here and in
    // the glows' loop. model_node_light and node_mesh_queue read through it
    makai_01_node->matrix = matrix_pool_add(&draw.place);
    makai_01_node->alpha = 1.0F;
    if (!world_paused) {
        model_node_light(stage->model, makai_01_node);
    }
    node_mesh_queue(stage->model, makai_01_node, DRAW_GROUP_FRAME);
    int *const &light_index = &makai_01_light_index;
    // @bug logic: a hold or a file wait can keep scene_clock at 0 for several
    // draws. each takes another light, and only the last one's index is kept
    if (scene_clock == 0) {
        *light_index = effect_light_take(&makai_01_light, LIGHT_STEPS);
    }
    matrix_load_base();
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    // @hack link: the scale sits in a local. passing three literals puts
    // matrix_scale in line
    float scale = 0.5F;
    matrix_scale(scale, scale, scale);
    matrix_current_get(&draw.place);
    for (int i = 0; i < UNITS; i++) {
        if ((units[i].kind == CHAR_MARUB) &
            (units[i].family == UNIT_CHARACTER)) {
            matrix_stack_push();
            matrix_load_at(units[i].matrices, units[i].position);
            matrix_product(&matrix_current,
                           &units[i].matrices[UNIT_OWN_MATRICES + LIGHT_PART],
                           &matrix_current);
            Vector &offset = draw.offset;
            vector_set(&offset, LIGHT_POINT, 1.0F);
            float *to = &draw.place.m[12];
            const float *from = &offset.x;
            matrix_current_transform_point(to, from);
            draw.place.m[15] = 1.0F;
            makai_01_light.position[0] = draw.place.m[12];
            makai_01_light.position[1] = draw.place.m[13];
            makai_01_light.position[2] = draw.place.m[14];
            float degrees = (float)scene_clock;
            float fast = 29.5F * degrees;
            makai_01_light.color[0] =
                sin(angle_radians(angle_from_degrees_by_reciprocal(degrees))) *
                    0.75F +
                sin(angle_radians(angle_from_degrees_by_reciprocal(fast))) *
                    0.125F +
                1.0F;
            effect_light_set(makai_01_light_index, &makai_01_light);
            offset.x = camera.position.x - draw.place.m[12];
            offset.y = camera.position.y - draw.place.m[13];
            offset.z = camera.position.z - draw.place.m[14];
            vector_set_length(&offset, &offset, GLOWS_TOWARD_CAMERA);
            draw.place.m[12] = offset.x + draw.place.m[12];
            draw.place.m[13] = offset.y + draw.place.m[13];
            draw.place.m[14] = offset.z + draw.place.m[14];
            matrix_pop(1);
            break;
        }
    }
    for (unsigned int i = 0; i < GLOWS; i++) {
        ModelNode *glow = makai_01_glows[i].node;
        glow->matrix = matrix_pool_add(&draw.place);
        glow->alpha = 0.25F;
        if (!world_paused) {
            model_node_light(stage->model, glow);
            if (glow->animations) {
                texture_animations_tick(glow->animations);
            }
            texture_animations_queue(&glow->states, glow->animations);
        }
        node_mesh_queue(stage->model, glow, DRAW_GROUP_FRAME);
    }
    return 0;
}

#define MAKAI_01_MESH 0x37

int makai_01_start(Stage *stage)
{
    // @bug memory: model_node_add returns null when no node is free. the draw
    // writes through it, and the end hands it to node_remove to read through
    makai_01_node = model_node_add(stage->model, MAKAI_01_MESH);
    for (unsigned int i = 0; i < GLOWS; i++) {
        makai_01_glows[i].node =
            model_node_add(stage->model, makai_01_glows[i].mesh);
    }
    return 0;
}

int makai_01_end(Stage *stage)
{
    model_node_remove(stage->model, makai_01_node);
    makai_01_node = 0;
    for (unsigned int i = 0; i < GLOWS; i++) {
        model_node_remove(stage->model, makai_01_glows[i].node);
        makai_01_glows[i].node = 0;
    }
    return 0;
}

int makai_11_step(Stage *stage, StageMessage *message)
{
    makai_11_tilt_step();
    shadow_projector_step(&makai_11_shadow, 0);
    if (!world_paused) {
        if (makai_11_sound_steps % SOUND_PERIOD == 0) {
            bank_sound_start(REPEATED_SOUND, SOUND_NO_UNIT);
        }
        makai_11_sound_steps++;
    }
    return 0;
}

int makai_11_draw(Stage *stage, StageMessage *message)
{
    makai_11_marub_draw();
    return 0;
}

int makai_11_start(Stage *stage)
{
    stage_shadow_rules_set(stage, makai_11_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, makai_11_rules, SHADOW_BUFFER_CASTER);
    const unsigned short meshes[2] = {0x17, 0x18};
    for (unsigned int i = 0; i < 2; i++) {
        stage_mesh_stencil_set(stage, meshes[i], STENCIL_RECEIVES_SHADOW);
    }
    shadow_mode = SHADOW_MODE_IDLE;
    makai_11_marub = 0;
    return 0;
}

int makai_11_end(Stage *stage)
{
    shadow_projector_end(&makai_11_shadow, 0);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    if (makai_11_marub) {
        node_slots_release(makai_11_marub->model);
    }
    return 0;
}

// the map stays level while the player is within TILT_FREE of its middle along
// z. past that, it tilts by up to TILT_DEGREES over the next TILT_LENGTH
#define TILT_FREE 15.0F
#define TILT_LENGTH 8.0F
#define TILT_DEGREES 60.0F
// tilt around a line parallel to z. the x offset has the opposite sign to
// the player's z displacement. height rises from PIVOT_HEIGHT by PIVOT_RISE
// plus a sine term that peaks halfway through the tilt
#define PIVOT_X_SHARE 0.7F
#define PIVOT_HEIGHT 5.0F
#define PIVOT_RISE 2.0F

void makai_11_tilt_step(void)
{
    if (stages[player_stage_index].id != STG_MAKAI_11) {
        return;
    }
    matrix_stack_push();
    matrix_load_inverse(&map_frames[map_frame_current].to_world);
    float share; // the tilt's share of TILT_DEGREES, from -1 to 1
    {
        Vector at;
        matrix_current_transform_point(&at.x, units[0].position);
        if (at.z > TILT_FREE) {
            share = (at.z - TILT_FREE) * (1.0F / TILT_LENGTH);
        } else if (-TILT_FREE > at.z) {
            share = (at.z + TILT_FREE) * (1.0F / TILT_LENGTH);
        } else {
            share = 0.0F;
        }
    }
    if (share > 1.0F) {
        share = 1.0F;
    } else if (-1.0F > share) {
        share = -1.0F;
    }
    matrix_pop(1);
    float degrees = share * TILT_DEGREES;
    int angle = angle_from_degrees_by_reciprocal(degrees);
    matrix_push_base();
    float along;
    if (0.0F > share) {
        along = share * TILT_LENGTH - TILT_FREE;
    } else {
        along = share * TILT_LENGTH + TILT_FREE;
    }
    // @hack redundant: the base loaded again after matrix_push_base, and three
    // reads of it that nothing uses
    matrix_copy_inline(&matrix_current, &matrix_base);
    (void)matrix_current.m[8];
    (void)matrix_current.m[0];
    (void)matrix_current.m[1];
    matrix_translate_xyz_inline(along * -PIVOT_X_SHARE,
                                sin(float_abs(share) * HALF_TURN_RADIANS) +
                                    float_abs(share) * PIVOT_RISE +
                                    PIVOT_HEIGHT,
                                0.0F);
    matrix_rotate_z(angle);
    matrix_translate_xyz_inline(along * PIVOT_X_SHARE,
                                -(sin(float_abs(share) * HALF_TURN_RADIANS) +
                                  float_abs(share) * PIVOT_RISE + PIVOT_HEIGHT),
                                0.0F);
    // undo all earlier rebases recorded in moved before applying the new tilt
    Matrix tilt;
    Matrix moved;
    matrix_current_get(&tilt);
    matrix_load_inverse(&map_frames[map_frame_current].to_world_kept);
    matrix_product(&matrix_current, &map_frames[map_frame_current].to_world,
                   &matrix_current);
    matrix_current_get(&moved);
    matrix_load_inverse(&moved);
    matrix_product(&matrix_current, &tilt, &matrix_current);
    matrix_current_get(&tilt);
    // a rebase moves every stage and unit, so a near identity is skipped
    float difference = 0.0F;
    matrix_base_get(&moved);
    for (int i = 0; i < 16; i++) {
        float d = tilt.m[i] - moved.m[i];
        difference += d * d;
    }
    if (difference > 1e-6F) {
        map_frame_rebase(&tilt);
    }
    matrix_stack_pop();
}

int makai_21_step(Stage *stage, StageMessage *message)
{
    rocks_step();
    makai_21_scene_2c_sprays_emit(stage);
    makai_drops_emit(stage, message);
    return 0;
}

#define SHADE_STEPS 210
#define SHADE_PRESET 0x29

int makai_21_draw(Stage *stage)
{
    if (scene_current == SCENE_MAKAI_21_SPRAYS && scene_clock <= SHADE_STEPS) {
        vector_set(&makai_shade_constant, 0.4F, 0.4F, 0.4F, 1.0F);
        vector_set(&makai_shade_tint, 0.8F, 0.8F, 0.8F, 1.0F);
        screen_shade_set(&makai_shade_tint, &makai_shade_constant,
                         model_texture(stage->model, SHADE_TEXTURE),
                         model_texture(stage->model, SHADE_TEXTURE + 1),
                         model_texture(stage->model, SHADE_TEXTURE + 2));
        return 0;
    }
    screen_shade_set_preset(SHADE_PRESET,
                            model_texture(stage->model, SHADE_TEXTURE),
                            model_texture(stage->model, SHADE_TEXTURE + 1),
                            model_texture(stage->model, SHADE_TEXTURE + 2));
    return 0;
}

int makai_21_start(Stage *stage, StageMessage *message)
{
    ParticleList *list = particle_list_take(
        stage->model, PARTICLE_DRAW_ANIMATED, emitter_particle_step, 0);
    makai_21_scene_2c_sprays = list;
    if (list) {
        list->wind = 0.0F;
        list->meshes_end = PARTICLE_MESHES_REMOVE;
        list->last_index_limit *= 2;
    }
    makai_drops_start(stage, message);
    return 0;
}

int makai_21_end(Stage *stage, StageMessage *message)
{
    if (makai_21_scene_2c_sprays) {
        particle_list_free(makai_21_scene_2c_sprays);
    }
    makai_21_scene_2c_sprays = 0;
    makai_drops_end(message);
    return 0;
}

int makai_22_step(Stage *stage, StageMessage *message)
{
    makai_22_strip_ends_update(stage);
    makai_22_scene_5d_drops_emit(stage);
    makai_22_scene_3a_ring_emit(stage);
    makai_22_scene_2e_step(stage);
    makai_drops_emit(stage, message);
    makai_22_scene_2d_sprays_emit(stage);
    makai_22_pulse_step();
    return 0;
}

int makai_22_draw(Stage *stage, StageMessage *message)
{
    makai_22_shade_and_strip_draw(stage);
    makai_22_scene_2e_draw(stage);
    return 0;
}

int makai_22_start(Stage *stage, StageMessage *message)
{
    shadow_mode = SHADOW_MODE_IDLE;
    makai_22_strip_start(stage);
    ParticleList *list = particle_list_take(
        stage->model, PARTICLE_DRAW_ANIMATED, makai_22_scene_5d_drop_step, 0);
    makai_22_scene_5d_drops = list;
    if (list) {
        list->wind = 0.0F;
        list->meshes_end = PARTICLE_MESHES_REMOVE;
    }
    list = particle_list_take(stage->model, PARTICLE_DRAW_ANIMATED,
                              makai_22_scene_3a_particle_step, 0);
    makai_22_scene_3a_ring = list;
    if (list) {
        list->wind = 0.0F;
        list->meshes_end = PARTICLE_MESHES_REMOVE;
    }
    makai_22_scene_2e_start(stage);
    makai_drops_start(stage, message);
    list = particle_list_take(stage->model, PARTICLE_DRAW_ANIMATED,
                              emitter_particle_step, 0);
    makai_22_scene_2d_sprays = list;
    if (list) {
        list->wind = 0.0F;
        list->meshes_end = PARTICLE_MESHES_REMOVE;
        list->last_index_limit *= 2;
    }
    makai_22_pulse_countdown = 0;
    return 0;
}

int makai_22_end(Stage *stage, StageMessage *message)
{
    model_node_remove(stage->model, makai_22_strip_node);
    if (makai_22_scene_5d_drops) {
        particle_list_free(makai_22_scene_5d_drops);
        makai_22_scene_5d_drops = 0;
    }
    if (makai_22_scene_3a_ring) {
        particle_list_free(makai_22_scene_3a_ring);
        makai_22_scene_3a_ring = 0;
    }
    makai_22_scene_2e_end(stage);
    makai_drops_end(message);
    if (makai_22_scene_2d_sprays) {
        particle_list_free(makai_22_scene_2d_sprays);
    }
    makai_22_scene_2d_sprays = 0;
    return 0;
}

#define SPLASH_HEIGHT (-19.4F) // in the world
#define SPLASHES 4

// step a drop, or a splash, which goes on the drop's own list. both fade in
// over the first tenth of their life and out over the last fifth
//
extern "C" void makai_drop_step(ParticleList *list, Particle *drop)
{
    int life = drop->life;
    float alpha;
    if (life / 10 > drop->signed_age) {
        alpha = drop->age * (1.0F / life) * 10.0F;
    } else if (life * 4 / 5 < drop->signed_age) {
        alpha = (1.0F - drop->age * (1.0F / life)) * 5.0F;
    } else {
        alpha = 1.0F;
    }
    if (alpha > 1.0F) {
        alpha = 1.0F;
    } else if (0.0F > alpha) {
        alpha = 0.0F;
    }
    drop->alpha = alpha;
    if (drop->mesh == SPRAY_MESH || drop->mesh == FALLING_SPRAY_MESH) {
        return;
    }
    drop->velocity.y =
        drop->velocity.y > DROP_SPEED_MOST ? DROP_SPEED_MOST : drop->velocity.y;
    drop->velocity.y = -DROP_SPEED_MOST > drop->velocity.y ? -DROP_SPEED_MOST
                                                           : drop->velocity.y;
    if (scene_current == SCENE_MAKAI_21_SPRAYS) {
        drop->fall = DROP_FALL;
    }
    // @bug arithmetic: at top speed the velocity clamp underestimates the
    // previous height by DROP_FALL * PARTICLE_FALL_RATE. a drop less than
    // that far above SPLASH_HEIGHT can cross it without a splash
    if (0.0F > drop->velocity.y && SPLASH_HEIGHT > drop->position.y &&
        drop->position.y - drop->velocity.y > SPLASH_HEIGHT) {
        Vector spread = {0.0F};
        Particle splash;
        particle_reset(&splash);
        // @hack redundant: color and alpha stored as particle_reset set them
        splash.model = drop->model;
        splash.trail_count = 0;
        splash.color = OPAQUE_WHITE;
        splash.meshes = 0;
        splash.kind = 0;
        splash.alpha = 1.0F;
        splash.mesh = SPRAY_MESH;
        splash.fall = 0.0F;
        splash.faces_camera = 1;
        for (int i = 0; i < SPLASHES; i++) {
            splash.life = rand() % 40 + 40;
            vector_copy3(&splash.position, &drop->position);
            splash.velocity.y = (random_fraction() + 0.5F) * 0.025F;
            splash.velocity.x = (random_fraction() - 0.5F) * 0.025F;
            splash.velocity.z = (random_fraction() - 0.5F) * 0.025F;
            splash.size.x = splash.size.y = splash.size.z =
                (random_fraction() - 0.5F) * 2.0F + 3.0F;
            splash.spin.z = (random_fraction() - 0.5F) * DEGREES_TO_RADIANS;
            particle_emit(list, &splash, &spread.x);
        }
    }
}

// fill an eighth of the list, so that the stage starts with drops in the air.
// each is partway along its course, with that share of its life gone
void makai_drops_start(Stage *stage, StageMessage *message)
{
    ParticleList **list = makai_drops(message);
    // @hack spelling: both early returns compare against 0 on the left. the
    // equivalent tests are !list and !*list
    if (0 == list) {
        return;
    }
    if (!*list) {
        *list = particle_list_take(stage->model, PARTICLE_DRAW_ANIMATED,
                                   makai_drop_step, 0);
    }
    if (0 == *list) {
        return;
    }
    (*list)->wind = 0.0F;
    (*list)->meshes_end = PARTICLE_MESHES_REMOVE;
    (*list)->last_index_limit *= 2;
    for (int i = 0; i < (*list)->last_index_limit / 8; i++) {
        Vector spread = {0.0F};
        Particle drop;
        particle_reset(&drop);
        // @hack redundant: color, faces_camera, alpha, velocity and spin.z
        // stored as particle_reset leaves them
        drop.life = DROP_LIFE;
        drop.trail_count = 0;
        drop.color = OPAQUE_WHITE;
        drop.model = stage->model;
        drop.meshes = 0;
        drop.kind = DROP_KIND;
        drop.faces_camera = 0;
        drop.alpha = 1.0F;
        drop.mesh = rand() % DROP_MESHES + DROP_FIRST_MESH;
        int angle = rand() * (ANGLE_TURN / (RAND_MAX + 1));
        float distance = random_fraction() * DROP_RADIUS;
        float course = random_fraction();
        angle_sin_cos_single(angle, &drop.position.x, &drop.position.z);
        drop.position.x *= distance;
        drop.position.z *= distance;
        if (message->id == STG_MAKAI_21 &&
            scene_current != SCENE_MAKAI_21_SPRAYS) {
            drop.position.y = course * DROP_COURSE + DROP_RISE_START;
            drop.fall = -DROP_FALL;
        } else {
            drop.position.y = DROP_FALL_START - course * DROP_COURSE;
            drop.fall = DROP_FALL;
        }
        drop.life += (short)(course * -DROP_LIFE);
        drop.velocity.x = drop.velocity.y = drop.velocity.z = 0.0F;
        drop.size.x = drop.size.y = drop.size.z =
            (random_fraction() + 1.0F) * DROP_SIZE;
        drop.angles.y = random_fraction() * TURN_RADIANS;
        drop.spin.x = (random_fraction() - 0.5F) * DROP_SPIN;
        drop.spin.y = (random_fraction() - 0.5F) * DROP_SPIN;
        drop.spin.z = 0.0F;
        drop.holds_nodes = 1;
        drop.nodes[0] =
            node_add(drop.model->file, &drop.model->nodes, drop.mesh);
        drop.node_count = 1;
        drop.sizes_nodes = 1;
        matrix_base_get(&drop.node_matrices[0]);
        // @hack redundant: on failure particle_emit clears drop.nodes[0],
        // so this cleanup never runs
        if (!particle_emit(*list, &drop, &spread.x) && drop.nodes[0]) {
            model_node_remove(stage->model, drop.nodes[0]);
        }
    }
}

void makai_drops_emit(Stage *stage, StageMessage *message)
{
    if (world_paused) {
        return;
    }
    ParticleList **list = makai_drops(message);
    if (!list) {
        return;
    }
    if (rand() % 8 != 0) {
        return;
    }
    Vector spread = {0.0F};
    Particle drop;
    particle_reset(&drop);
    // @hack redundant: color, faces_camera, alpha, velocity and spin.z stored
    // as particle_reset leaves them
    drop.life = DROP_LIFE;
    drop.trail_count = 0;
    drop.color = OPAQUE_WHITE;
    drop.model = stage->model;
    drop.meshes = 0;
    drop.kind = DROP_KIND;
    drop.faces_camera = 0;
    drop.alpha = 1.0F;
    drop.mesh = rand() % DROP_MESHES + DROP_FIRST_MESH;
    int angle = rand() * (ANGLE_TURN / (RAND_MAX + 1));
    float distance = random_fraction() * DROP_RADIUS;
    angle_sin_cos_single(angle, &drop.position.x, &drop.position.z);
    drop.position.x *= distance;
    drop.position.z *= distance;
    if (message->id == STG_MAKAI_21 && scene_current != SCENE_MAKAI_21_SPRAYS) {
        drop.position.y = DROP_RISE_START;
        drop.fall = -DROP_FALL;
    } else {
        drop.position.y = DROP_FALL_START;
        drop.fall = DROP_FALL;
    }
    drop.velocity.z = 0.0F;
    drop.velocity.x = 0.0F;
    drop.velocity.y = 0.0F;
    drop.size.x = drop.size.y = drop.size.z =
        (random_fraction() + 1.0F) * DROP_SIZE;
    drop.angles.y = random_fraction() * TURN_RADIANS;
    drop.spin.x = (random_fraction() - 0.5F) * DROP_SPIN;
    drop.spin.y = (random_fraction() - 0.5F) * DROP_SPIN;
    drop.spin.z = 0.0F;
    drop.holds_nodes = 1;
    drop.nodes[0] = node_add(drop.model->file, &drop.model->nodes, drop.mesh);
    drop.node_count = 1;
    drop.sizes_nodes = 1;
    matrix_base_get(&drop.node_matrices[0]);
    // @hack redundant: particle_emit clears drop.nodes[0] on failure
    if (!particle_emit(*list, &drop, &spread.x) && drop.nodes[0]) {
        model_node_remove(stage->model, drop.nodes[0]);
    }
}

// find the last CHAR_S_KOT and CHAR_S_KOH in play with a model. with no
// CHAR_S_KOH, makai_s_koh_unit stays as it was
int makai_s_kot_shadow_want(void)
{
    int found = 0;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER) {
            if (unit->kind == CHAR_S_KOT && unit->model) {
                found = PROJECTOR_START;
                makai_s_kot_unit = i;
                makai_s_kot_shadow.model = units[makai_s_kot_unit].model->file;
            }
            if (unit->kind == CHAR_S_KOH && unit->model) {
                makai_s_koh_unit = i;
            }
        }
    }
    return found;
}

// the runs of meshes whose first nodes cast
#define S_KOT_FIRST_MESH 31
#define S_KOT_MESHES 31
#define S_KOH_FIRST_MESH 2
#define S_KOH_MESHES 2

int makai_s_kot_shadow_list(void)
{
    ShadowCaster list[S_KOT_MESHES + S_KOH_MESHES + 1];
    ShadowCaster *at = shadow_casters_from_unit(list, &units[makai_s_kot_unit],
                                                S_KOT_FIRST_MESH, S_KOT_MESHES);
    at = shadow_casters_from_unit(at, &units[makai_s_koh_unit],
                                  S_KOH_FIRST_MESH, S_KOH_MESHES);
    at->model = 0;
    at->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

#define S_KOT_EYE_DISTANCE 35.0F

int makai_s_kot_shadow_draw(void)
{
    Vector target;
    Vector eye;
    vector_copy3(&target, &units[makai_s_kot_unit].points[0]);
    shadow_light_behind(&eye, &target, &shadow_direction, S_KOT_EYE_DISTANCE);
    shadow_light_store(&eye, &target);
    shadow_casters_update();
    return 1;
}

// always 0, so the shadow's list and draw never run. nothing sets the
// makai_11_shadow_unit they read
int makai_11_shadow_want(void)
{
    return 0;
}

#define MAKAI_11_FIRST_MESH 27
#define MAKAI_11_MESHES 27

int makai_11_shadow_list(void)
{
    ShadowCaster list[MAKAI_11_MESHES + 1];
    ShadowCaster *at =
        shadow_casters_from_unit(list, &units[makai_11_shadow_unit],
                                 MAKAI_11_FIRST_MESH, MAKAI_11_MESHES);
    at->model = 0;
    at->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

int makai_11_shadow_draw(void)
{
    Vector target;
    Vector eye;
    vector_copy3(&target, &units[makai_11_shadow_unit].points[0]);
    shadow_light_behind(&eye, &target, &shadow_direction, SHADOW_EYE_DISTANCE);
    shadow_light_store(&eye, &target);
    shadow_casters_update();
    return 1;
}

// a pulse moves the camera's eye and target up and down as one, and rumbles the
// player's pad
#define PULSE_PERIOD 8 // in steps
#define PULSE_AMPLITUDE 0.036F
#define PULSE_STEPS 320
#define PULSE_RUMBLE 0x244

#define WAVES_STOPPED_SCENE 0x36

// pulse every PULSE_STEPS + 2 steps outside scenes. scene steps leave the count
// unchanged and return 1. callers ignore the result
int makai_22_pulse_step(void)
{
    if (world_paused) {
        return 1;
    }
    if (scene_current == WAVES_STOPPED_SCENE) {
        if (scene_clock > 2) {
            return 1;
        }
        camera_rig_waves_set(camera_system.current, 0);
    }
    if (scene_current != SCENE_NONE) {
        return 1;
    }
    if (units[0].family != UNIT_CHARACTER) {
        return 1;
    }
    if (units[0].record >= CHARACTERS) {
        return 1;
    }
    if (!character_states[units[0].record].enabled) {
        return 1;
    }
    if (makai_22_pulse_countdown < 0) {
        CameraWaveSettings wave;
        memset(&wave, 0, sizeof(wave));
        // @hack redundant: origin.w cleared again after the memset
        wave.origin.w = 0.0F;
        wave.mask = 1 << CAMERA_WAVE_TARGET_UP | 1 << CAMERA_WAVE_EYE_UP;
        wave.period = PULSE_PERIOD;
        wave.steps = PULSE_STEPS;
        wave.amplitude = PULSE_AMPLITUDE;
        wave.scale_from = 1.0F;
        wave.scale_to = 1.0F;
        wave.jitter = 0.2F;
        camera_rig_waves_set(camera_system.current, &wave);
        makai_22_pulse_countdown = PULSE_STEPS;
        rumble_request_set(player_pads[0], PULSE_RUMBLE, RUMBLE_BACKGROUND,
                           RUMBLE_NO_OWNER, 0);
    } else {
        makai_22_pulse_countdown--;
    }
    return 0;
}

// the strip's ends
#define REI_PART 7 // of the first CHAR_REI
#define REI_POINT -0.24F, 0.048F, 0.009F // in the part's space
#define FRAME_POINT -21.47F, 150.0F, -16.9F // in the stage's map frame

void makai_22_strip_ends_update(Stage *stage)
{
    makai_22_strip_ready = 0;
    int i;
    for (i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_REI) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    matrix_stack_push();
    matrix_load_at(&units[i].matrices[0], units[i].position);
    matrix_product(&matrix_current,
                   &units[i].matrices[UNIT_OWN_MATRICES + REI_PART],
                   &matrix_current);
    Vector rei_point = {REI_POINT};
    matrix_current_transform_point(&makai_22_strip.start.x, &rei_point.x);
    Vector frame_point = {FRAME_POINT};
    matrix_load(&map_frames[stage->map_frame].to_world);
    matrix_current_transform_point(&makai_22_strip.end.x, &frame_point.x);
    makai_22_strip_ready = 1;
    matrix_stack_pop();
}

#define SHADE_WAIT 120

void makai_22_shade_and_strip_draw(Stage *stage)
{
    if (scene_current != SCENE_MAKAI_22_FALL || scene_clock > SHADE_WAIT) {
        vector_set(&makai_shade_constant, 0.2F, 0.2F, 0.2F, 1.0F);
        vector_set(&makai_shade_tint, 0.4F, 0.4F, 0.4F, 1.0F);
        screen_shade_set(&makai_shade_tint, &makai_shade_constant,
                         model_texture(stage->model, SHADE_TEXTURE),
                         model_texture(stage->model, SHADE_TEXTURE + 1),
                         model_texture(stage->model, SHADE_TEXTURE + 2));
    }
    if (makai_22_strip_ready) {
        makai_22_strip.model = stage->model;
        makai_22_strip.node = makai_22_strip_node;
        segment_strip_queue(&makai_22_strip);
    }
}

// hide the node's materials. its own draw then only sets their states, and the
// strip draws the mesh along its segment
void makai_22_strip_start(Stage *stage)
{
    // @bug memory: model_node_add returns null when the pool is full. reading
    // the node's list below then dereferences null
    makai_22_strip_node = model_node_add(stage->model, makai_22_strip_mesh);
    Model *model = node_list_model(makai_22_strip_node->list);
    Mesh *mesh = model_file_mesh(model->file, makai_22_strip_mesh);
    for (int i = 0; i < mesh->part_count_signed; i++) {
        mesh->parts[i].material->shown = 0;
    }
}

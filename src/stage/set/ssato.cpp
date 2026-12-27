// the STG_SSATO_ stages' shadows, dock, water and zone sounds, and
// STG_SSATO_14's flicker on the SOBJ_SS_ORB and a weapon

#include <stddef.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/water.h"
#include "effect/wind.h"
#include "game/play.h"
#include "lighting/effect_light.h"
#include "lighting/lighting.h"
#include "map/frame.h"
#include "map/ids.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/reflector.h"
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
#include "stage/set/casters.h"
#include "stage/set/ssato.h"
#include "stage/set/suiro.h"
#include "stage/stage.h"
#include "stage/zone.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/ssato/values.inc"

#define SSATO_99_ZONE_SOUND                                                    \
    (BANK_SOUND_NUMBER(SOUND_BANK_MAP, MAP_SSATO_00, 0) | SOUND_KEPT)
#define SSATO_98_ZONE_SOUND                                                    \
    (BANK_SOUND_NUMBER(SOUND_BANK_MAP, MAP_SSATO_02, 2) | SOUND_KEPT)

#define QUARTER_TURNS_PER_RADIAN (1.0F / QUARTER_TURN_RADIANS)

int ssato_99_sound_step(void);
void ssato_14_flicker_start(Stage *stage);
void ssato_14_flicker_draw(Stage *stage);
void ssato_14_flicker_facing(Matrix *to, Unit *unit, const float *point);
void ssato_14_flicker_leaning(Matrix *to, Unit *unit, const float *point);
void ssato_14_flicker_turn_y(Unit *unit, Matrix *to);
void ssato_14_flicker_turn_x(Unit *unit, Matrix *to);
float ssato_14_flicker_level(void);
void matrix_face_camera(Matrix *to, const float *position);
float noise_gradient(float x);
int ssato_02_shadow_want(void);
int ssato_02_shadow_list(void);
int ssato_02_shadow_draw(void);

// the scene_clock at which the weapon's flicker starts to rise
unsigned int ssato_14_flicker_start_step = SSATO_14_FLICKER_START_STEP_INITIAL;

// the steps in which the light's noise phase moves on by 1
unsigned int ssato_14_light_period = SSATO_14_LIGHT_PERIOD_INITIAL;

// the steps the weapon's flicker takes to rise
unsigned int ssato_14_flicker_rise = SSATO_14_FLICKER_RISE_INITIAL;

// light levels at noise values -0.5 and 0.5
float ssato_14_light_low = SSATO_14_LIGHT_LOW_INITIAL;

float ssato_14_light_high = SSATO_14_LIGHT_HIGH_INITIAL;

float unread_43e250 = UNREAD_43E250_INITIAL;

// the steps in which the weapon's noise phase moves on by 1
unsigned int ssato_14_flicker_period = SSATO_14_FLICKER_PERIOD_INITIAL;

// weapon intensity at noise -0.5. reaches 1 at noise 0.5
float ssato_14_flicker_floor = SSATO_14_FLICKER_FLOOR_INITIAL;

float unread_43e25c = UNREAD_43E25C_INITIAL;

// at a level of 1
float ssato_14_light_color[3] = {
#include "stage/set/ssato/ssato_14_light_color.inc"
};

PointLight ssato_14_light = {
#include "stage/set/ssato/ssato_14_light.inc"
};

ShadowProjector ssato_02_shadow = {NULL,
                                   SSATO_02_SHADOW_IMAGE,
                                   (ProjectorTest)ssato_02_shadow_want,
                                   (ProjectorTest)ssato_02_shadow_list,
                                   (ProjectorTest)ssato_02_shadow_draw,
                                   NULL};

// each stage's receiver rules, for both shadow buffers
unsigned short ssato_01_rules[86] = {
#include "stage/set/ssato/ssato_01_rules.inc"
};

unsigned short ssato_03_rules[199] = {
#include "stage/set/ssato/ssato_03_rules.inc"
};

unsigned short ssato_13_rules[198] = {
#include "stage/set/ssato/ssato_13_rules.inc"
};

WindSettings ssato_wind = {
#include "stage/set/ssato/ssato_wind.inc"
};

// endpoints of each sound segment in the current MapFrame. the sound can
// move off the segment toward the player
Vector ssato_sound_segments[2][2] = {
#include "stage/set/ssato/ssato_sound_segments.inc"
};

// how far off its segment the sound may come toward the player
float ssato_sound_reach = SSATO_SOUND_REACH_INITIAL;

// STG_SSATO_99 uses only the first zone. STG_SSATO_98 uses both
ZoneBox ssato_sound_zone_first_boxes[1] = {
#include "stage/set/ssato/ssato_sound_zone_first_boxes.inc"
};

BoxZone ssato_sound_zone_first = {
    SSATO_SOUND_ZONE_FIRST_STEPS, SSATO_SOUND_ZONE_FIRST_BOX_COUNT,
    ssato_sound_zone_first_boxes, SSATO_SOUND_ZONE_FIRST_TIMER_INITIAL,
    SSATO_SOUND_ZONE_FIRST_STATE_INITIAL};

ZoneBox ssato_sound_zone_second_boxes[2] = {
#include "stage/set/ssato/ssato_sound_zone_second_boxes.inc"
};

BoxZone ssato_sound_zone_second = {
    SSATO_SOUND_ZONE_SECOND_STEPS, SSATO_SOUND_ZONE_SECOND_BOX_COUNT,
    ssato_sound_zone_second_boxes, SSATO_SOUND_ZONE_SECOND_TIMER_INITIAL,
    SSATO_SOUND_ZONE_SECOND_STATE_INITIAL};

ReflectorDesc ssato_05_reflector_first = {
#include "stage/set/ssato/ssato_05_reflector_first.inc"
};

WaterSurfaceDesc ssato_05_water_first = {
#include "stage/set/ssato/ssato_05_water_first.inc"
};

// the box inside which ssato_05_water_second shows
TurnedBox ssato_05_water_second_boxes[1] = {
#include "stage/set/ssato/ssato_05_water_second_boxes.inc"
};

WaterSurfaceDesc ssato_05_water_second = {
#include "stage/set/ssato/ssato_05_water_second.inc"
};

ReflectorDesc ssato_05_reflector_second = {
#include "stage/set/ssato/ssato_05_reflector_second.inc"
};

WaterSurfaceDesc ssato_05_water_third = {
#include "stage/set/ssato/ssato_05_water_third.inc"
};

// the boxes inside which ssato_05_water_fourth shows
TurnedBox ssato_05_water_fourth_boxes[2] = {
#include "stage/set/ssato/ssato_05_water_fourth_boxes.inc"
};

WaterSurfaceDesc ssato_05_water_fourth = {
#include "stage/set/ssato/ssato_05_water_fourth.inc"
};

// the meshes of STG_SSATO_05's model whose stencil its start clears
#define SSATO_05_STENCIL_MESHES 12
int ssato_05_stencil_meshes[SSATO_05_STENCIL_MESHES] = {
#include "stage/set/ssato/ssato_05_stencil_meshes.inc"
};

// sound position in the current MapFrame. the channel tracks this address
Vector ssato_sound_point;

// the flicker's nodes: meshes 0xe to 0x10 on the SOBJ_SS_ORB, and 0x12 and 0x13
// on the ITEM_KATANA
ModelNode *ssato_14_mesh_f_node;

// flicker light index or -1 if the pool was full
int ssato_14_lease;

// the last CHAR_AYANE found with a model
Unit *ssato_02_shadow_unit;

ModelNode *ssato_14_mesh_13_node;

ModelNode *ssato_14_mesh_e_node;

ModelNode *ssato_14_mesh_10_node;

ModelNode *ssato_14_mesh_12_node;

ModelNode *ssato_03_mesh_5_node = 0;

ModelNode *ssato_03_mesh_13_node = 0;

int ssato_01_start(Stage *stage)
{
    stage_shadow_rules_set(stage, ssato_01_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, ssato_01_rules, SHADOW_BUFFER_CASTER);
    return 1;
}

int ssato_02_step(void)
{
    shadow_projector_step(&ssato_02_shadow, 0);
    return 1;
}

int ssato_02_end(void)
{
    shadow_projector_end(&ssato_02_shadow, 0);
    return 1;
}

int ssato_03_step(Stage *stage)
{
    unsigned char room = units[0].room;
    if (room == 14 || (room > 20 && room <= 22)) {
        suiro_node_queue(stage, ssato_03_mesh_5_node);
        suiro_node_queue(stage, ssato_03_mesh_13_node);
    }
    if (stage_signal_find(STG_SSATO_03, SSATO_03_RECEIVERS_HELD_SIGNAL)) {
        focus_receivers_enabled = 0;
    }
    return 1;
}

int ssato_03_start(Stage *stage)
{
    stage_shadow_rules_set(stage, ssato_03_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, ssato_03_rules, SHADOW_BUFFER_CASTER);
    node_slot_take_in_frame(stage->model, &ssato_03_mesh_5_node, 5);
    node_slot_take_in_frame(stage->model, &ssato_03_mesh_13_node, 0x13);
    return 1;
}

int ssato_03_end(Stage *stage)
{
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    node_slots_release(stage->model);
    return 1;
}

int ssato_13_start(Stage *stage)
{
    stage_shadow_rules_set(stage, ssato_13_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, ssato_13_rules, SHADOW_BUFFER_CASTER);
    return 1;
}

int ssato_rules_end(Stage *stage)
{
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    return 1;
}

int ssato_99_step(Stage *stage, StageMessage *message)
{
    // @hack redundant: a search whose answer nothing reads
    stage_signal_find(STG_SSATO_99, 1);
    ssato_99_sound_step();
    return 1;
}

int ssato_99_start(void)
{
    wind_start(&ssato_wind);
    ssato_sound_zone_first.state = ZONE_OFF;
    ssato_sound_zone_first.timer = 0;
    ssato_sound_zone_second.state = ZONE_OFF;
    ssato_sound_zone_second.timer = 0;
    return 1;
}

int ssato_99_end(void)
{
    // @bug mismatched-call: no unit has the sound's number. channels_stop_unit
    // leaves the sound playing
    channels_stop_unit(SSATO_99_ZONE_SOUND);
    return 1;
}

int ssato_99_sound_step(void)
{
    if (world_paused) {
        return 0;
    }
    int state = box_zone_step(units[0].position, &ssato_sound_zone_first);
    if (state == ZONE_OUT || state == ZONE_OFF) {
        // @bug mismatched-call: no unit has the sound's number. a scene turns
        // the zone off but leaves the sound playing
        channels_stop_unit(SSATO_99_ZONE_SOUND);
        return 0;
    }
    Vector point;
    point_transform(&point.x, units[0].position,
                    &map_frames[map_frame_current].from_world);
    segment_nearest_within(&ssato_sound_segments[0][0],
                           &ssato_sound_segments[0][1], &ssato_sound_point,
                           &point, ssato_sound_reach);
    if (!sound_is_playing(SSATO_99_ZONE_SOUND, SOUND_NO_UNIT)) {
        bank_sound_start_at(SSATO_99_ZONE_SOUND, SOUND_NO_UNIT, 0,
                            &ssato_sound_point);
    }
    // a full count of steps means the player came in from outside, so the fade
    // starts at silence. a shorter one takes over a fade out
    int timer = ssato_sound_zone_first.timer;
    if (state == ZONE_ENTER) {
        if (timer == ssato_sound_zone_first.steps) {
            channels_fade(SSATO_99_ZONE_SOUND, 100, 0, timer);
        } else {
            channels_fade(SSATO_99_ZONE_SOUND, 100, FADE_FROM_CURRENT, timer);
        }
    } else if (state == ZONE_LEAVE) {
        channels_fade(SSATO_99_ZONE_SOUND, 0, FADE_FROM_CURRENT, timer);
    }
    return 0;
}

// both zones play one sound. the second wins, and always fades in from the
// current volume
int ssato_98_sound_step(void)
{
    if (world_paused) {
        return 0;
    }
    int first_zone_sounds = 0;
    Vector point;
    int state = box_zone_step(units[0].position, &ssato_sound_zone_first);
    if (state != ZONE_OUT && state != ZONE_OFF) {
        first_zone_sounds = 1;
        point_transform(&point.x, units[0].position,
                        &map_frames[map_frame_current].from_world);
        segment_nearest_within(&ssato_sound_segments[0][0],
                               &ssato_sound_segments[0][1], &ssato_sound_point,
                               &point, ssato_sound_reach);
        if (!sound_is_playing(SSATO_98_ZONE_SOUND, SOUND_NO_UNIT)) {
            bank_sound_start_at(SSATO_98_ZONE_SOUND, SOUND_NO_UNIT, 0,
                                &ssato_sound_point);
        }
        int timer = ssato_sound_zone_first.timer;
        if (state == ZONE_ENTER) {
            if (timer == ssato_sound_zone_first.steps) {
                channels_fade(SSATO_98_ZONE_SOUND, 100, 0, timer);
            } else {
                channels_fade(SSATO_98_ZONE_SOUND, 100, FADE_FROM_CURRENT,
                              timer);
            }
        } else if (state == ZONE_LEAVE) {
            channels_fade(SSATO_98_ZONE_SOUND, 0, FADE_FROM_CURRENT, timer);
        }
    }
    state = box_zone_step(units[0].position, &ssato_sound_zone_second);
    if (state == ZONE_OUT || state == ZONE_OFF) {
        if (!first_zone_sounds) {
            // @bug mismatched-call: no unit has the sound's number, so no
            // channel stops
            channels_stop_unit(SSATO_98_ZONE_SOUND);
        }
        return 0;
    }
    point_transform(&point.x, units[0].position,
                    &map_frames[map_frame_current].from_world);
    segment_nearest_within(&ssato_sound_segments[1][0],
                           &ssato_sound_segments[1][1], &ssato_sound_point,
                           &point, ssato_sound_reach);
    if (!sound_is_playing(SSATO_98_ZONE_SOUND, SOUND_NO_UNIT)) {
        bank_sound_start_at(SSATO_98_ZONE_SOUND, SOUND_NO_UNIT, 0,
                            &ssato_sound_point);
    }
    int timer = ssato_sound_zone_second.timer;
    if (state == ZONE_ENTER) {
        channels_fade(SSATO_98_ZONE_SOUND, 100, FADE_FROM_CURRENT, timer);
    } else if (state == ZONE_LEAVE) {
        channels_fade(SSATO_98_ZONE_SOUND, 0, FADE_FROM_CURRENT, timer);
    }
    return 0;
}

int ssato_05_step(Stage *stage)
{
    dock_step(stage, 0);
    return 1;
}

// nothing reads the dock's unk_1c
#define SSATO_05_DOCK_UNK_1C 0x19

// the textures of the dock's pass (stage/dock.h)
#define SSATO_05_PASS_SCROLLED_TEXTURE 89
#define SSATO_05_PASS_TEXTURE 90

// how far the scrolled texture moves at a draw, in texture coordinates
#define SSATO_05_PASS_SCROLL_V 0.005F

int ssato_05_start(Stage *stage, StageMessage *message)
{
    wind_start(&ssato_wind);
    int stage_index = message->index;
    dock_take(stage, stage_index);
    dock_particles_set_inline(stage, 0x16, 0x17, 0x18, SSATO_05_DOCK_UNK_1C);
    dock_pass_set(stage,
                  model_texture(stage->model, SSATO_05_PASS_SCROLLED_TEXTURE),
                  model_texture(stage->model, SSATO_05_PASS_TEXTURE));
    dock_pass_scroll_set(stage, 0, 0.0F, SSATO_05_PASS_SCROLL_V);
    reflector_start(stage->model->file, &ssato_05_reflector_first);
    water_surface_take(stage, &ssato_05_water_first, stage_index);
    water_surface_take(stage, &ssato_05_water_second, stage_index);
    reflector_start(stage->model->file, &ssato_05_reflector_second);
    water_surface_take(stage, &ssato_05_water_third, stage_index);
    water_surface_take(stage, &ssato_05_water_fourth, stage_index);
    for (unsigned int i = 0; i < SSATO_05_STENCIL_MESHES; i++) {
        int index = ssato_05_stencil_meshes[i];
        Mesh *mesh = model_file_mesh(stage->model->file, index);
        for (unsigned int j = 0; j < mesh->part_count; j++) {
            Material *material =
                model_file_mesh(stage->model->file, index)->parts[j].material;
            material->stencil_enable = 0;
            material->stencil_ref = 0;
        }
    }
    return 1;
}

int ssato_05_end(Stage *stage)
{
    dock_release(stage);
    reflector_block_stop(stage, &ssato_05_reflector_first);
    water_surface_drop(stage->model->file, ssato_05_water_first.key);
    water_surface_drop(stage->model->file, ssato_05_water_second.key);
    reflector_block_stop(stage, &ssato_05_reflector_second);
    water_surface_drop(stage->model->file, ssato_05_water_third.key);
    water_surface_drop(stage->model->file, ssato_05_water_fourth.key);
    return 1;
}

#define FLICKER_SCENE 4

int ssato_14_update(Stage *stage)
{
    if (scene_current == FLICKER_SCENE) {
        // @bug memory: a hold or a file wait can keep scene_clock at 0 for
        // several updates. each takes five more nodes and a light. only the
        // last light receives updates
        if (scene_clock == 0) {
            ssato_14_flicker_start(stage);
        }
        ssato_14_flicker_draw(stage);
    }
    return 1;
}

int ssato_nodes_end(Stage *stage)
{
    node_slots_release(stage->model);
    return 1;
}

void ssato_14_flicker_start(Stage *stage)
{
    // @bug memory: a failed take leaves a null node, which
    // ssato_14_flicker_draw writes through
    node_slot_take(stage->model, &ssato_14_mesh_e_node, 0xe);
    node_slot_take(stage->model, &ssato_14_mesh_f_node, 0xf);
    node_slot_take(stage->model, &ssato_14_mesh_10_node, 0x10);
    node_slot_take(stage->model, &ssato_14_mesh_12_node, 0x12);
    node_slot_take(stage->model, &ssato_14_mesh_13_node, 0x13);
    ssato_14_lease = effect_light_take(
        &ssato_14_light, ssato_14_flicker_start_step + ssato_14_flicker_rise);
}

// the orb's nodes show from the first of these scene steps, and lean after the
// second
#define ORB_NODES_START 180
#define ORB_LEAN_START 1020

// the Unit.number of the weapon that flickers
#define FLICKER_ITEM_NUMBER 0x81

// the katana crossfades from mesh 0x12 to mesh 0x13 over these scene steps
#define ITEM_FADE_START 1520
#define ITEM_FADE_END 1580

// the saber's flicker is one of these meshes at random, chosen at each draw
#define SABER_FLICKER_FIRST_MESH 10
#define SABER_FLICKER_MESHES 4

// the light and orb nodes follow part 0 of the first SOBJ_SS_ORB. weapon
// nodes follow the weapon's own part 0
void ssato_14_flicker_draw(Stage *stage)
{
    Matrix matrix;
    Unit *orb = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_SS_ORB) {
            orb = unit;
            break;
        }
    }
    if (orb) {
        float level = lerp(
            ssato_14_light_low, ssato_14_light_high,
            noise_gradient((float)scene_clock / (float)ssato_14_light_period) +
                0.5F);
        Vector point;
        point_transform_inline(&point.x,
                               &orb->matrices[UNIT_OWN_MATRICES].m[12],
                               &orb->matrices[0]);
        vector_add(&point, &orb->positions[0], &point);
        floats3_copy(ssato_14_light.position, &point.x);
        ssato_14_light.color[0] = ssato_14_light_color[0] * level;
        ssato_14_light.color[1] = ssato_14_light_color[1] * level;
        ssato_14_light.color[2] = ssato_14_light_color[2] * level;
        // @bug logic: the light may expire before the scene ends. this keeps
        // writing to ssato_14_lease even if another effect took the slot
        effect_light_set(ssato_14_lease, &ssato_14_light);
        if (scene_clock >= ORB_NODES_START) {
            if (scene_clock <= ORB_LEAN_START) {
                ssato_14_flicker_facing(
                    &matrix, orb, &orb->matrices[UNIT_OWN_MATRICES].m[12]);
            } else {
                ssato_14_flicker_leaning(
                    &matrix, orb, &orb->matrices[UNIT_OWN_MATRICES].m[12]);
            }
            // @bug memory: if matrix_pool is full, node_mesh_queue can
            // dereference a null matrix for these nodes or the katana
            ssato_14_mesh_e_node->matrix = matrix_pool_add(&matrix);
            ssato_14_mesh_e_node->alpha = level;
            node_mesh_queue(stage->model, ssato_14_mesh_e_node,
                            DRAW_GROUP_FRAME);
            ssato_14_mesh_f_node->matrix = matrix_pool_add(&matrix);
            ssato_14_mesh_f_node->alpha = level;
            node_mesh_queue(stage->model, ssato_14_mesh_f_node,
                            DRAW_GROUP_FRAME);
            ssato_14_mesh_10_node->matrix = matrix_pool_add(&matrix);
            ssato_14_mesh_10_node->alpha = level;
            node_mesh_queue(stage->model, ssato_14_mesh_10_node,
                            DRAW_GROUP_FRAME);
        }
    }
    if (scene_clock < ssato_14_flicker_start_step) {
        return;
    }
    for (unsigned int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family != UNIT_ITEM || unit->number != FLICKER_ITEM_NUMBER) {
            continue;
        }
        if (unit->kind == ITEM_KATANA || unit->kind == ITEM_SABER) {
            if (unit->kind == ITEM_SABER) {
                matrix_stack_push();
                matrix_load_at(&unit->matrices[0], unit->position);
                matrix_product(&matrix_current,
                               &unit->matrices[UNIT_OWN_MATRICES],
                               &matrix_current);
                mesh_queue(stage->model, 0,
                           rand() % SABER_FLICKER_MESHES +
                               SABER_FLICKER_FIRST_MESH,
                           &matrix_current, 1.0F, DRAW_GROUP_FRAME);
                matrix_stack_pop();
                return;
            }
            // @hack redundant: only ITEM_KATANA reaches this test
            if (unit->kind != ITEM_KATANA) {
                return;
            }
            unsigned int clock = scene_clock;
            ssato_14_flicker_turn_y(unit, &matrix);
            ssato_14_mesh_12_node->matrix = matrix_pool_add(&matrix);
            ssato_14_mesh_12_node->alpha = ssato_14_flicker_level();
            if (clock > ITEM_FADE_END) {
                ssato_14_mesh_12_node->alpha *= 0.0F;
            } else if (clock > ITEM_FADE_START) {
                ssato_14_mesh_12_node->alpha =
                    (ITEM_FADE_END - clock) * ssato_14_mesh_12_node->alpha *
                    (1.0F / (ITEM_FADE_END - ITEM_FADE_START));
            }
            node_mesh_queue(stage->model, ssato_14_mesh_12_node,
                            DRAW_GROUP_FRAME);
            ssato_14_flicker_turn_x(unit, &matrix);
            ssato_14_mesh_13_node->matrix = matrix_pool_add(&matrix);
            ssato_14_mesh_13_node->alpha = ssato_14_flicker_level();
            if (clock <= ITEM_FADE_END) {
                if (clock > ITEM_FADE_START) {
                    ssato_14_mesh_13_node->alpha =
                        (clock - ITEM_FADE_START) *
                        ssato_14_mesh_13_node->alpha *
                        (1.0F / (ITEM_FADE_END - ITEM_FADE_START));
                } else {
                    ssato_14_mesh_13_node->alpha *= 0.0F;
                }
            }
            node_mesh_queue(stage->model, ssato_14_mesh_13_node,
                            DRAW_GROUP_FRAME);
            return;
        }
    }
}

// make *to the world matrix of unit's part index
void unit_part_matrix(Unit *unit, Matrix *to, int index)
{
    matrix_copy_inline(to, &matrix_base);
    matrix_translate_xyz_in(unit->position[0], unit->position[1],
                            unit->position[2], to);
    matrix_multiply_rotation(to->m, to->m, unit->matrices[0].m);
    matrix_product(to, &unit->matrices[UNIT_OWN_MATRICES + index], to);
}

#define FACING_SHIFT 0.005F

// make *to a matrix at point, which is in unit's space, facing the camera. it
// is shifted by FACING_SHIFT along its own x axis
void ssato_14_flicker_facing(Matrix *to, Unit *unit, const float *point)
{
    Vector at;
    matrix_copy_inline(to, &matrix_base);
    point_transform_inline(&at.x, point, &unit->matrices[0]);
    floats3_add(&at.x, unit->position, &at.x);
    matrix_face_camera(to, &at.x);
    Vector shift;
    vector_scale(&shift, (Vector *)&to->m[MATRIX_ROW_X], FACING_SHIFT);
    floats3_add(&to->m[12], &to->m[12], &shift.x);
}

#define LEAN_PART 20
#define LEAN_SCALE 0.02F
#define LIFT_CLOCK 1230
#define LIFT 0.03F

// shift as in ssato_14_flicker_facing, using the x axis of CHAR_R_RYU's
// LEAN_PART. negate its y component and remove the component along the line
// of sight. from LIFT_CLOCK also raise the node by LIFT
void ssato_14_flicker_leaning(Matrix *to, Unit *unit, const float *point)
{
    matrix_copy_inline(to, &matrix_base);
    Unit *r_ryu = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_R_RYU) {
            r_ryu = &units[i];
            break;
        }
    }
    // @bug logic: without a CHAR_R_RYU the orb is drawn at the world origin
    if (!r_ryu) {
        return;
    }
    Vector side;
    floats4_transform(&side.x, &axis_x.x,
                      &r_ryu->matrices[UNIT_OWN_MATRICES + LEAN_PART]);
    floats4_transform(&side.x, &side.x, &r_ryu->matrices[0]);
    side.y *= -1.0F;
    float at[4];
    matrix_transform_point(&unit->matrices[0], at, point);
    floats3_add(at, at, unit->position);
    Vector ahead;
    ahead.x = at[0] - camera.position.x;
    ahead.y = at[1] - camera.position.y;
    ahead.z = at[2] - camera.position.z;
    vector_normalize(&ahead, &ahead);
    Vector along;
    vector_scale(&along, &ahead, vector_dot_inline(&side, &ahead));
    Vector lean;
    lean.x = side.x - along.x;
    lean.y = side.y - along.y;
    lean.z = side.z - along.z;
    vector_scale(&lean, &lean, LEAN_SCALE);
    matrix_face_camera(to, at);
    floats3_add(&to->m[12], &to->m[12], &lean.x);
    if (scene_clock >= LIFT_CLOCK) {
        to->m[13] += LIFT;
    }
}

#define TURN_Y_PER_QUARTER (-8 * DEGREES_TO_RADIANS)

// turn part 0 about its z axis until its x is square to the line of sight. then
// turn it about its new y, by TURN_Y_PER_QUARTER for each quarter turn between
// that line and its old y
void ssato_14_flicker_turn_y(Unit *unit, Matrix *to)
{
    Vector part_y;
    Vector toward;
    Vector first;
    Vector second;
    float sine, cosine;
    unit_part_matrix(unit, to, 0);
    floats4_transform(&part_y.x, &axis_y.x, to);
    floats3_subtract(&toward.x, &camera.position.x, &to->m[12]);
    vector_cross_inline(&first, &toward, (Vector *)&to->m[MATRIX_ROW_Z]);
    vector_cross_inline(&second, (Vector *)&to->m[MATRIX_ROW_Z], &first);
    vector_normalize((Vector *)&to->m[MATRIX_ROW_X], &first);
    vector_normalize((Vector *)&to->m[MATRIX_ROW_Y], &second);
    float quarters =
        vector_angle_radians(&toward, &part_y) * QUARTER_TURNS_PER_RADIAN;
    sin_cos(quarters * TURN_Y_PER_QUARTER, &sine, &cosine);
    // @bug logic: matrix_rotate_axis_in expects a local axis. it gets the
    // matrix's y axis in world space. the turn is wrong unless the row is
    // (0, 1, 0)
    matrix_rotate_axis_in(to, &to->m[MATRIX_ROW_Y], sine, cosine);
}

#define TURN_X_PER_QUARTER (-2 * DEGREES_TO_RADIANS)

// turn part 0 about its z axis until its y is square to the line of sight. then
// turn it about its new x, by TURN_X_PER_QUARTER for each quarter turn between
// that line and its old x
void ssato_14_flicker_turn_x(Unit *unit, Matrix *to)
{
    Vector part_x;
    Vector toward;
    Vector second;
    Vector first;
    float sine, cosine;
    unit_part_matrix(unit, to, 0);
    floats4_transform(&part_x.x, &axis_x.x, to);
    floats3_subtract(&toward.x, &camera.position.x, &to->m[12]);
    vector_cross_inline(&second, (Vector *)&to->m[MATRIX_ROW_Z], &toward);
    vector_cross_inline(&first, &second, (Vector *)&to->m[MATRIX_ROW_Z]);
    vector_normalize((Vector *)&to->m[MATRIX_ROW_X], &first);
    vector_normalize((Vector *)&to->m[MATRIX_ROW_Y], &second);
    float quarters =
        vector_angle_radians(&toward, &part_x) * QUARTER_TURNS_PER_RADIAN;
    sin_cos(quarters * TURN_X_PER_QUARTER, &sine, &cosine);
    // @bug logic: matrix_rotate_axis_in expects a local axis. it gets the
    // matrix's x axis in world space. the turn is wrong unless the row is
    // (1, 0, 0)
    matrix_rotate_axis_in(to, &to->m[MATRIX_ROW_X], sine, cosine);
}

// noise mapped to the range from ssato_14_flicker_floor to 1
static inline float flicker_level_at_phase(float phase)
{
    return lerp(ssato_14_flicker_floor, 1.0F, noise_gradient(phase) + 0.5F);
}

// weapon level at scene_clock: 0 until the flicker starts, then a linear rise
// to the level the noise has when the rise ends, then the noise level
float ssato_14_flicker_level(void)
{
    unsigned int now = scene_clock;
    unsigned int start = ssato_14_flicker_start_step;
    if (now < start) {
        return 0.0F;
    }
    unsigned int end = start + ssato_14_flicker_rise;
    float level;
    if (now < end) {
        float ends[2] = {0.0F,
                         flicker_level_at_phase(
                             (float)end / (float)ssato_14_flicker_period)};
        float t = (float)(now - start) / (float)ssato_14_flicker_rise;
        level = lerp(ends[0], ends[1], t);
    } else {
        level =
            flicker_level_at_phase((float)now / (float)ssato_14_flicker_period);
    }
    return level;
}

// make *to a matrix at position with its z toward the camera and its x level.
// each row keeps its fourth element
void matrix_face_camera(Matrix *to, const float *position)
{
    Vector up;
    Vector toward;
    Vector right;
    Vector over;
    vector_set(&up, 0.0F, 1.0F, 0.0F, 0.0F);
    floats3_subtract(&toward.x, &camera.position.x, position);
    vector_normalize(&toward, &toward);
    vector_cross_inline(&right, &up, &toward);
    vector_normalize(&right, &right);
    vector_cross_inline(&over, &toward, &right);
    vector_normalize(&over, &over);
    floats3_copy(&to->m[MATRIX_ROW_X], &right.x);
    floats3_copy(&to->m[MATRIX_ROW_Y], &over.x);
    floats3_copy(&to->m[MATRIX_ROW_Z], &toward.x);
    floats3_copy(&to->m[12], position);
}

// a value from -1 to 1, hashed from the integer x
static inline float noise_int(int x)
{
    int n = (x << 13) ^ x;
    return 1.0F - ((n * (n * n * 15731 + 789221) + 1376312589) & 0x7fffffff) /
                      1073741824.0F;
}

// return gradient noise from -0.5 to 0.5, for x from 0 up. noise_int gives the
// slope at each integer, and a cubic blends the lines of the two around x
float noise_gradient(float x)
{
    int i = (int)x;
    float t = x - (float)i;
    float a = noise_int(i) * t;
    float b = noise_int(i + 1) * (t - 1.0F);
    return (b - a) * ((3.0F - t * 2.0F) * t * t) + a;
}

int ssato_98_step(Stage *stage, StageMessage *message)
{
    ssato_98_sound_step();
    return 0;
}

int ssato_98_start(void)
{
    ssato_sound_zone_first.state = ZONE_OFF;
    ssato_sound_zone_first.timer = 0;
    ssato_sound_zone_second.state = ZONE_OFF;
    ssato_sound_zone_second.timer = 0;
    return 1;
}

int ssato_98_end(void)
{
    // @bug mismatched-call: no unit has this number, so no channel stops
    channels_stop_unit(SSATO_98_ZONE_SOUND);
    return 1;
}

int ssato_02_shadow_want(void)
{
    int found = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_AYANE &&
            units[i].model) {
            found = PROJECTOR_START;
            ssato_02_shadow_unit = &units[i];
            ssato_02_shadow.model = ssato_02_shadow_unit->model->file;
        }
    }
    return found;
}

int ssato_02_shadow_list(void)
{
    ShadowCaster list[AYANE_MESHES + 1];
    Model *model = ssato_02_shadow_unit->model;
    unsigned int i;
    for (i = 0; i < AYANE_MESHES; i++) {
        list[i].model = model;
        list[i].node = model_node_first(model, AYANE_FIRST_MESH + i);
    }
    list[i].model = 0;
    list[i].node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

int ssato_02_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &ssato_02_shadow_unit->points[0]);
    shadow_light_behind(&eye, &point, &light_view_direction,
                        SHADOW_EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

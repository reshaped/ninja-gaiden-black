// the stadium's shadow and light; facing nodes, strip and sparks in
// STG_RM_BOF01; and moving nodes in STG_RM_CHR01

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include "camera/view.h"
#include "contact/settle.h"
#include "effect/unit.h"
#include "game/play.h"
#include "lighting/effect_light.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/cloth.h"
#include "model/model.h"
#include "model/node.h"
#include "object/object.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/segment_strip.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/casters.h"
#include "stage/set/stadium.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/stadium/values.inc"

// the scene whose steps, by scene_clock, time the stadium and STG_RM_BOF01
#define TIMED_SCENE 0x15

// the facing nodes appear
#define FACINGS_CLOCK 2911

// the strip reaches its end, in sparks and a flash
#define STRIP_BURST_CLOCK 4130

// the strip's end, in the space of the stage's MapFrame
#define STRIP_END -66.58F, 22.47F, 8.63F

// the last step of the stadium's light, and of mesh 0xf beside it
#define LIGHT_END_CLOCK 3450

// a node of STG_RM_BOF01 that faces the camera. it is drawn while its scale and
// its alpha are both above 0
struct FacingNode {
    Vector position; // in the world
    Vector turn; // in radians, on top of the camera's own
    float scale;
    float alpha;
    ModelNode *node;
    char pad_2c[4];
};

// the indices of rm_boff_01_facings. the first two never show
#define FACING_ANCHOR 0 // just beyond the CHAR_DOKU, as the camera sees it
#define FACING_UNSEEN 1
#define FACING_SPINS 2
#define FACING_SPINS_BACK 3 // flickers, nearer the camera
#define FACING_FADES_IN 4
#define FACING_UNPLACED 5 // never placed: it shows at the world's origin
#define FACING_NEAR 6 // shares FACING_SPINS_BACK's place
#define FACING_BURST 7 // the first of four that grow at the anchor
#define FACING_BURST_LAST 10
#define RM_BOFF_01_FACINGS 11

// a node that STG_RM_CHR01 moves once from one place to another. places are in
// the space of the stage's MapFrame, and turns are about x, y and z in
// degrees
struct MovingNode {
    short mesh;
    char pad_2[0xe];
    Vector from;
    Vector turn_from;
    Vector to;
    Vector turn_to;
    short start_clock; // the scene_clock at which it sets out
    short steps; // how long it takes
    ModelNode *node;
    char pad_58[8];
};

#define RM_CHURCH_01_NODES 3

void rm_boff_01_facings_start(Stage *stage, StageMessage *message);
void rm_boff_01_facings_end(Stage *stage, StageMessage *message);
void rm_boff_01_facings_step(Stage *stage, StageMessage *message);
void rm_boff_01_facings_draw(Stage *stage, StageMessage *message);
void stadium_mesh_c_draw(Stage *stage);
void stadium_scene_step(void);
void stadium_mesh_f_draw(Stage *stage);
void rm_church_01_nodes_start(Stage *stage);
void rm_church_01_nodes_end(Stage *stage);
void rm_church_01_nodes_draw(Stage *stage);
void rm_boff_01_strip_start(Stage *stage, StageMessage *message);
void rm_boff_01_strip_end(Stage *stage, StageMessage *message);
void rm_boff_01_strip_step(Stage *stage, StageMessage *message);
void rm_boff_01_flash_draw(Stage *stage, StageMessage *message);
int stadium_shadow_want(void);
int stadium_shadow_list(void);
int stadium_shadow_draw(void);

ShadowProjector stadium_shadow = {NULL,
                                  STADIUM_SHADOW_IMAGE,
                                  (ProjectorTest)stadium_shadow_want,
                                  (ProjectorTest)stadium_shadow_list,
                                  (ProjectorTest)stadium_shadow_draw,
                                  NULL};

PointLight stadium_light = {
#include "stage/set/stadium/stadium_light.inc"
};

// effect light index or -1 for none
int stadium_lease = STADIUM_LEASE_INITIAL;

MovingNode rm_church_01_nodes[RM_CHURCH_01_NODES] = {
#include "stage/set/stadium/rm_church_01_nodes.inc"
};

// the index of the CHAR_REI that casts with the CHAR_DOKU, or -1 for none
int stadium_shadow_rei = STADIUM_SHADOW_REI_INITIAL;

// for both shadow buffers
unsigned short stadium_rules[17] = {
#include "stage/set/stadium/stadium_rules.inc"
};

SegmentStrip rm_boff_01_strip;

// the index of the CHAR_DOKU that casts stadium_shadow
int stadium_shadow_unit;

FacingNode rm_boff_01_facings[RM_BOFF_01_FACINGS] = {0};

ModelNode *stadium_mesh_c_node = 0;

ModelNode *stadium_mesh_f_node = 0;

ParticleList *rm_boff_01_sparks = 0;

ModelNode *rm_boff_01_strip_node = 0;

ModelNode *rm_boff_01_flash_node = 0;

int stadium_step(Stage *stage, StageMessage *message)
{
    // @hack redundant: STG_RM_CHR01 returns the default result
    switch (message->id) {
    case STG_STDIM_01:
        shadow_projector_step(&stadium_shadow, 0);
        stadium_scene_step();
        return 0;
    case STG_RM_BOF01:
        rm_boff_01_facings_step(stage, message);
        return 0;
    case STG_RM_CHR01:
        return 0;
    }
    return 0;
}

int stadium_start(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_STDIM_01:
        stage_shadow_rules_set(stage, stadium_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, stadium_rules, SHADOW_BUFFER_CASTER);
        shadow_mode = SHADOW_MODE_IDLE;
        stadium_mesh_c_node = model_node_add(stage->model, 0xc);
        stadium_mesh_f_node = model_node_add(stage->model, 0xf);
        break;
    case STG_RM_BOF01:
        rm_boff_01_facings_start(stage, message);
        break;
    case STG_RM_CHR01:
        rm_church_01_nodes_start(stage);
        break;
    }
    return 0;
}

int stadium_end(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_STDIM_01:
        // @bug logic: the receiver rules stay set. the next stage in this slot
        // keeps them unless it sets its own
        shadow_projector_end(&stadium_shadow, 0);
        if (stadium_mesh_c_node) {
            model_node_remove(stage->model, stadium_mesh_c_node);
            stadium_mesh_c_node = 0;
        }
        // @bug memory: a failed model_node_add makes this read through null
        model_node_remove(stage->model, stadium_mesh_f_node);
        break;
    case STG_RM_BOF01:
        rm_boff_01_facings_end(stage, message);
        break;
    case STG_RM_CHR01:
        rm_church_01_nodes_end(stage);
        break;
    }
    return 0;
}

int stadium_draw(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_STDIM_01:
        stadium_mesh_c_draw(stage);
        stadium_mesh_f_draw(stage);
        break;
    case STG_RM_BOF01:
        rm_boff_01_facings_draw(stage, message);
        break;
    case STG_RM_CHR01:
        rm_church_01_nodes_draw(stage);
        break;
    }
    return 0;
}

void rm_boff_01_facings_start(Stage *stage, StageMessage *message)
{
    rm_boff_01_strip_start(stage, message);
    for (unsigned int i = 0; i < RM_BOFF_01_FACINGS; i++) {
        Vector *position = &rm_boff_01_facings[i].position;
        unsigned short mesh;
        switch (i) {
        case FACING_ANCHOR:
            mesh = 0x25;
            break;
        case FACING_UNSEEN:
            mesh = 0x26;
            break;
        case FACING_SPINS:
            mesh = 0x2d;
            break;
        case FACING_SPINS_BACK:
            mesh = 0x2c;
            break;
        case FACING_FADES_IN:
            mesh = 0x2a;
            break;
        case FACING_UNPLACED:
            mesh = 0x2b;
            break;
        case FACING_NEAR:
            mesh = 0x24;
            break;
        default:
            mesh = 0x27;
            break;
        }
        rm_boff_01_facings[i].node = model_node_add(stage->model, mesh);
        vector_set(position, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&rm_boff_01_facings[i].turn, 0.0F, 0.0F, 0.0F, 0.0F);
        rm_boff_01_facings[i].scale = 0.0F;
        rm_boff_01_facings[i].alpha = 0.0F;
    }
}

void rm_boff_01_facings_end(Stage *stage, StageMessage *message)
{
    rm_boff_01_strip_end(stage, message);
    for (unsigned int i = 0; i < RM_BOFF_01_FACINGS; i++) {
        if (rm_boff_01_facings[i].node) {
            model_node_remove(stage->model, rm_boff_01_facings[i].node);
            rm_boff_01_facings[i].node = 0;
        }
    }
}

// a random level, from 0.5 to just below 1.25
static inline float facing_flicker(void)
{
    return random_fraction() * 0.75F + 0.5F;
}

#define FACING_SCALE 0.5F // as each appears
#define SPINS_BACK_FADE 0.025F
#define SPIN (DEGREES_TO_RADIANS / 2)

// how far beyond the CHAR_DOKU's part 0 the anchor stands, and how far from
// there toward the camera FACING_SPINS_BACK does
#define BEHIND_DISTANCE 0.5F
#define TOWARD_CAMERA_DISTANCE 2.5F

#define FADE_IN_CLOCK 3011
#define FADE_IN 0.02F
#define GROW_CLOCK 3161
#define GROW_END_CLOCK 3310
#define GROWTH 0.0053333333F
#define SPINS_GROWTH 0.006666667F
// FACING_NEAR starts flickering independently at FLICKER_CLOCK. the nodes
// follow CHAR_DOKU through that step and stop on the next
#define NEAR_CLOCK 3451
#define NEAR_SCALE 2.0F
#define FLICKER_CLOCK 3560
#define SHRINK_CLOCK 3575
#define NEAR_SHRINK_CLOCK 3610
#define SHRINK 0.05F

// the burst's nodes start BURST_STAGGER steps apart, each turned another way
// about x and y. each fades after BURST_FADE_DELAY steps of growth
#define BURST_CLOCK 3580
#define BURST_STAGGER 2
#define BURST_TURN (TURN_RADIANS / 6)
#define BURST_GROWTH 0.4F
#define BURST_FADE_DELAY 5
#define BURST_FADE 0.05F

void rm_boff_01_facings_step(Stage *stage, StageMessage *message)
{
    rm_boff_01_strip_step(stage, message);
    if (world_paused) {
        return;
    }
    if (scene_current != TIMED_SCENE) {
        return;
    }
    if (scene_clock < FACINGS_CLOCK) {
        return;
    }
    if (scene_clock <= FLICKER_CLOCK) {
        matrix_stack_push();
        vector_set(&rm_boff_01_facings[FACING_ANCHOR].position, 0.0F, 0.0F,
                   0.0F, 0.0F);
        Vector offset;
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER &&
                units[i].kind == CHAR_DOKU) {
                Unit *unit = &units[i];
                matrix_load_at(&unit->matrices[0], unit->position);
                matrix_product(&matrix_current,
                               &unit->matrices[UNIT_OWN_MATRICES],
                               &matrix_current);
                floats3_copy(&rm_boff_01_facings[FACING_ANCHOR].position.x,
                             &matrix_current.m[12]);
                vector_subtract(&offset,
                                &rm_boff_01_facings[FACING_ANCHOR].position,
                                &camera.position);
                vector_set_length(&offset, &offset, BEHIND_DISTANCE);
                vector_add(&rm_boff_01_facings[FACING_ANCHOR].position,
                           &rm_boff_01_facings[FACING_ANCHOR].position,
                           &offset);
                break;
            }
        }
        vector_copy3(&rm_boff_01_facings[FACING_UNSEEN].position,
                     &rm_boff_01_facings[FACING_ANCHOR].position);
        vector_copy3(&rm_boff_01_facings[FACING_FADES_IN].position,
                     &rm_boff_01_facings[FACING_ANCHOR].position);
        vector_copy3(&rm_boff_01_facings[FACING_SPINS_BACK].position,
                     &rm_boff_01_facings[FACING_ANCHOR].position);
        vector_copy3(&rm_boff_01_facings[FACING_SPINS].position,
                     &rm_boff_01_facings[FACING_ANCHOR].position);
        vector_subtract(&offset, &camera.position,
                        &rm_boff_01_facings[FACING_ANCHOR].position);
        vector_set_length(&offset, &offset, TOWARD_CAMERA_DISTANCE);
        vector_add(&rm_boff_01_facings[FACING_SPINS_BACK].position,
                   &rm_boff_01_facings[FACING_SPINS_BACK].position, &offset);
        vector_copy3(&rm_boff_01_facings[FACING_NEAR].position,
                     &rm_boff_01_facings[FACING_SPINS_BACK].position);
        matrix_pop(1);
    }
    if (scene_clock == FACINGS_CLOCK) {
        // @hack redundant: a push and pop around stores that use no matrix
        matrix_stack_push();
        rm_boff_01_facings[FACING_ANCHOR].scale = FACING_SCALE;
        rm_boff_01_facings[FACING_UNSEEN].scale = FACING_SCALE;
        rm_boff_01_facings[FACING_SPINS].scale = FACING_SCALE;
        rm_boff_01_facings[FACING_SPINS_BACK].scale = FACING_SCALE;
        rm_boff_01_facings[FACING_FADES_IN].scale = FACING_SCALE;
        rm_boff_01_facings[FACING_UNPLACED].scale = FACING_SCALE;
        rm_boff_01_facings[FACING_NEAR].scale = FACING_SCALE;
        rm_boff_01_facings[FACING_ANCHOR].alpha = 0.0F;
        rm_boff_01_facings[FACING_UNSEEN].alpha = 0.0F;
        rm_boff_01_facings[FACING_SPINS].alpha = 1.0F;
        rm_boff_01_facings[FACING_SPINS_BACK].alpha = 0.0F;
        rm_boff_01_facings[FACING_FADES_IN].alpha = 0.0F;
        rm_boff_01_facings[FACING_NEAR].alpha = 0.5F;
        matrix_pop(1);
    }
    rm_boff_01_facings[FACING_SPINS].turn.z += SPIN;
    rm_boff_01_facings[FACING_SPINS_BACK].turn.z -= SPIN;
    float flicker = facing_flicker();
    float elapsed = (float)(scene_clock - FACINGS_CLOCK);
    rm_boff_01_facings[FACING_SPINS_BACK].alpha = elapsed * SPINS_BACK_FADE;
    level_clamp_in_place(&rm_boff_01_facings[FACING_SPINS_BACK].alpha);
    rm_boff_01_facings[FACING_SPINS_BACK].alpha *= flicker;
    if (scene_clock >= FADE_IN_CLOCK) {
        rm_boff_01_facings[FACING_FADES_IN].alpha += FADE_IN;
        level_clamp_in_place(&rm_boff_01_facings[FACING_FADES_IN].alpha);
        rm_boff_01_facings[FACING_UNPLACED].alpha += FADE_IN;
        level_clamp_in_place(&rm_boff_01_facings[FACING_UNPLACED].alpha);
    }
    if (scene_clock >= GROW_CLOCK && scene_clock < GROW_END_CLOCK) {
        rm_boff_01_facings[FACING_ANCHOR].scale += GROWTH;
        rm_boff_01_facings[FACING_UNSEEN].scale += GROWTH;
        rm_boff_01_facings[FACING_SPINS].scale += SPINS_GROWTH;
        rm_boff_01_facings[FACING_SPINS_BACK].scale += SPINS_GROWTH;
        rm_boff_01_facings[FACING_FADES_IN].scale += GROWTH;
        rm_boff_01_facings[FACING_UNPLACED].scale += GROWTH;
    }
    if (scene_clock >= NEAR_CLOCK && scene_clock < FLICKER_CLOCK) {
        rm_boff_01_facings[FACING_NEAR].alpha =
            rm_boff_01_facings[FACING_SPINS_BACK].alpha;
        rm_boff_01_facings[FACING_NEAR].scale = NEAR_SCALE;
    }
    if (scene_clock < FLICKER_CLOCK) {
        return;
    }
    rm_boff_01_facings[FACING_NEAR].alpha = facing_flicker();
    level_clamp_in_place(&rm_boff_01_facings[FACING_NEAR].alpha);
    if (scene_clock == FLICKER_CLOCK) {
        vector_copy3(&rm_boff_01_facings[FACING_BURST].position,
                     &rm_boff_01_facings[FACING_ANCHOR].position);
        vector_copy3(&rm_boff_01_facings[FACING_BURST + 1].position,
                     &rm_boff_01_facings[FACING_ANCHOR].position);
        vector_copy3(&rm_boff_01_facings[FACING_BURST + 2].position,
                     &rm_boff_01_facings[FACING_ANCHOR].position);
        vector_copy3(&rm_boff_01_facings[FACING_BURST + 3].position,
                     &rm_boff_01_facings[FACING_ANCHOR].position);
        return;
    }
    if (scene_clock >= SHRINK_CLOCK) {
        for (int i = FACING_ANCHOR; i <= FACING_UNPLACED; i++) {
            rm_boff_01_facings[i].scale -= SHRINK;
            level_clamp_in_place(&rm_boff_01_facings[i].scale);
        }
        if (scene_clock == BURST_CLOCK) {
            rm_boff_01_facings[FACING_BURST].scale = 0.0F;
            rm_boff_01_facings[FACING_BURST + 1].scale = 0.0F;
            rm_boff_01_facings[FACING_BURST + 2].scale = 0.0F;
            rm_boff_01_facings[FACING_BURST + 3].scale = 0.0F;
            rm_boff_01_facings[FACING_BURST].alpha = 1.0F;
            rm_boff_01_facings[FACING_BURST + 1].alpha = 1.0F;
            rm_boff_01_facings[FACING_BURST + 2].alpha = 1.0F;
            rm_boff_01_facings[FACING_BURST + 3].alpha = 1.0F;
            rm_boff_01_facings[FACING_BURST].turn.x = BURST_TURN;
            rm_boff_01_facings[FACING_BURST].turn.y = BURST_TURN;
            rm_boff_01_facings[FACING_BURST + 1].turn.x = BURST_TURN;
            rm_boff_01_facings[FACING_BURST + 1].turn.y = -BURST_TURN;
            rm_boff_01_facings[FACING_BURST + 2].turn.x = -BURST_TURN;
            rm_boff_01_facings[FACING_BURST + 2].turn.y = BURST_TURN;
            rm_boff_01_facings[FACING_BURST + 3].turn.x = -BURST_TURN;
            rm_boff_01_facings[FACING_BURST + 3].turn.y = -BURST_TURN;
        }
        for (int i = FACING_BURST; i <= FACING_BURST_LAST; i++) {
            unsigned int grow_clock =
                BURST_CLOCK + (i - FACING_BURST) * BURST_STAGGER;
            if (scene_clock >= grow_clock) {
                rm_boff_01_facings[i].scale += BURST_GROWTH;
                if (scene_clock >= grow_clock + BURST_FADE_DELAY) {
                    rm_boff_01_facings[i].alpha -= BURST_FADE;
                    level_clamp_in_place(&rm_boff_01_facings[i].alpha);
                }
            }
        }
    }
    if (scene_clock >= NEAR_SHRINK_CLOCK) {
        rm_boff_01_facings[FACING_NEAR].scale -= SHRINK;
        level_clamp_in_place(&rm_boff_01_facings[FACING_NEAR].scale);
    }
}

// @hack link: the two stadium mesh draws, rm_boff_01_facings_draw and
// rm_boff_01_flash_draw, get __forceinline rather than inline
static __forceinline void node_lit_queue(Stage *stage, ModelNode *node)
{
    // @bug memory: every caller, and rm_church_01_nodes_draw, leaves the matrix
    // null when matrix_pool is full. model_node_light and node_mesh_queue read
    // through it
    if (!world_paused) {
        model_node_light(stage->model, node);
        if (node->animations) {
            texture_animations_tick(node->animations);
        }
        texture_animations_queue(&node->states, node->animations);
    }
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
}

// a drawn node leaves its matrix current
//
// @hack link: for rm_boff_01_facings_draw, __forceinline takes the
// place of inline
static __forceinline void facing_node_queue(Stage *stage, unsigned int i)
{
    if (rm_boff_01_facings[i].node && rm_boff_01_facings[i].alpha > 0.0F &&
        rm_boff_01_facings[i].scale > 0.0F) {
        matrix_load_base();
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_y_radians(rm_boff_01_facings[i].turn.y);
        matrix_rotate_x(-camera.angle_x);
        matrix_rotate_x_radians(rm_boff_01_facings[i].turn.x);
        matrix_rotate_z_radians(rm_boff_01_facings[i].turn.z);
        matrix_scale(rm_boff_01_facings[i].scale, rm_boff_01_facings[i].scale,
                     rm_boff_01_facings[i].scale);
        matrix_move(&rm_boff_01_facings[i].position.x);
        __declspec(align(16)) Matrix placed;
        matrix_current_get(&placed);
        ModelNode *node = rm_boff_01_facings[i].node;
        node->matrix = matrix_pool_add(&placed);
        node->alpha = rm_boff_01_facings[i].alpha;
        node_lit_queue(stage, node);
    }
}

// this scene draws the facing nodes only as TIMED_SCENE left them
#define FACINGS_SCENE 0x14

void rm_boff_01_facings_draw(Stage *stage, StageMessage *message)
{
    rm_boff_01_flash_draw(stage, message);
    // @hack spelling: separate loops for the two scenes
    switch (scene_current) {
    case TIMED_SCENE:
        if (scene_clock < FACINGS_CLOCK) {
            break;
        }
        matrix_stack_push();
        for (unsigned int i = 0; i < RM_BOFF_01_FACINGS; i++) {
            facing_node_queue(stage, i);
        }
        matrix_pop(1);
        break;
    case FACINGS_SCENE:
        matrix_stack_push();
        for (unsigned int i = 0; i < RM_BOFF_01_FACINGS; i++) {
            facing_node_queue(stage, i);
        }
        matrix_pop(1);
        break;
    }
}

void stadium_mesh_c_draw(Stage *stage)
{
    if (scene_current != TIMED_SCENE) {
        return;
    }
    ModelNode *node = stadium_mesh_c_node;
    if (!node) {
        return;
    }
    node->matrix = matrix_pool_add(&map_frames[stage->map_frame].to_world);
    node->alpha = 1.0F;
    node_lit_queue(stage, node);
}

#define LIGHT_CLOCK 3271
#define LIGHT_STEPS 180
#define RELEASE_CLOCK 1 // when objects are released
// world-space light position
#define LIGHT_X (-46.36F)
#define LIGHT_Y 4.72F
#define LIGHT_Z 12.31F

#define LIGHT_DEGREES_PER_STEP 109.5F

// the light's blue swings between 0.25 and 1.25, with red and green at a fifth
// of it. unlike unit_remove_object, the release leaves carried units in play
void stadium_scene_step(void)
{
    if (world_paused || scene_current != TIMED_SCENE) {
        return;
    }
    unsigned int clock = scene_clock;
    if (clock == LIGHT_CLOCK) {
        stadium_lease = effect_light_take(&stadium_light, LIGHT_STEPS);
    }
    if (clock >= LIGHT_CLOCK && clock <= LIGHT_END_CLOCK) {
        float degrees = clock * LIGHT_DEGREES_PER_STEP;
        int angle = angle_from_degrees_by_reciprocal(degrees);
        float level = sin(angle_radians(angle)) * 0.5F + 0.75F;
        stadium_light.position[0] = LIGHT_X;
        stadium_light.position[1] = LIGHT_Y;
        stadium_light.position[2] = LIGHT_Z;
        stadium_light.color[2] = level;
        stadium_light.color[1] = stadium_light.color[0] = level * 0.2F;
        effect_light_set(stadium_lease, &stadium_light);
    }
    if (clock == RELEASE_CLOCK) {
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (unit->family == UNIT_OBJECT &&
                (unit->kind == SOBJ_BOX_EU_U || unit->kind == SOBJ_BF_STAND ||
                 unit->kind == SOBJ_SM_SW01)) {
                channels_stop_unit(i);
                mark_trail_clear(i);
                units_cloths_reset(i);
                unit_kind_effects_restart(i);
                object_release(unit);
            }
        }
    }
}

void stadium_mesh_f_draw(Stage *stage)
{
    if (scene_current != TIMED_SCENE || scene_clock > LIGHT_END_CLOCK) {
        return;
    }
    // @hack redundant: the frame matrix loaded and copied, where
    // matrix_pool_add could take it directly
    matrix_stack_push();
    ModelNode *node = stadium_mesh_f_node;
    if (node) {
        matrix_load(&map_frames[stage->map_frame].to_world);
        __declspec(align(16)) Matrix matrix;
        matrix_current_get(&matrix);
        node->matrix = matrix_pool_add(&matrix);
        node->alpha = 1.0F;
        node_lit_queue(stage, node);
    }
    matrix_pop(1);
}

void rm_church_01_nodes_start(Stage *stage)
{
    for (unsigned int i = 0; i < RM_CHURCH_01_NODES; i++) {
        // @bug memory: if model_node_add fails, rm_church_01_nodes_draw writes
        // through null. node_remove reads through it at the end
        rm_church_01_nodes[i].node =
            model_node_add(stage->model, rm_church_01_nodes[i].mesh);
    }
}

void rm_church_01_nodes_end(Stage *stage)
{
    for (unsigned int i = 0; i < RM_CHURCH_01_NODES; i++) {
        model_node_remove(stage->model, rm_church_01_nodes[i].node);
        rm_church_01_nodes[i].node = 0;
    }
}

static inline void vector_lerp(Vector *out, const Vector *from,
                               const Vector *to, float t)
{
    vector_subtract(out, to, from);
    vector_scale(out, out, t);
    vector_add(out, out, from);
}

// position and turn follow the square of the elapsed fraction of the move
void rm_church_01_nodes_draw(Stage *stage)
{
    matrix_stack_push();
    float clock = (float)scene_clock;
    for (unsigned int i = 0; i < RM_CHURCH_01_NODES; i++) {
        ModelNode *node = rm_church_01_nodes[i].node;
        float done = level_clamp((clock - rm_church_01_nodes[i].start_clock) /
                                 rm_church_01_nodes[i].steps);
        done *= done;
        Vector place;
        vector_lerp(&place, &rm_church_01_nodes[i].from,
                    &rm_church_01_nodes[i].to, done);
        Vector turn;
        vector_lerp(&turn, &rm_church_01_nodes[i].turn_from,
                    &rm_church_01_nodes[i].turn_to, done);
        matrix_copy_inline(&matrix_current,
                           &map_frames[stage->map_frame].to_world);
        matrix_translate(&place.x);
        matrix_rotate_z(angle_from_degrees_by_reciprocal(turn.z));
        matrix_rotate_y(angle_from_degrees_by_reciprocal(turn.y));
        matrix_rotate_x(angle_from_degrees_by_reciprocal(turn.x));
        {
            __declspec(align(16)) Matrix placed;
            matrix_current_get(&placed);
            node->matrix = matrix_pool_add(&placed);
        }
        node->alpha = 1.0F;
        // @hack spelling: node_lit_queue written out instead of called
        if (!world_paused) {
            model_node_light(stage->model, node);
            if (node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

static inline float age_share(unsigned int age, int life)
{
    float per_step = 1.0F / life;
    return per_step * age;
}

#define SPARK_MESH 7
#define FALLING_SPARK_MESH 8

// all sparks fade out over their final fifth. SPARK_MESH also fades in over
// the first tenth, reaching at most half opacity
void rm_boff_01_spark_step(ParticleList *list, Particle *particle)
{
    float level;
    if (particle->mesh == SPARK_MESH) {
        int life = particle->life;
        if (life / 10 > particle->signed_age) {
            level = age_share(particle->age, life) * 10.0F;
        } else if (life * 4 / 5 < particle->signed_age) {
            level = (1.0F - age_share(particle->age, life)) * 5.0F;
        } else {
            level = 1.0F;
        }
        if (level > 1.0F) {
            level = 1.0F;
        } else if (level < 0.0F) {
            level = 0.0F;
        }
        particle->alpha = level * 0.5F;
        particle->size.x += 0.02F;
        particle->size.y += 0.02F;
        particle->size.z += 0.02F;
        vector_scale(&particle->velocity, &particle->velocity, 0.9F);
        particle->spin.z *= 0.95F;
    } else {
        int life = particle->life;
        if (life * 4 / 5 < particle->signed_age) {
            level = (1.0F - age_share(particle->age, life)) * 5.0F;
        } else {
            level = 1.0F;
        }
        if (level > 1.0F) {
            level = 1.0F;
        } else if (level < 0.0F) {
            level = 0.0F;
        }
        particle->alpha = level;
    }
}

void rm_boff_01_strip_start(Stage *stage, StageMessage *message)
{
    // @bug memory: if model_node_add fails, segment_strip_queue or
    // rm_boff_01_flash_draw writes through null. node_remove reads through it
    // at the end
    rm_boff_01_strip_node = model_node_add(stage->model, 0x2f);
    rm_boff_01_flash_node = model_node_add(stage->model, 0x2e);
    rm_boff_01_sparks = particle_list_take(stage->model, PARTICLE_DRAW_ANIMATED,
                                           rm_boff_01_spark_step, 0);
    if (rm_boff_01_sparks) {
        // @hack redundant: wind made 0, as particle_list_take left it
        rm_boff_01_sparks->wind = 0.0F;
        rm_boff_01_sparks->meshes_end = PARTICLE_MESHES_REMOVE;
    }
}

void rm_boff_01_strip_end(Stage *stage, StageMessage *message)
{
    model_node_remove(stage->model, rm_boff_01_strip_node);
    model_node_remove(stage->model, rm_boff_01_flash_node);
    // @hack redundant: the list tested, as particle_list_free tests it
    if (rm_boff_01_sparks) {
        particle_list_free(rm_boff_01_sparks);
        rm_boff_01_sparks = 0;
    }
}

static inline void spark_template_fill(Particle *particle, Model *model)
{
    particle->life = 40;
    particle->trail_count = 0;
    particle->fall = 0.0F;
    // @hack redundant: alpha made 1, as particle_reset made it
    particle->alpha = 1.0F;
    particle->model = model;
    particle->meshes = 0;
    particle->kind = 0;
    particle->faces_camera = 1;
    particle->mesh = SPARK_MESH;
}

// the strip starts at STRIP_START in the space of this part of the CHAR_REI
#define STRIP_PART 7
#define STRIP_START -0.24F, 0.048F, 0.009F

// the first sparks, at the strip's start
#define SHED_CLOCK 4109

// the strip is drawn up to STRIP_END_CLOCK, and grows to its full length over
// STRIP_GROW_STEPS
#define STRIP_CLOCK 4111
#define STRIP_END_CLOCK 4240
#define STRIP_GROW_STEPS 19

#define SHED_SPARKS 16
#define BURST_SPARKS 32
#define FALLING_SPARKS 16

// a spark spins at random, up to half this either way, in radians a step
#define SPARK_SPIN_SPAN (TURN_RADIANS / 40)

void rm_boff_01_strip_step(Stage *stage, StageMessage *message)
{
    if (scene_current != TIMED_SCENE) {
        return;
    }
    int rei;
    for (rei = 0; rei < UNITS; rei++) {
        if (units[rei].family == UNIT_CHARACTER &&
            units[rei].kind == CHAR_REI) {
            break;
        }
    }
    if (rei == UNITS) {
        return;
    }
    matrix_stack_push();
    matrix_load_at(&units[rei].matrices[0], units[rei].position);
    matrix_product(&matrix_current,
                   &units[rei].matrices[UNIT_OWN_MATRICES + STRIP_PART],
                   &matrix_current);
    {
        Vector start = {STRIP_START};
        matrix_current_transform_point(&rm_boff_01_strip.start.x, &start.x);
    }
    if (scene_clock >= STRIP_CLOCK && scene_clock < STRIP_END_CLOCK) {
        Vector end = {STRIP_END};
        matrix_load(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point(&rm_boff_01_strip.end.x, &end.x);
        // @hack redundant: a bound the test above has made true
        if (scene_clock < 4630) {
            float reach = level_clamp(((float)scene_clock - STRIP_CLOCK) *
                                      (1.0F / STRIP_GROW_STEPS));
            vector_subtract(&rm_boff_01_strip.end, &rm_boff_01_strip.end,
                            &rm_boff_01_strip.start);
            vector_scale(&rm_boff_01_strip.end, &rm_boff_01_strip.end, reach);
            vector_add(&rm_boff_01_strip.end, &rm_boff_01_strip.start,
                       &rm_boff_01_strip.end);
        }
        rm_boff_01_strip.model = stage->model;
        rm_boff_01_strip.node = rm_boff_01_strip_node;
        segment_strip_queue(&rm_boff_01_strip);
    }
    if (!world_paused) {
        if (scene_clock == SHED_CLOCK) {
            Vector no_throw = {0.0F};
            Particle particle;
            particle_reset(&particle);
            Vector point = {STRIP_START};
            matrix_current_transform_point_in_place(&point.x);
            spark_template_fill(&particle, stage->model);
            vector_copy3(&particle.position, &point);
            // they fly along the part's negative x, with y and z at random
            for (int i = 0; i < SHED_SPARKS; i++) {
                Vector direction;
                float y = RANDOM_FRACTION();
                vector_set(&direction, -1.0F, y - 0.5F,
                           RANDOM_FRACTION() - 0.5F, 0.0F);
                matrix_current_transform_direction_in_place(&direction.x);
                vector_set_length(&particle.velocity, &direction,
                                  RANDOM_FRACTION() * 0.075F);
                particle.angles.z = RANDOM_FRACTION() * TURN_RADIANS;
                particle.spin.z = (RANDOM_FRACTION() - 0.5F) * SPARK_SPIN_SPAN;
                particle.size.x = particle.size.y = particle.size.z =
                    (RANDOM_FRACTION() + 1.0F) * 0.25F;
                particle_emit(rm_boff_01_sparks, &particle, &no_throw.x);
            }
        }
        if (scene_clock == STRIP_BURST_CLOCK) {
            Vector no_throw = {0.0F};
            Particle particle;
            particle_reset(&particle);
            matrix_load(&map_frames[stage->map_frame].to_world);
            spark_template_fill(&particle, stage->model);
            vector_set_xyz(&particle.position, STRIP_END);
            matrix_current_transform_point_in_place(&particle.position.x);
            for (int i = 0; i < BURST_SPARKS; i++) {
                vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
                particle.velocity.x += (RANDOM_FRACTION() - 0.5F) * 0.5F;
                particle.velocity.y += (RANDOM_FRACTION() - 0.5F) * 0.5F;
                particle.velocity.z += (RANDOM_FRACTION() - 0.5F) * 0.5F;
                matrix_current_transform_direction_in_place(
                    &particle.velocity.x);
                vector_set_length(&particle.velocity, &particle.velocity,
                                  RANDOM_FRACTION() * 0.05F + 0.025F);
                particle.angles.z = RANDOM_FRACTION() * TURN_RADIANS;
                particle.spin.z = (RANDOM_FRACTION() - 0.5F) * SPARK_SPIN_SPAN;
                particle.size.x = particle.size.y = particle.size.z =
                    (RANDOM_FRACTION() + 1.0F) * 0.25F;
                particle_emit(rm_boff_01_sparks, &particle, &no_throw.x);
            }
            particle.faces_camera = 0;
            particle.fall = 0.2F;
            particle.mesh = FALLING_SPARK_MESH;
            for (int i = 0; i < FALLING_SPARKS; i++) {
                vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
                particle.velocity.x += (RANDOM_FRACTION() - 0.5F) * 0.5F;
                particle.velocity.y += (RANDOM_FRACTION() - 0.25F) * 0.5F;
                particle.velocity.z += (RANDOM_FRACTION() - 0.5F) * 0.5F;
                matrix_current_transform_direction_in_place(
                    &particle.velocity.x);
                vector_set_length(&particle.velocity, &particle.velocity,
                                  RANDOM_FRACTION() * 0.05F + 0.025F);
                particle.angles.x = RANDOM_FRACTION() * TURN_RADIANS;
                particle.angles.y = RANDOM_FRACTION() * TURN_RADIANS;
                particle.angles.z = RANDOM_FRACTION() * TURN_RADIANS;
                particle.spin.x = (RANDOM_FRACTION() - 0.5F) * SPARK_SPIN_SPAN;
                particle.spin.y = (RANDOM_FRACTION() - 0.5F) * SPARK_SPIN_SPAN;
                particle.spin.z = (RANDOM_FRACTION() - 0.5F) * SPARK_SPIN_SPAN;
                particle.size.x = particle.size.y = particle.size.z =
                    (RANDOM_FRACTION() + 1.0F) * 0.25F;
                particle_emit(rm_boff_01_sparks, &particle, &no_throw.x);
            }
        }
    }
    matrix_stack_pop();
}

// flash at the strip's start at FLASH_CLOCK and at its endpoint at
// STRIP_BURST_CLOCK. each shrinks to zero over FLASH_STEPS
#define FLASH_CLOCK 4105
#define FLASH_STEPS 5
#define START_FLASH_SCALE 2.0F
#define END_FLASH_SCALE 10.0F
#define FLASH_GAIN 2.0F
#define FLASH_ALPHA_MAX 0.6F
#define FLASH_TOWARD_CAMERA 0.5F

void rm_boff_01_flash_draw(Stage *stage, StageMessage *message)
{
    if (scene_current != TIMED_SCENE) {
        return;
    }
    matrix_stack_push();
    ModelNode *node = rm_boff_01_flash_node;
    __declspec(align(16)) Matrix end_place;
    if (scene_clock >= FLASH_CLOCK &&
        scene_clock <= FLASH_CLOCK + FLASH_STEPS) {
        __declspec(align(16)) Matrix start_place;
        float left =
            1.0F - (float)(scene_clock - FLASH_CLOCK) * (1.0F / FLASH_STEPS);
        if (left > 1.0F) {
            left = 1.0F;
        } else if (left < 0.0F) {
            left = 0.0F;
        }
        matrix_load_base();
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        left *= START_FLASH_SCALE;
        matrix_scale(left, left, left);
        matrix_current_get(&start_place);
        Vector toward;
        vector_subtract(&toward, &camera.position, &rm_boff_01_strip.start);
        vector_set_length(&toward, &toward, FLASH_TOWARD_CAMERA);
        floats3_add(&start_place.m[12], &rm_boff_01_strip.start.x, &toward.x);
        node->matrix = matrix_pool_add(&start_place);
        // @hack redundant: three stores set alpha. an upper clamp is all the
        // value needs
        node->alpha = left;
        node->alpha =
            node->alpha > FLASH_ALPHA_MAX ? FLASH_ALPHA_MAX : node->alpha;
        node->alpha = 0.0F > node->alpha ? 0.0F : node->alpha;
        node_lit_queue(stage, node);
    }
    if (scene_clock >= STRIP_BURST_CLOCK &&
        scene_clock <= STRIP_BURST_CLOCK + FLASH_STEPS) {
        float left =
            level_clamp(1.0F - (float)(scene_clock - STRIP_BURST_CLOCK) *
                                   (1.0F / FLASH_STEPS));
        matrix_load_base();
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        float size = left * END_FLASH_SCALE;
        matrix_scale(size, size, size);
        matrix_current_get(&end_place);
        Vector point = {STRIP_END};
        matrix_load(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&point.x);
        Vector toward;
        toward.x = camera.position.x - point.x;
        toward.y = camera.position.y - point.y;
        toward.z = camera.position.z - point.z;
        vector_set_length(&toward, &toward, FLASH_TOWARD_CAMERA);
        end_place.m[12] = point.x + toward.x;
        end_place.m[13] = point.y + toward.y;
        end_place.m[14] = point.z + toward.z;
        node->matrix = matrix_pool_add(&end_place);
        node->alpha = left * FLASH_GAIN;
        node->alpha =
            node->alpha > FLASH_ALPHA_MAX ? FLASH_ALPHA_MAX : node->alpha;
        node->alpha = 0.0F > node->alpha ? 0.0F : node->alpha;
        node_lit_queue(stage, node);
    }
    matrix_pop(1);
}

// the shadow requires a CHAR_DOKU with a model. CHAR_REI joins in scenes and
// changing that unit restarts the shadow. CHAR_DOKU casts nothing during
// TIMED_SCENE
int stadium_shadow_want(void)
{
    int want = 0;
    unsigned int i;
    Unit *unit;
    for (i = 0, unit = units; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_DOKU &&
            unit->model) {
            want = PROJECTOR_START;
            int previous = stadium_shadow_rei;
            stadium_shadow_unit = i;
            stadium_shadow.model = units[i].model->file;
            stadium_shadow_rei = -1;
            if (scene_current != SCENE_NONE) {
                for (unsigned int j = 0; j < UNITS; j++) {
                    // @hack redundant: CHAR_REI is already nonzero
                    //
                    // @bug memory: if the CHAR_REI lacks a model,
                    // stadium_shadow_list reads through null
                    if (units[j].family == UNIT_CHARACTER &&
                        units[j].kind == CHAR_REI && units[j].kind) {
                        stadium_shadow_rei = j;
                        break;
                    }
                }
            }
            // @bug logic: on the second check in shadow_projector_step,
            // previous already matches stadium_shadow_rei. the whole shadow
            // restarts instead of refreshing the caster list
            if (previous != stadium_shadow_rei) {
                want = PROJECTOR_RESTART;
            }
            break;
        }
    }
    return want;
}

// the CHAR_DOKU casts nothing in TIMED_SCENE
int stadium_shadow_list(void)
{
    ShadowCaster list[DOKU_MESHES + REI_MESHES + 1];
    ShadowCaster *at = list;
    Unit *doku = &units[stadium_shadow_unit];
    if (scene_current != TIMED_SCENE) {
        at = shadow_casters_from_unit(at, doku, DOKU_FIRST_MESH, DOKU_MESHES);
    }
    if (stadium_shadow_rei >= 0) {
        for (unsigned int i = 0; i < REI_MESHES; at++, i++) {
            at->model = units[stadium_shadow_rei].model;
            at->node = model_node_first(units[stadium_shadow_rei].model,
                                        REI_FIRST_MESH + i);
        }
    }
    at->model = 0;
    at->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(list);
    return 1;
}

int stadium_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &units[stadium_shadow_unit].points[0]);
    if (scene_current == SCENE_NONE) {
        shadow_light_behind(&eye, &point, &shadow_direction,
                            SHADOW_EYE_DISTANCE);
    } else {
        shadow_light_behind(&eye, &point, &light_view_direction,
                            SHADOW_EYE_DISTANCE);
    }
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

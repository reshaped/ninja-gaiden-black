// the STG_TLNA_ stages' shadows, scene nodes, water and proximity level, and
// STG_RM_TLA01's drops and flashes

#include <d3d8types.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/water.h"
#include "game/play.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/float.h"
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
#include "model/node_slot.h"
#include "particle/particle.h"
#include "render/billboard.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/reflector.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "stage/set/casters.h"
#include "stage/set/tailon_a.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/tailon_a_scenes/values.inc"

int tailon_a_rei_shadow_want(void *argument);
int tailon_a_rei_shadow_list(void *argument);
int tailon_a_rei_shadow_draw(void *argument);
int tailon_a_gamof_shadow_want(void *argument);
int tailon_a_gamof_shadow_list(void *argument);
int tailon_a_gamof_shadow_draw(void *argument);

// each burst switches to the other set of drops
#define DROP_SETS 2
#define SET_DROPS 20
#define FALLING_DROPS (DROP_SETS * SET_DROPS)
#define DROP_MESHES 6
// a drop moves and is drawn only while its frames_left is below this
#define DROP_LIFE 10

struct FallingDrop {
    Vector position;
    Vector velocity; // per frame
    float size; // its scale across x and y
    float alpha;
    unsigned char life; // always DROP_LIFE
    unsigned char frames_left; // 0 once it is spent
    unsigned char mesh; // one of rm_tailon_a_01_drop_meshes
    char pad_2b;
    char pad_2c[4];
};

void rm_tailon_a_01_drop_set_start(void);
void rm_tailon_a_01_drop_start(FallingDrop *drop);
void rm_tailon_a_01_drops_queue(Stage *stage);
void tailon_a_proximity_fade_set(int argument);

// both shadows take their textures from the first SOBJ_GL_SDW02
ShadowProjector tailon_a_rei_shadow = {NULL,
                                       TAILON_A_REI_SHADOW_IMAGE,
                                       (ProjectorTest)tailon_a_rei_shadow_want,
                                       (ProjectorTest)tailon_a_rei_shadow_list,
                                       (ProjectorTest)tailon_a_rei_shadow_draw,
                                       NULL};

ShadowProjector tailon_a_gamof_shadow = {
    NULL,
    TAILON_A_GAMOF_SHADOW_IMAGE,
    (ProjectorTest)tailon_a_gamof_shadow_want,
    (ProjectorTest)tailon_a_gamof_shadow_list,
    (ProjectorTest)tailon_a_gamof_shadow_draw,
    NULL};

int rm_tailon_a_01_drop_meshes[DROP_MESHES] = {
#include "stage/set/tailon_a_scenes/rm_tailon_a_01_drop_meshes.inc"
};

// scene_clock values in order. bursts start BURST_DELAY steps after their
// listed times. glares start at their listed times
unsigned short rm_tailon_a_01_burst_clocks[62] = {
#include "stage/set/tailon_a_scenes/rm_tailon_a_01_burst_clocks.inc"
};

unsigned short rm_tailon_a_01_glare_clocks[16] = {
#include "stage/set/tailon_a_scenes/rm_tailon_a_01_glare_clocks.inc"
};

ReflectorDesc tailon_a_03_reflector = {
#include "stage/set/tailon_a_scenes/tailon_a_03_reflector.inc"
};

WaterSurfaceDesc tailon_a_03_water = {
#include "stage/set/tailon_a_scenes/tailon_a_03_water.inc"
};

ReflectorDesc tailon_a_05_reflector = {
#include "stage/set/tailon_a_scenes/tailon_a_05_reflector.inc"
};

WaterSurfaceDesc tailon_a_05_water = {
#include "stage/set/tailon_a_scenes/tailon_a_05_water.inc"
};

// the first point gives full proximity. the distance between the points
// sets the radius at which the distance-based level reaches zero
Vector tailon_a_proximity_point = {
#include "stage/set/tailon_a_scenes/tailon_a_proximity_point.inc"
};

Vector tailon_a_proximity_far_point = {
#include "stage/set/tailon_a_scenes/tailon_a_proximity_far_point.inc"
};

// the casting CHAR_MASA's index in units
int tailon_a_masa_shadow_unit;

// the nodes of STG_TLNA_06 and _16 that are drawn in BURST_SCENE and
// TLNA_06_NODES_OTHER_SCENE
#define TLNA_06_SCENE_NODES 3
ModelNode *tailon_a_06_scene_nodes[TLNA_06_SCENE_NODES];

// the flash's frames left. a pause holds them, and so does a scene_clock up to
// FLASH_AFTER
unsigned char rm_tailon_a_01_flash_frames;

ModelNode *tailon_a_98_level_alpha_node;

// the casting CHAR_GAMOF's index in units
int tailon_a_gamof_shadow_unit;

// the glare's frames left, which a pause holds
unsigned char rm_tailon_a_01_glare_frames;

ModelNode *rm_tailon_a_01_glare_plane_node;

// the index in units of the ITEM_HAM that casts with CHAR_REI, or -1 for none
//
// @hack type: one-element int array for what is a single int
int tailon_a_rei_shadow_ham_unit[1];

ModelNode *tailon_a_01_scene_node;

// the flash's turn about z, an angle picked at random at each burst
unsigned short rm_tailon_a_01_flash_turn;

ModelNode *rm_tailon_a_01_glare_node;

// the world position that the flash and the glare share
//
// @bug logic: the draws take this and the drop origin through to_world, though
// both are in the world already. a MapFrame that moves or turns the map puts
// the flash, the glare and the drops out of place
float rm_tailon_a_01_flash_position[3];

// each burst sets the origin for its own drops. a glare also writes the origin,
// but only the first set of drops on the next call to
// rm_tailon_a_01_drops_start can use that value
float rm_tailon_a_01_drop_origin[3];

// the casting CHAR_REI's index in units
int tailon_a_rei_shadow_unit;

ModelNode *tailon_a_06_scene_22_node;

unsigned short *rm_tailon_a_01_burst_next;

ModelNode *rm_tailon_a_01_flash_node;

// taken by the start. nothing draws it
ModelNode *rm_tailon_a_01_spare_flash_node;

ModelNode *rm_tailon_a_01_mesh_e_node;

unsigned short *rm_tailon_a_01_glare_next;

FallingDrop rm_tailon_a_01_drop_sets[DROP_SETS][SET_DROPS];

ModelNode *tailon_a_98_stage_faded_node;

// the set started last, an index into rm_tailon_a_01_drop_sets
unsigned char rm_tailon_a_01_drop_set;

// nodes for both drop sets, stored consecutively by set
ModelNode *rm_tailon_a_01_drop_nodes[FALLING_DROPS];

#define GAMOF_SHADOW_CLOCK 0x1130
#define RECEIVERS_HELD_AFTER 0xc30
#define RECEIVERS_HELD_LAST 0x10cc

void tailon_a_08_shadows_step(void)
{
    if (scene_current != BURST_SCENE) {
        return;
    }
    if (scene_clock < GAMOF_SHADOW_CLOCK) {
        shadow_projector_step(&tailon_a_rei_shadow, 0);
    } else {
        shadow_projector_step(&tailon_a_gamof_shadow, 0);
    }
    if (scene_clock > RECEIVERS_HELD_AFTER &&
        scene_clock <= RECEIVERS_HELD_LAST) {
        focus_receivers_enabled = 0;
    }
}

void tailon_a_08_shadow_end(void)
{
    shadow_projector_end(&tailon_a_rei_shadow, 0);
}

// in BURST_SCENE, CHAR_REI's shadow runs only in two spans of scene_clock
#define REI_SHADOW_FROM 0x12c
#define REI_SHADOW_PAUSED_AFTER 0x258
#define REI_SHADOW_RESUMED_AFTER 0xbb8
#define REI_SHADOW_LAST 0xc30

// of units with a model, the last CHAR_REI and the first ITEM_HAM cast
int tailon_a_rei_shadow_want(void *argument)
{
    int found = 0;
    tailon_a_rei_shadow_ham_unit[0] = -1;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_REI &&
            unit->model) {
            if (scene_current == BURST_SCENE) {
                if (scene_clock > REI_SHADOW_LAST) {
                    return found;
                }
                if (scene_clock > REI_SHADOW_PAUSED_AFTER &&
                    scene_clock <= REI_SHADOW_RESUMED_AFTER) {
                    return found;
                }
                if (scene_clock < REI_SHADOW_FROM) {
                    return found;
                }
            }
            unsigned int j;
            Unit *other = units;
            for (j = 0; j < UNITS; j++, other++) {
                if (other->family == UNIT_OBJECT &&
                    other->kind == SOBJ_GL_SDW02 && other->model) {
                    tailon_a_rei_shadow.model = units[j].model->file;
                    break;
                }
            }
            if (j == UNITS) {
                return found;
            }
            found = PROJECTOR_START;
            tailon_a_rei_shadow_unit = i;
        } else if (unit->family == UNIT_ITEM && unit->kind == ITEM_HAM &&
                   unit->model && tailon_a_rei_shadow_ham_unit[0] < 0) {
            tailon_a_rei_shadow_ham_unit[0] = i;
        }
    }
    return found;
}

int tailon_a_rei_shadow_list(void *argument)
{
    ShadowCaster casters[REI_MESHES + 2];
    ShadowCaster *end = shadow_casters_from_unit(
        casters, &units[tailon_a_rei_shadow_unit], REI_FIRST_MESH, REI_MESHES);
    if (tailon_a_rei_shadow_ham_unit[0] >= 0) {
        Unit *ham = &units[tailon_a_rei_shadow_ham_unit[0]];
        end->model = ham->model;
        end->node = model_node_first(ham->model, 0);
        end++;
    }
    end->model = 0;
    end->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

int tailon_a_rei_shadow_draw(void *argument)
{
    shadow_light_place(
        &shadow_target, &shadow_eye, &units[tailon_a_rei_shadow_unit].points[0],
        &light_view_direction, SHADOW_EYE_DISTANCE, SHADOW_TARGET_CASTERS);
    shadow_casters_update();
    return 1;
}

// tailon_a_rei_shadow_want for CHAR_GAMOF, at any scene_clock, with no item
int tailon_a_gamof_shadow_want(void *argument)
{
    int found = 0;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_GAMOF &&
            unit->model) {
            unsigned int j;
            Unit *other = units;
            for (j = 0; j < UNITS; j++, other++) {
                if (other->family == UNIT_OBJECT &&
                    other->kind == SOBJ_GL_SDW02 && other->model) {
                    tailon_a_gamof_shadow.model = units[j].model->file;
                    break;
                }
            }
            if (j == UNITS) {
                return found;
            }
            found = PROJECTOR_START;
            tailon_a_gamof_shadow_unit = i;
        }
    }
    return found;
}

int tailon_a_gamof_shadow_list(void *argument)
{
    ShadowCaster casters[GAMOF_MESHES + 1];
    ShadowCaster *end =
        shadow_casters_from_unit(casters, &units[tailon_a_gamof_shadow_unit],
                                 GAMOF_FIRST_MESH, GAMOF_MESHES);
    end->model = 0;
    end->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

int tailon_a_gamof_shadow_draw(void *argument)
{
    shadow_light_place(&shadow_target, &shadow_eye,
                       &units[tailon_a_gamof_shadow_unit].points[0],
                       &light_view_direction, SHADOW_EYE_DISTANCE,
                       SHADOW_TARGET_CASTERS);
    shadow_casters_update();
    return 1;
}

void tailon_a_06_scene_nodes_start(Model *model)
{
    node_slot_take(model, &tailon_a_06_scene_nodes[0], 9);
    node_slot_take(model, &tailon_a_06_scene_nodes[1], 7);
    node_slot_take(model, &tailon_a_06_scene_nodes[2], 0x12);
    node_slot_take(model, &tailon_a_06_scene_22_node, 6);
}

#define TLNA_06_NODES_OTHER_SCENE 0x25
#define TLNA_06_LONE_NODE_SCENE 0x22

void tailon_a_06_scene_nodes_draw(Stage *stage)
{
    Stage *drawn = stage;
    if (scene_current == BURST_SCENE ||
        scene_current == TLNA_06_NODES_OTHER_SCENE) {
        // @hack redundant: push, load and pop, not a direct copy of to_world
        // into the pool
        matrix_stack_push();
        for (unsigned int i = 0; i < TLNA_06_SCENE_NODES; i++) {
            ModelNode *node = tailon_a_06_scene_nodes[i];
            matrix_load(&map_frames[map_frame_current].to_world);
            // @bug memory: a failed allocation leaves a null node here. if the
            // matrix pool fills, node_mesh_queue dereferences a null matrix
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = 1.0F;
            node->states = 0;
            if (!world_paused) {
                stage_node_light(drawn, node);
            }
            node_mesh_queue(drawn->model, node, DRAW_GROUP_FRAME);
        }
        matrix_stack_pop();
    } else if (scene_current == TLNA_06_LONE_NODE_SCENE) {
        matrix_stack_push();
        ModelNode *node = tailon_a_06_scene_22_node;
        matrix_load(&map_frames[map_frame_current].to_world);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = 0;
        if (!world_paused) {
            stage_node_light(drawn, node);
        }
        node_mesh_queue(drawn->model, node, DRAW_GROUP_FRAME);
        matrix_pop(1);
    }
}

void rm_tailon_a_01_mesh_e_start(Stage *stage)
{
    node_slot_take(stage->model, &rm_tailon_a_01_mesh_e_node, 0xe);
}

// return the first CHAR_R_RYU's index in units, or UNITS
int r_ryu_index(void)
{
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_R_RYU) {
            break;
        }
    }
    return unit - units;
}

void rm_tailon_a_01_drops_start(Stage *stage)
{
    rm_tailon_a_01_drop_set = 0;
    for (unsigned int i = 0; i < FALLING_DROPS; i++) {
        node_slot_take(stage->model, &rm_tailon_a_01_drop_nodes[i],
                       rm_tailon_a_01_drop_meshes[rand() % DROP_MESHES]);
    }
    node_slot_take(stage->model, &rm_tailon_a_01_flash_node, 0x16);
    node_slot_take(stage->model, &rm_tailon_a_01_spare_flash_node, 0x16);
    node_slot_take(stage->model, &rm_tailon_a_01_glare_node, 0x16);
    node_slot_take(stage->model, &rm_tailon_a_01_glare_plane_node, 0x16);
    // @bug logic: the first set starts before anything sets its origin. its
    // drops start about zero the first time, and about the last run's origin
    // after that
    rm_tailon_a_01_drop_set_start();
    rm_tailon_a_01_burst_next = rm_tailon_a_01_burst_clocks;
    rm_tailon_a_01_glare_next = rm_tailon_a_01_glare_clocks;
}

#define BURST_DELAY 60
// the flash and the glare follow this part of CHAR_R_RYU
#define R_RYU_PART 16
// or this part of the player, where no CHAR_R_RYU is in play
#define PLAYER_FLASH_PART 1
#define FLASH_FRAMES 5
#define GLARE_FRAMES 30

void rm_tailon_a_01_drops_draw(Stage *stage)
{
    int index = r_ryu_index();
    Model *model = stage->model;
    if (scene_clock == *rm_tailon_a_01_burst_next + BURST_DELAY) {
        // @bug logic: with no CHAR_R_RYU as a burst is due, this draws nothing
        // and leaves the cursor on that burst. once its clock is past, no later
        // burst can start
        if (index == UNITS) {
            return;
        }
        rm_tailon_a_01_drop_set ^= 1;
        floats3_copy(rm_tailon_a_01_drop_origin,
                     &units[index].points[R_RYU_PART].x);
        rm_tailon_a_01_drop_set_start();
        rm_tailon_a_01_burst_next++;
        rm_tailon_a_01_flash_frames = FLASH_FRAMES;
        rm_tailon_a_01_flash_turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
    }
    if (scene_clock == *rm_tailon_a_01_glare_next) {
        // @bug memory: with no CHAR_R_RYU as a glare starts, index is UNITS and
        // the origin is read past the end of units
        floats3_copy(rm_tailon_a_01_drop_origin,
                     &units[index].points[R_RYU_PART].x);
        rm_tailon_a_01_glare_next++;
        rm_tailon_a_01_glare_frames = GLARE_FRAMES;
    }
    if (index != UNITS) {
        floats3_copy(rm_tailon_a_01_flash_position,
                     &units[index].points[R_RYU_PART].x);
    } else {
        floats3_copy(rm_tailon_a_01_flash_position,
                     &units[0].points[PLAYER_FLASH_PART].x);
    }
    rm_tailon_a_01_drops_queue(stage);
    Mesh *mesh = model_file_mesh(model->file, 0x18);
    MeshPart *part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
        part->material->fog = 0;
    }
    mesh = model_file_mesh(model->file, 0x19);
    part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
        part->material->fog = 0;
    }
    mesh = model_file_mesh(model->file, 0x1c);
    part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
        part->material->fog = 0;
    }
    mesh = model_file_mesh(model->file, 0xe);
    part = mesh->parts;
    for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
        part->material->fog = 0;
    }
}

#define TLNA_01_NODE_MESH 0xb

void tailon_a_01_scene_node_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_01_scene_node, TLNA_01_NODE_MESH);
}

// the scene, and scene_clock's bounds in it for the node and its mesh's fog
#define TLNA_01_NODE_SCENE 8
#define TLNA_01_NODE_AFTER 0x2d0
#define TLNA_01_NODE_UNTIL 0x4ce
#define TLNA_01_FOG_UNTIL 0x4ec

void tailon_a_01_scene_node_draw(Stage *stage)
{
    Model *model = stage->model;
    if (scene_current == TLNA_01_NODE_SCENE &&
        scene_clock > TLNA_01_NODE_AFTER && scene_clock < TLNA_01_NODE_UNTIL) {
        // @hack redundant: the pool could take to_world directly, without push,
        // load and pop
        matrix_stack_push();
        ModelNode *node = tailon_a_01_scene_node;
        if (node) {
            matrix_load(&map_frames[map_frame_current].to_world);
            // @bug memory: a full matrix pool passes a null matrix to
            // node_mesh_queue
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = 1.0F;
            node->states = 0;
            if (!world_paused) {
                stage_node_light(stage, node);
            }
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        }
        matrix_pop(1);
    }
    Mesh *mesh = model_file_mesh(model->file, TLNA_01_NODE_MESH);
    MeshPart *part = mesh->parts;
    if (scene_current == TLNA_01_NODE_SCENE &&
        scene_clock < TLNA_01_FOG_UNTIL) {
        for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
            part->material->fog = 1;
        }
    } else {
        for (unsigned int i = 0; i < mesh->part_count; part++, i++) {
            part->material->fog = 0;
        }
    }
}

int tailon_a_03_water_start(Stage *stage, const StageMessage *message)
{
    int stage_index = message->index;
    reflector_start(stage->model->file, &tailon_a_03_reflector);
    water_surface_take(stage, &tailon_a_03_water, stage_index);
    return 0;
}

int tailon_a_03_water_end(Stage *stage)
{
    Reflector *reflector =
        reflector_find(stage->model->file, tailon_a_03_reflector.id);
    if (reflector) {
        shader_pair_release(reflector->pair);
        reflector->used = 0;
    }
    water_surface_drop(stage->model->file, tailon_a_03_water.key);
    return 0;
}

int tailon_a_05_water_start(Stage *stage, const StageMessage *message)
{
    int stage_index = message->index;
    reflector_start(stage->model->file, &tailon_a_05_reflector);
    water_surface_take(stage, &tailon_a_05_water, stage_index);
    return 0;
}

int tailon_a_05_water_end(Stage *stage)
{
    Reflector *reflector =
        reflector_find(stage->model->file, tailon_a_05_reflector.id);
    if (reflector) {
        shader_pair_release(reflector->pair);
        reflector->used = 0;
    }
    water_surface_drop(stage->model->file, tailon_a_05_water.key);
    return 0;
}

void rm_tailon_a_01_drop_set_start(void)
{
    FallingDrop *set = rm_tailon_a_01_drop_sets[rm_tailon_a_01_drop_set];
    for (int i = 0; i < SET_DROPS; i++) {
        rm_tailon_a_01_drop_start(&set[i]);
    }
}

#define DROP_SPREAD 0.2F // across x and z, centred on the origin
#define DROP_SIZE_LEAST 1.0F
// subtract the lean from a random fraction and multiply by drift or fall.
// the leans bias velocity toward -x, -y and +z
#define DROP_DRIFT 0.2F
#define DROP_FALL 0.1F
#define DROP_LEAN_X 0.75F
#define DROP_LEAN_Y 0.9F
#define DROP_LEAN_Z 0.25F
// a set started between these scene_clocks is blown further toward -x and +z
#define DROPS_BLOWN_AFTER 900
#define DROPS_BLOWN_UNTIL 961
#define DROPS_BLOWN 0.2F
#define DROPS_BLOWN_Z_GAIN 1.0F
// a drop's alpha at its first draw. just below 1, so that the parts are drawn
// far first (render/mesh_queue.h)
#define DROP_START_ALPHA 0.99999F
#define DROP_LIFE_SPREAD 5

void rm_tailon_a_01_drop_start(FallingDrop *drop)
{
    drop->position.x = (RANDOM_FRACTION() - 0.5F) * DROP_SPREAD +
                       rm_tailon_a_01_drop_origin[0];
    drop->position.y = rm_tailon_a_01_drop_origin[1];
    drop->position.z = (RANDOM_FRACTION() - 0.5F) * DROP_SPREAD +
                       rm_tailon_a_01_drop_origin[2];
    drop->size = RANDOM_FRACTION() + DROP_SIZE_LEAST;
    if (scene_clock > DROPS_BLOWN_AFTER && scene_clock < DROPS_BLOWN_UNTIL) {
        drop->velocity.x =
            (RANDOM_FRACTION() - DROP_LEAN_X) * DROP_DRIFT - DROPS_BLOWN;
        drop->velocity.y = (RANDOM_FRACTION() - DROP_LEAN_Y) * DROP_FALL;
        drop->velocity.z =
            (RANDOM_FRACTION() - DROP_LEAN_Z + DROPS_BLOWN_Z_GAIN) * DROP_DRIFT;
    } else {
        drop->velocity.x = (RANDOM_FRACTION() - DROP_LEAN_X) * DROP_DRIFT;
        drop->velocity.y = (RANDOM_FRACTION() - DROP_LEAN_Y) * DROP_FALL;
        drop->velocity.z = (RANDOM_FRACTION() - DROP_LEAN_Z) * DROP_DRIFT;
    }
    drop->alpha = DROP_START_ALPHA;
    drop->mesh = rm_tailon_a_01_drop_meshes[rand() % DROP_MESHES];
    drop->life = DROP_LIFE;
    drop->frames_left = rand() % DROP_LIFE_SPREAD + DROP_LIFE;
    drop->position.x += drop->velocity.x;
    drop->position.y += drop->velocity.y;
    drop->position.z += drop->velocity.z;
}

#define DROP_FADE_FRAMES 4
// show the flash after FLASH_AFTER and enlarge it after FLASH_GROWN_AFTER.
// each _MOVE shifts it toward the camera
#define FLASH_AFTER 845
#define FLASH_MOVE 0.3F
#define FLASH_GROWN_UNTIL 840
#define FLASH_GROWN_AFTER 1170
#define FLASH_GROWN_MOVE 1.0F
#define FLASH_GROWN_SCALE 6.0F
#define FLASH_SCALE 3.0F
#define GLARE_MOVE 2.0F
#define GLARE_SCALE 8.0F
// the glare's plane over the view, and its alpha at the glare's start
#define GLARE_PLANE_SCALE 5.0F
#define GLARE_PLANE_DISTANCE 0.3F
#define GLARE_PLANE_ALPHA 0.6F

void rm_tailon_a_01_drops_queue(Stage *stage)
{
    if (!world_paused) {
        unsigned char *at = (unsigned char *)&rm_tailon_a_01_drop_sets;
        for (int from_end = -FALLING_DROPS; from_end < 0;
             at += sizeof(FallingDrop), from_end++) {
            FallingDrop *drop = (FallingDrop *)at;
            ModelNode **node_at =
                rm_tailon_a_01_drop_nodes + FALLING_DROPS + from_end;
            if (!drop->frames_left) {
                continue;
            }
            if (drop->frames_left < DROP_LIFE) {
                drop->position.x += drop->velocity.x;
                float fall = drop->velocity.y;
                drop->position.y += fall;
                drop->position.z += drop->velocity.z;
                if (drop->frames_left > DROP_FADE_FRAMES) {
                    drop->alpha = 1.0F;
                } else {
                    // @bug arithmetic: the fade divides by 6, not by its length
                    // of 4, so the alpha drops from 1 to 0.67 as it starts
                    drop->alpha = (float)drop->frames_left /
                                  (drop->life - DROP_FADE_FRAMES);
                }
                if (drop->frames_left & 1) {
                    drop->mesh =
                        rm_tailon_a_01_drop_meshes[rand() % DROP_MESHES];
                    node_slot_change(stage->model, node_at, drop->mesh);
                }
            }
            drop->frames_left--;
        }
    }
    matrix_stack_push();
    unsigned char *at = (unsigned char *)&rm_tailon_a_01_drop_sets;
    for (int i = 0; i < FALLING_DROPS; at += sizeof(FallingDrop), i++) {
        FallingDrop *drop = (FallingDrop *)at;
        ModelNode **node_at = rm_tailon_a_01_drop_nodes + i;
        if (!drop->frames_left || drop->frames_left >= DROP_LIFE) {
            continue;
        }
        ModelNode *node = *node_at;
        matrix_load(&map_frames[map_frame_current].to_world);
        float z = drop->position.z;
        float y = drop->position.y;
        float x = drop->position.x;
        float *m = matrix_current.m;
        float x0 = m[0] * x;
        m[12] = (m[4] * y + m[8] * z) + x0 + m[12];
        float x1 = m[1] * x;
        m[13] = (m[5] * y + m[9] * z) + x1 + m[13];
        float x2 = m[2] * x;
        m[14] = (m[6] * y + m[10] * z) + x2 + m[14];
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(drop->size, drop->size, 1.0F);
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = drop->alpha;
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    unsigned char frames = rm_tailon_a_01_flash_frames;
    if (frames && scene_clock > FLASH_AFTER) {
        ModelNode *node = rm_tailon_a_01_flash_node;
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(rm_tailon_a_01_flash_position[0],
                             rm_tailon_a_01_flash_position[1],
                             rm_tailon_a_01_flash_position[2]);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_rotate_z(rm_tailon_a_01_flash_turn);
        // @hack spelling: both z translations written out with the zero
        // products kept, not calls to matrix_translate_xyz. the second reuses
        // the y products
        float y0, y1, y2;
        {
            float z = FLASH_MOVE;
            float *m = matrix_current.m;
            float a, c;
            a = m[0] * 0.0F;
            y0 = m[4] * 0.0F;
            c = m[8] * z;
            m[12] = ((c + a) + y0) + m[12];
            ++m;
            a = m[0] * 0.0F;
            y1 = m[4] * 0.0F;
            c = m[8] * z;
            m[12] = ((c + a) + y1) + m[12];
            ++m;
            a = m[0] * 0.0F;
            y2 = m[4] * 0.0F;
            c = m[8] * z;
            m[12] = ((c + a) + y2) + m[12];
        }
        // @hack redundant: past FLASH_AFTER, the comparison against
        // FLASH_GROWN_UNTIL always fails
        if (scene_clock < FLASH_GROWN_UNTIL ||
            scene_clock > FLASH_GROWN_AFTER) {
            {
                float *m = matrix_current.m;
                float a, c;
                a = m[0] * 0.0F;
                c = m[8] * FLASH_GROWN_MOVE;
                m[12] = (a + y0) + m[12] + c;
                ++m;
                a = m[0] * 0.0F;
                c = m[8] * FLASH_GROWN_MOVE;
                m[12] = (a + y1) + m[12] + c;
                ++m;
                a = m[0] * 0.0F;
                c = m[8] * FLASH_GROWN_MOVE;
                m[12] = (a + y2) + m[12] + c;
            }
            matrix_scale(FLASH_GROWN_SCALE, FLASH_GROWN_SCALE, 1.0F);
        }
        matrix_scale(FLASH_SCALE, FLASH_SCALE, 1.0F);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = frames * (1.0F / FLASH_FRAMES);
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        if (!world_paused) {
            rm_tailon_a_01_flash_frames--;
        }
    }
    frames = rm_tailon_a_01_glare_frames;
    if (frames) {
        ModelNode *node = rm_tailon_a_01_glare_node;
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(rm_tailon_a_01_flash_position[0],
                             rm_tailon_a_01_flash_position[1],
                             rm_tailon_a_01_flash_position[2]);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_translate_xyz(0.0F, 0.0F, GLARE_MOVE);
        matrix_scale(GLARE_SCALE, GLARE_SCALE, 1.0F);
        node->matrix = matrix_pool_add(&matrix_current);
        float frames_left = frames;
        node->alpha = frames_left * (1.0F / GLARE_FRAMES);
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        __declspec(align(16)) Matrix plane;
        matrix_camera_plane(&plane, GLARE_PLANE_SCALE, GLARE_PLANE_SCALE, 0.0F,
                            0.0F, GLARE_PLANE_DISTANCE);
        node = rm_tailon_a_01_glare_plane_node;
        // @hack redundant: plane is loaded as the current matrix, not copied
        // directly into the pool
        matrix_load(&plane);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = frames_left * (GLARE_PLANE_ALPHA / GLARE_FRAMES);
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        if (!world_paused) {
            rm_tailon_a_01_glare_frames--;
        }
    }
    matrix_stack_pop();
}

void tailon_a_98_proximity_nodes_start(Model *model)
{
    node_slot_take(model, &tailon_a_98_stage_faded_node, 1);
    node_slot_take(model, &tailon_a_98_level_alpha_node, 8);
}

void tailon_a_98_proximity_nodes_draw(Stage *stage)
{
    if (map_current == MAP_TAILON_A_05) {
        tailon_a_proximity_raise();
    }
    // @hack redundant: push, load and pop, not a direct copy of to_world
    // into the pool
    matrix_stack_push();
    ModelNode *node = tailon_a_98_stage_faded_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    // @bug memory: if node allocation fails, this writes through a null
    // pointer. if matrix_pool is full, node_mesh_queue reads a null matrix
    node->states = tailon_a_proximity_fade_queue(0);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = 1.0F;
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    node = tailon_a_98_level_alpha_node;
    matrix_load(&map_frames[map_frame_current].to_world);
    node->matrix = matrix_pool_add(&matrix_current);
    node->alpha = saved_game.proximity_level * (1.0F / PROXIMITY_LEVEL_FULL);
    node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    matrix_pop(1);
}

void tailon_a_proximity_raise(void)
{
    Vector point;
    Vector far_point;
    point_transform_inline(&point.x, &tailon_a_proximity_point.x,
                           &map_frames[map_frame_current].to_world);
    point_transform_inline(&far_point.x, &tailon_a_proximity_far_point.x,
                           &map_frames[map_frame_current].to_world);
    float reach_squared = vector_distance_squared_inline(&point, &far_point);
    float distance_squared =
        vector_distance_squared_inline(&point, &units[0].positions[0]);
    float share = sqrt(distance_squared) / sqrt(reach_squared);
    float far = share > 1.0F ? 1.0F : share;
    unsigned char level = float_to_int((1.0F - far) * PROXIMITY_LEVEL_FULL);
    if (saved_game.proximity_level < level) {
        saved_game.proximity_level = level;
    }
}

PassStates *tailon_a_proximity_fade_queue(PassStates *list)
{
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return list;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return list;
    }
    command->kind = STATE_CALL;
    command->stage = STATE_STAGE_NONE;
    command->first = (StateWord)STATE_CALLBACK(tailon_a_proximity_fade_set);
    command->second = 0;
    command->next = states->draw;
    states->draw = command;
    // @hack spelling: state_command_count is command - state_commands, not
    // state_command_count++
    command++;
    state_command_count = command - state_commands;
    return list;
}

#define FADED_STAGE 1

// texture stage FADED_STAGE shows by the texture factor's alpha, and is off at
// PROXIMITY_LEVEL_FULL
void tailon_a_proximity_fade_set(int argument)
{
    unsigned char alpha = PROXIMITY_LEVEL_FULL - saved_game.proximity_level;
    D3DCOLOR factor = alpha << 24 | 0xffffff;
    if (alpha) {
        render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, factor);
        texture_stage_state_set_cached_inline(FADED_STAGE, D3DTSS_COLOROP,
                                              D3DTOP_BLENDFACTORALPHA);
        texture_stage_state_set_cached_inline(FADED_STAGE, D3DTSS_ALPHAOP,
                                              D3DTOP_MODULATE);
    } else {
        texture_set_cached(FADED_STAGE, 0);
        texture_stage_state_set_cached_inline(FADED_STAGE, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(FADED_STAGE, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
}

// the scene_clock after which the shadow can start in each of its scenes
#define MASA_SHADOW_AFTER 0x168
#define MASA_SHADOW_OTHER_AFTER 0x226

// the last CHAR_MASA with a model casts
int tailon_a_masa_shadow_want(void *argument)
{
    int found = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_MASA &&
            units[i].model) {
            if ((scene_current == SCENE_MASA_SHADOW &&
                 scene_clock <= MASA_SHADOW_AFTER) ||
                (scene_current == SCENE_MASA_SHADOW_OTHER &&
                 scene_clock <= MASA_SHADOW_OTHER_AFTER)) {
                break;
            }
            tailon_a_masa_shadow_unit = i;
            tailon_a_masa_shadow.model = units[i].model->file;
            found = PROJECTOR_START;
        }
    }
    return found;
}

#define MASA_FIRST_MESH 20
#define MASA_MESHES 18
// the scene_clock in SCENE_MASA_SHADOW after which the ITEM_KATANA casts too
#define MASA_KATANA_AFTER 0x618

// returning 0 keeps the projector in SHADOW_MODE_LIST, so that the katana can
// join later
int tailon_a_masa_shadow_list(void *argument)
{
    ShadowCaster casters[MASA_MESHES + 2];
    Unit *unit = &units[tailon_a_masa_shadow_unit];
    Unit *katana = units;
    unsigned int count;
    for (count = 0; count < MASA_MESHES; count++) {
        casters[count].model = unit->model;
        casters[count].node =
            model_node_first(unit->model, count + MASA_FIRST_MESH);
    }
    if (scene_current == SCENE_MASA_SHADOW && scene_clock > MASA_KATANA_AFTER) {
        for (unsigned int i = 0; i < UNITS; i++, katana++) {
            if (katana->family == UNIT_ITEM && katana->kind == ITEM_KATANA) {
                // @bug memory: an ITEM_KATANA without a model has
                // model_node_first read through null
                casters[count].model = katana->model;
                casters[count].node = model_node_first(katana->model, 1);
                count++;
                break;
            }
        }
    }
    casters[count].model = 0;
    casters[count].node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_UNITS;
    shadow_casters_add(casters);
    return 0;
}

int tailon_a_masa_shadow_draw(void *argument)
{
    shadow_light_place(&shadow_target, &shadow_eye,
                       &units[tailon_a_masa_shadow_unit].points[0],
                       &light_view_direction, SHADOW_EYE_DISTANCE,
                       SHADOW_TARGET_CASTERS);
    shadow_casters_update();
    return 1;
}

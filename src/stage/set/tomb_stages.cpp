// water, fog and shadow effects specific to individual tomb stages

#include "collision/probe.h"
#include "effect/water.h"
#include "game/play.h"
#include "game/world.h"
#include "lighting/fog.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/room.h"
#include "math/box.h"
#include "math/float_word.h"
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
#include "object/part.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/reflector.h"
#include "render/stencil.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/piece/fog_thin.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// a rectangle in a unit's space that emits particles. a list of them ends at
// one with a width below 0
struct EmitArea {
    float x;
    float z;
    float width; // along x
    float depth; // along z
    // the height in the world of the area's far end in z, and of its near end.
    // the unit's own height doesn't count
    float end_y;
    float start_y;
};

void unit_areas_emit(const EmitArea *areas, Unit *unit, const float *color);

#define FADE_ROOM 13

static inline bool tomb_13_unit_fades(Unit *unit)
{
    return ((unit->family == UNIT_OBJECT &&
             (unit->kind == SOBJ_TM_HITUG || unit->kind == SOBJ_TM_HANAM)) ||
            (unit->family == UNIT_ITEM &&
             (unit->kind == ITEM_GOD2 || unit->kind == ITEM_TL_K_RUI))) &&
           unit->room == FADE_ROOM;
}

ReflectorDesc tomb_14_reflector_first = {
#include "stage/set/tomb_stages/tomb_14_reflector_first.inc"
};

WaterSurfaceDesc tomb_14_water_first = {
#include "stage/set/tomb_stages/tomb_14_water_first.inc"
};

// where tomb_14_water_second shows
TurnedBox tomb_14_water_second_box = {
#include "stage/set/tomb_stages/tomb_14_water_second_box.inc"
};

WaterSurfaceDesc tomb_14_water_second = {
#include "stage/set/tomb_stages/tomb_14_water_second.inc"
};

ReflectorDesc tomb_14_reflector_second = {
#include "stage/set/tomb_stages/tomb_14_reflector_second.inc"
};

WaterSurfaceDesc tomb_14_water_third = {
#include "stage/set/tomb_stages/tomb_14_water_third.inc"
};

// where tomb_14_water_fourth shows
TurnedBox tomb_14_water_fourth_box = {
#include "stage/set/tomb_stages/tomb_14_water_fourth_box.inc"
};

WaterSurfaceDesc tomb_14_water_fourth = {
#include "stage/set/tomb_stages/tomb_14_water_fourth.inc"
};

ReflectorDesc tomb_11_reflector = {
#include "stage/set/tomb_stages/tomb_11_reflector.inc"
};

WaterSurfaceDesc tomb_11_water_first = {
#include "stage/set/tomb_stages/tomb_11_water_first.inc"
};

// where tomb_11_water_second shows
TurnedBox tomb_11_water_second_box = {
#include "stage/set/tomb_stages/tomb_11_water_second_box.inc"
};

WaterSurfaceDesc tomb_11_water_second = {
#include "stage/set/tomb_stages/tomb_11_water_second.inc"
};

Fog tomb_fog = {
#include "stage/set/tomb_stages/tomb_fog.inc"
};

// the particles' red, green, blue and alpha, from 0 to 255
float tomb_01_area_color[4] = {
#include "stage/set/tomb_stages/tomb_01_area_color.inc"
};

float tomb_12_area_color[4] = {
#include "stage/set/tomb_stages/tomb_12_area_color.inc"
};

EmitArea tomb_01_areas_00[2] = {
#include "stage/set/tomb_stages/tomb_01_areas_00.inc"
};

EmitArea tomb_01_areas_01[2] = {
#include "stage/set/tomb_stages/tomb_01_areas_01.inc"
};

EmitArea tomb_01_areas_02[2] = {
#include "stage/set/tomb_stages/tomb_01_areas_02.inc"
};

EmitArea tomb_01_areas_03[2] = {
#include "stage/set/tomb_stages/tomb_01_areas_03.inc"
};

EmitArea tomb_01_areas_04[3] = {
#include "stage/set/tomb_stages/tomb_01_areas_04.inc"
};

EmitArea tomb_01_areas_05[3] = {
#include "stage/set/tomb_stages/tomb_01_areas_05.inc"
};

EmitArea tomb_01_areas_06[3] = {
#include "stage/set/tomb_stages/tomb_01_areas_06.inc"
};

EmitArea tomb_01_areas_07[2] = {
#include "stage/set/tomb_stages/tomb_01_areas_07.inc"
};

EmitArea tomb_01_areas_08[2] = {
#include "stage/set/tomb_stages/tomb_01_areas_08.inc"
};

EmitArea tomb_01_areas_09[2] = {
#include "stage/set/tomb_stages/tomb_01_areas_09.inc"
};

EmitArea tomb_12_areas[2] = {
#include "stage/set/tomb_stages/tomb_12_areas.inc"
};

EmitArea *tomb_01_areas[ITEM_TM_TOGEJ - ITEM_TM_TOGEA + 1] = {
    tomb_01_areas_00, tomb_01_areas_01, tomb_01_areas_02, tomb_01_areas_03,
    tomb_01_areas_04, tomb_01_areas_05, tomb_01_areas_06, tomb_01_areas_07,
    tomb_01_areas_08, tomb_01_areas_09,
};

Vector tomb_tm_brdge_parts_from[PART_DRIVE_SET_VELOCITIES_PARTS] = {
#include "stage/set/tomb_stages/tomb_tm_brdge_parts_from.inc"
};

Vector tomb_tm_brdge_parts_to[PART_DRIVE_SET_VELOCITIES_PARTS] = {
#include "stage/set/tomb_stages/tomb_tm_brdge_parts_to.inc"
};

// tomb_12_shadow_floor as the last fade began
float tomb_12_shadow_floor_from;

#define ROOM_NODES 4 // of meshes 0, 2, 6 and 8
ModelNode *tomb_room_nodes[ROOM_NODES];

ModelNode *tomb_room_mesh_1_node;

// the probe for ground starts GROUND_ABOVE above the player's position, and
// ends GROUND_BELOW below it
#define GROUND_ABOVE 0.3F
#define GROUND_BELOW 5.0F

// return PROBE_STAGE for a stage piece below the player, otherwise 0
unsigned char player_has_ground_below(void)
{
    Unit *player = units;
    Vector from;
    Vector to;
    vector_copy(&from, &player->positions[0]);
    vector_copy(&to, &player->positions[0]);
    from.y += GROUND_ABOVE;
    to.y -= GROUND_BELOW;
    return probe_segment_stage_piece(0, &from.x, &to.x, 0, 0, 0, 0, 0, 0);
}

// shadow floor targets with and without ground below the player
#define FLOOR_GROUND 0.95F
#define FLOOR_NO_GROUND 0.96F
#define FLOOR_FADE_STEPS 30
#define FLOOR_HELD_MOVE 1 // the SOBJ_TM_MICHI's move that holds the floor
#define PIXEL_LEVEL 0.96F
// the SOBJ_TM_MICHI's first parts of this mesh receive shadows
#define MICHI_MESH 1
#define MICHI_PARTS 3

void tomb_12_shadow_floor_step(void)
{
    unsigned int i;
    Unit *unit = units;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_TM_MICHI) {
            break;
        }
    }
    if (i != UNITS) {
        Mesh *mesh = model_file_mesh(unit->model->file, MICHI_MESH);
        MeshPart *part = mesh->parts;
        for (int j = 0; j < MICHI_PARTS; j++, part++) {
            part->material->stencil_ref = STENCIL_SHADOW_BITS;
            part->material->z_write = 1;
        }
        if (world_paused) {
            return;
        }
        if (unit->move != FLOOR_HELD_MOVE) {
            caster_pixel_level[0] = caster_pixel_level[1] =
                caster_pixel_level[2] = PIXEL_LEVEL;
            unsigned char ground = player_has_ground_below();
            // @hack spelling: both branches repeat the fade setup with opposite
            // target flags
            if (tomb_player_had_ground != ground) {
                if (!ground) {
                    tomb_12_shadow_floor_to_ground = 0;
                    tomb_12_shadow_floor_from = tomb_12_shadow_floor;
                    tomb_12_shadow_floor_steps = FLOOR_FADE_STEPS;
                } else {
                    tomb_12_shadow_floor_to_ground = 1;
                    tomb_12_shadow_floor_from = tomb_12_shadow_floor;
                    tomb_12_shadow_floor_steps = FLOOR_FADE_STEPS;
                }
            }
            tomb_player_had_ground = ground;
        } else if (tomb_12_shadow_floor > TOMB_12_SHADOW_FLOOR_RESET) {
            // a fade begun again at every step never leaves its first level
            tomb_12_shadow_floor_steps = FLOOR_FADE_STEPS;
            tomb_12_shadow_floor_to_ground = 1;
            tomb_12_shadow_floor_from = tomb_12_shadow_floor;
        }
    } else if (world_paused) {
        return;
    }
    if (tomb_12_shadow_floor_steps) {
        if (tomb_12_shadow_floor_to_ground) {
            tomb_12_shadow_floor = (tomb_12_shadow_floor_from - FLOOR_GROUND) *
                                       tomb_12_shadow_floor_steps *
                                       (1.0F / FLOOR_FADE_STEPS) +
                                   FLOOR_GROUND;
        } else {
            tomb_12_shadow_floor =
                (tomb_12_shadow_floor_from - FLOOR_NO_GROUND) *
                    tomb_12_shadow_floor_steps * (1.0F / FLOOR_FADE_STEPS) +
                FLOOR_NO_GROUND;
        }
        tomb_12_shadow_floor_steps--;
        focus_pixel_floor = tomb_12_shadow_floor;
    }
}

int tomb_14_water_start(Stage *stage, const StageMessage *message)
{
    int index = message->index;
    reflector_start(stage->model->file, &tomb_14_reflector_first);
    water_surface_take(stage, &tomb_14_water_first, index);
    water_surface_take(stage, &tomb_14_water_second, index);
    reflector_start(stage->model->file, &tomb_14_reflector_second);
    water_surface_take(stage, &tomb_14_water_third, index);
    water_surface_take(stage, &tomb_14_water_fourth, index);
    return 0;
}

int tomb_14_water_end(Stage *stage)
{
    reflector_block_stop(stage, &tomb_14_reflector_first);
    water_surface_drop(stage->model->file, tomb_14_water_first.key);
    water_surface_drop(stage->model->file, tomb_14_water_second.key);
    reflector_block_stop(stage, &tomb_14_reflector_second);
    water_surface_drop(stage->model->file, tomb_14_water_third.key);
    water_surface_drop(stage->model->file, tomb_14_water_fourth.key);
    return 0;
}

int tomb_11_water_start(Stage *stage, const StageMessage *message)
{
    int index = message->index;
    reflector_start(stage->model->file, &tomb_11_reflector);
    water_surface_take(stage, &tomb_11_water_first, index);
    water_surface_take(stage, &tomb_11_water_second, index);
    return 0;
}

int tomb_11_water_end(Stage *stage)
{
    reflector_block_stop(stage, &tomb_11_reflector);
    water_surface_drop(stage->model->file, tomb_11_water_first.key);
    water_surface_drop(stage->model->file, tomb_11_water_second.key);
    return 0;
}

void tomb_13_units_fade(Stage *stage)
{
    StagePiece *piece = stage->pieces;
    if (units[0].room == 22 || units[0].room == 23) {
        fog_clear_asked = 1;
        fog_clear_wanted = 1;
    }
    unsigned int i;
    for (i = 0; i < STAGE_PIECES; i++, piece++) {
        if (piece->mesh == 0) {
            break;
        }
    }
    if (i == STAGE_PIECES) {
        return;
    }
    // @hack spelling: the test checks node last. the other order is !node ||
    // (piece->used && !node->shown). without a node, shown is unset, but the
    // test passes either way
    unsigned char used = piece->used;
    ModelNode *node = piece->node;
    unsigned char shown;
    if (node) {
        shown = node->shown;
    }
    if ((used && !shown) || !node) {
        Unit *unit = units;
        for (int j = 0; j < UNITS; j++, unit++) {
            if (tomb_13_unit_fades(unit)) {
                unit->alpha = 0.0F;
                if (unit->part_nodes[0]) {
                    unit->part_nodes[0]->alpha = 0.0F;
                }
            }
        }
        return;
    }
    if (!node->states) {
        return;
    }
    Unit *unit = units;
    for (int j = 0; j < UNITS; j++, unit++) {
        if (tomb_13_unit_fades(unit)) {
            unit->alpha = 1.0F - fog_thin_level;
            if (unit->part_nodes[0]) {
                unit->part_nodes[0]->alpha = unit->alpha;
            }
        }
    }
}

void tomb_14_fog_apply(void)
{
    fog_state.current = tomb_fog;
    fog_set(&fog_state.current);
    fog_apply();
}

// an item emits in the first two steps of this move
#define EMITTING_MOVE 1

void tomb_01_areas_emit(void)
{
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->move_before_last != EMITTING_MOVE &&
            unit->move == EMITTING_MOVE && unit->kind >= ITEM_TM_TOGEA &&
            unit->kind <= ITEM_TM_TOGEJ && unit->family == UNIT_ITEM) {
            // @hack type: a cast cuts the index to a byte. indexing with the
            // int is the alternative
            unit_areas_emit(
                tomb_01_areas[(unsigned char)(unit->kind - ITEM_TM_TOGEA)],
                unit, tomb_01_area_color);
        }
    }
}

void tomb_12_areas_emit(void)
{
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->move_before_last != EMITTING_MOVE &&
            unit->move == EMITTING_MOVE && unit->kind == ITEM_TM_TOGEK &&
            unit->family == UNIT_ITEM) {
            unit_areas_emit(tomb_12_areas, unit, tomb_12_area_color);
        }
    }
}

// the particles an area emits at each call, for each square unit of it
#define AREA_PARTICLES_PER_UNIT 3.0F
#define AREA_PARTICLE_SIZE 4.0F
#define AREA_PARTICLE_STEPS 30

void unit_areas_emit(const EmitArea *areas, Unit *unit, const float *color)
{
    for (const EmitArea *area = areas; area->width >= 0.0F; area++) {
        unsigned int count = (unsigned int)FLOAT_WORD(
            (area->width * area->depth * AREA_PARTICLES_PER_UNIT));
        for (unsigned int i = 0; i < count; i++) {
            float along = random_fraction();
            float across = random_fraction();
            Vector point;
            point.x = across * area->width + area->x;
            point.y = 0.0F;
            point.z = along * area->depth + area->z;
            matrix_stack_push();
            matrix_load_at(unit->matrices, unit->position);
            matrix_current_transform_point_in_place(&point.x);
            matrix_stack_pop();
            Particle particle;
            particle_reset(&particle);
            particle.size.x = AREA_PARTICLE_SIZE;
            particle.size.y = AREA_PARTICLE_SIZE;
            particle.size.z = AREA_PARTICLE_SIZE;
            particle.trail_count = 0;
            particle.life = AREA_PARTICLE_STEPS;
            particle.fall = 0.0F;
            particle.kind = EFFECT_RISING_PUFFS;
            particle.blend = BLEND_MODE_ALPHA;
            particle.color = color_pack(color);
            particle.sets_states = 1;
            particle.tinted = 1;
            particle.position.x = point.x;
            particle.position.z = point.z;
            particle.position.y =
                (1.0F - along) * area->start_y + area->end_y * along;
            particle.model = fade_drag_particles->model;
            particle.meshes = fade_drag_particles->meshes;
            particle.mesh = fade_drag_particles->meshes->first;
            particle.unit = unit;
            // @hack redundant: four stores of what particle_reset left
            particle.velocity.x = 0.0F;
            particle.velocity.y = 0.0F;
            particle.velocity.z = 0.0F;
            particle.tied_to_unit = 1;
            particle.fades_near = 0;
            Vector spread;
            vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
            particle_emit(fade_drag_particles, &particle, &spread.x);
        }
    }
}

void tomb_tm_brdge_parts_start(void)
{
    if (scene_current != TOMB_BRDGE_SCENE) {
        return;
    }
    unsigned int i;
    Unit *unit = units;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_TM_BRDGE) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    // the first two steps of TOMB_BRDGE_MOVE_TO set the same velocities
    if (unit->move == TOMB_BRDGE_MOVE_TO &&
        unit->move_before_last == TOMB_BRDGE_MOVE_FROM) {
        part_drive_set_velocities(unit, tomb_tm_brdge_parts_from,
                                  tomb_tm_brdge_parts_to);
    }
}

#define PIECES_ROOM 15
#define PIECES_EVENT_FLAG 0x3c
#define PIECES_UPPER_MESH 0xb
#define PIECES_LOWER_MESH 0xc

void tomb_11_meshes_b_c_place(Stage *stage)
{
    Vector down = {0.0F, -123.02F, 0.0F};
    Vector up = {0.0F, 1.3F, 0.0F};
    if (map_current == MAP_TOMB_02 && room_is_ready(PIECES_ROOM) &&
        !saved_game.event_flags[PIECES_EVENT_FLAG]) {
        for (int i = 0; i < STAGE_PIECES; i++) {
            StagePiece *piece = &stage->pieces[i];
            if (piece->mesh == PIECES_UPPER_MESH) {
                matrix_push(&map_frames[map_frame_current].to_world);
                point_transform(&piece->position.x, &up.x, &matrix_current);
                matrix_pop(1);
            }
            if (piece->mesh == PIECES_LOWER_MESH) {
                matrix_push(&map_frames[map_frame_current].to_world);
                point_transform(&piece->position.x, &down.x, &matrix_current);
                matrix_pop(1);
            }
        }
    }
}

void tomb_room_nodes_start(Stage *stage)
{
    // @bug memory: tomb_room_nodes_draw writes through null on allocation
    // failure
    node_slot_take(stage->model, &tomb_room_nodes[0], 0);
    node_slot_take(stage->model, &tomb_room_nodes[1], 2);
    node_slot_take(stage->model, &tomb_room_nodes[2], 6);
    node_slot_take(stage->model, &tomb_room_nodes[3], 8);
    node_slot_take(stage->model, &tomb_room_mesh_1_node, 1);
}

void tomb_room_nodes_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    if (map_current == MAP_TOMB_02) {
        return;
    }
    matrix_stack_push();
    if (room == 8 || room == 9 || room == 21) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 0; i < ROOM_NODES; i++) {
            // @bug memory: here and below, a full matrix_pool leaves the node
            // with a null matrix, and node_mesh_queue reads through it
            tomb_room_nodes[i]->matrix = matrix_pool_add(&matrix_current);
            tomb_room_nodes[i]->alpha = 1.0F;
            if (!world_paused) {
                stage_node_light(stage, tomb_room_nodes[i]);
            }
            node_mesh_queue(stage->model, tomb_room_nodes[i], DRAW_GROUP_FRAME);
        }
    }
    if (room == 5 || room == 6 || room == 20) {
        matrix_load(&map_frames[map_frame_current].to_world);
        tomb_room_mesh_1_node->matrix = matrix_pool_add(&matrix_current);
        tomb_room_mesh_1_node->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tomb_room_mesh_1_node);
        }
        node_mesh_queue(stage->model, tomb_room_mesh_1_node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

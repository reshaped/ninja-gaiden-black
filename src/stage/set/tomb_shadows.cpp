// casters and light positions for the three tomb shadows

#include <stddef.h>
#include "map/frame.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/mesh.h"
#include "model/model.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/set/casters.h"
#include "stage/set/tomb.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// how many SOBJ_TM_BALL objects tomb_12_shadow_want listed
unsigned char tomb_12_shadow_unit_count;

// the next of tomb_12_shadow_units that tomb_12_shadow_list takes
unsigned char *tomb_12_shadow_unit_next;

// index in units, or HYU_UNIT_NONE
int tomb_hyudo_shadow_hyu_l_unit;

// the indices in units of the SOBJ_TM_BALL objects
#define TM_BALL_UNITS 12
unsigned char tomb_12_shadow_units[TM_BALL_UNITS];

int tomb_kasek_shadow_unit;

// index in units, or HYU_UNIT_NONE
int tomb_hyudo_shadow_hyu_r_unit;

int tomb_kasek_shadow_kas_f_unit;

int tomb_hyudo_shadow_unit;

// a player this far below the map's origin is too low for tomb_kasek_shadow
#define KASEK_SHADOW_DEPTH 73.0F

int tomb_kasek_shadow_want(void *argument)
{
    int answer = 0;
    if (scene_current == SCENE_TOMB_KASEK) {
        return 0;
    }
    Vector lowest = {0.0F, -KASEK_SHADOW_DEPTH, 0.0F};
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&lowest.x);
    matrix_pop(1);
    if (lowest.y > units[0].position[1]) {
        return 0;
    }
    // @bug logic: when CHAR_KAS_F is absent its saved index selects the current
    // occupant of the old slot, or the player before the first match
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER) {
            if (unit->kind == CHAR_KASEK && unit->model) {
                answer = PROJECTOR_START;
                tomb_kasek_shadow_unit = i;
                tomb_kasek_shadow.model =
                    units[tomb_kasek_shadow_unit].model->file;
            } else if (unit->kind == CHAR_KAS_F && unit->model) {
                tomb_kasek_shadow_kas_f_unit = i;
            }
        }
    }
    return answer;
}

// each character's meshes whose first nodes cast, as casters.h has them
#define KASEK_FIRST_MESH 43
#define KASEK_MESHES 29
#define KAS_F_FIRST_MESH 42
#define KAS_F_MESHES 28
// the most SOBJ_TM_KHORM that cast, and the move each must be in
#define KHORMS 5
#define KHORM_CASTING_MOVE 1

// this and the other two lists return 0, so casters are listed at each step
int tomb_kasek_shadow_list(void *argument)
{
    ShadowCaster casters[KASEK_MESHES + KAS_F_MESHES + KHORMS + 1];
    ShadowCaster *caster = casters;
    int khorms = 0;
    caster = shadow_casters_from_unit(caster, &units[tomb_kasek_shadow_unit],
                                      KASEK_FIRST_MESH, KASEK_MESHES);
    caster =
        shadow_casters_from_unit(caster, &units[tomb_kasek_shadow_kas_f_unit],
                                 KAS_F_FIRST_MESH, KAS_F_MESHES);
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_TM_KHORM &&
            unit->move == KHORM_CASTING_MOVE) {
            caster->model = unit->model;
            caster->node = model_node_first(unit->model, 0);
            khorms++;
            caster++;
        }
        if (khorms == KHORMS) {
            break;
        }
    }
    caster->model = NULL;
    caster->node = NULL;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 0;
}

int tomb_kasek_shadow_draw(void *argument)
{
    Vector eye = {2.77F, 0.0F, -1.51F};
    Vector target = {-1.43F, -65.4F, 2.62F};
    shadow_light_store(&eye, &target);
    return 1;
}

int tomb_12_shadow_want(void *argument)
{
    int answer = 0;
    tomb_12_shadow_unit_count = 0;
    unsigned char *list = tomb_12_shadow_units;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; unit++, i++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_TM_BALL &&
            unit->model) {
            // @bug memory: a SOBJ_TM_BALL past the TM_BALL_UNITS'th is written
            // past the end of tomb_12_shadow_units
            *list++ = i;
            answer = PROJECTOR_START;
            tomb_12_shadow_unit_count++;
        }
    }
    tomb_12_shadow_unit_next = tomb_12_shadow_units;
    if (answer) {
        tomb_12_shadow.model = units[tomb_12_shadow_units[0]].model->file;
    }
    return answer;
}

#define TM_BALL_CASTERS 10 // the list's room, its end included

int tomb_12_shadow_list(void *argument)
{
    // @bug memory: the tenth SOBJ_TM_BALL leaves no room for the list's end,
    // which is written past casters. so is each ball after it
    ShadowCaster casters[TM_BALL_CASTERS];
    ShadowCaster *caster = casters;
    for (unsigned int i = 0; i < tomb_12_shadow_unit_count; i++) {
        Unit *unit = &units[*tomb_12_shadow_unit_next++];
        caster->model = unit->model;
        caster->node = unit->part_nodes[0];
        caster++;
    }
    caster->model = NULL;
    caster->node = NULL;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES | SHADOW_RECEIVE_UNITS;
    caster_unit_filter = tomb_unit_is_tm_michi;
    shadow_casters_add(casters);
    return 0;
}

// the light stands at one of two eyes. each serves its room and the next, and
// no other room has the shadow
#define FIRST_EYE_ROOM 8
#define SECOND_EYE_ROOM 10

int tomb_12_shadow_draw(void *argument)
{
    Vector first_eye = {-14.0F, 0.0F, -53.0F};
    Vector first_target = {-14.0F, -154.12F, -53.02F};
    Vector second_eye = {15.13F, 0.0F, -22.87F};
    Vector second_target = {15.13F, -154.12F, -22.88F};
    unsigned char room = units[0].room;
    if (room == FIRST_EYE_ROOM || room == FIRST_EYE_ROOM + 1) {
        shadow_light_store(&first_eye, &first_target);
    } else if (room == SECOND_EYE_ROOM || room == SECOND_EYE_ROOM + 1) {
        shadow_light_store(&second_eye, &second_target);
    } else {
        shadow_casters_on = 0;
        return 0;
    }
    return 1;
}

void tomb_12_shadow_end(void *argument)
{
    caster_unit_filter = 0;
}

int tomb_hyudo_shadow_want(void *argument)
{
    int answer = 0;
    tomb_hyudo_shadow_hyu_l_unit = HYU_UNIT_NONE;
    tomb_hyudo_shadow_hyu_r_unit = HYU_UNIT_NONE;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER) {
            if (unit->kind == CHAR_HYUDO && unit->model) {
                answer = PROJECTOR_START;
                tomb_hyudo_shadow_unit = i;
                tomb_hyudo_shadow.model =
                    units[tomb_hyudo_shadow_unit].model->file;
            }
            if (unit->kind == CHAR_HYU_L && unit->model) {
                tomb_hyudo_shadow_hyu_l_unit = i;
            }
            if (unit->kind == CHAR_HYU_R && unit->model) {
                tomb_hyudo_shadow_hyu_r_unit = i;
            }
        }
    }
    return answer;
}

int tomb_hyudo_shadow_list(void *argument)
{
    ShadowCaster casters[HYUDO_MESHES + 2 * HYU_MESHES + 1];
    ShadowCaster *caster = casters;
    Unit *unit = &units[tomb_hyudo_shadow_unit];
    for (unsigned int i = 0; i < HYUDO_MESHES; caster++, i++) {
        caster->model = unit->model;
        caster->node = model_node_first(unit->model, i + HYUDO_FIRST_MESH);
    }
    if (tomb_hyudo_shadow_hyu_l_unit >= 0) {
        unit = &units[tomb_hyudo_shadow_hyu_l_unit];
        for (unsigned int i = 0; i < HYU_MESHES; i++) {
            Mesh *mesh = model_mesh(unit->model, i);
            if (mesh->kind == MESH_KIND_PLACED_PART ||
                mesh->kind == MESH_KIND_JOINT) {
                caster->model = unit->model;
                caster->node = model_node_first(unit->model, i);
                caster++;
            }
        }
    }
    if (tomb_hyudo_shadow_hyu_r_unit >= 0) {
        unit = &units[tomb_hyudo_shadow_hyu_r_unit];
        for (unsigned int i = 0; i < HYU_MESHES; i++) {
            Mesh *mesh = model_mesh(unit->model, i);
            if (mesh->kind == MESH_KIND_PLACED_PART ||
                mesh->kind == MESH_KIND_JOINT) {
                caster->model = unit->model;
                caster->node = model_node_first(unit->model, i);
                caster++;
            }
        }
    }
    caster->model = NULL;
    caster->node = NULL;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 0;
}

// the radius about CHAR_HYUDO's position that the caster buffer's view holds
#define HYUDO_SHADOW_RADIUS 7.0F

int tomb_hyudo_shadow_draw(void *argument)
{
    shadow_light_place(&shadow_target, &shadow_eye,
                       &units[tomb_hyudo_shadow_unit].positions[0],
                       &shadow_direction, HYUDO_SHADOW_EYE_DISTANCE,
                       HYUDO_SHADOW_RADIUS);
    return 1;
}

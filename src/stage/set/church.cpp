// the church stages' handlers, and their shadows and receiver rules

#include <stddef.h>
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/link.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/set/casters.h"
#include "stage/set/church.h"
#include "stage/set/tailon_a.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/church/values.inc"

#define CHURCH_03_LIGHTS_SCENE 0xe // church_03_scene_e_draw draws in it

// the piece that turns in STG_CHRCH_02 and STG_CHRCH_06, and the keys of the
// signals that turn it and put it back
#define TURNING_MESH 0x14
#define TURN_START_KEY 0
#define TURN_RESET_KEY 1

int church_aruma_shadow_want(void);
int church_aruma_shadow_list(void);
int church_aruma_shadow_draw(void);
int church_04_shadow_want(void);
int church_04_shadow_list(void);
int church_04_shadow_draw(void);

// nothing steps this projector, so its tests never run
ShadowProjector church_aruma_shadow = {NULL,
                                       ARUMA_SHADOW_IMAGE,
                                       (ProjectorTest)church_aruma_shadow_want,
                                       (ProjectorTest)church_aruma_shadow_list,
                                       (ProjectorTest)church_aruma_shadow_draw,
                                       NULL};

ShadowProjector church_04_shadow = {NULL,
                                    CHURCH_04_SHADOW_IMAGE,
                                    (ProjectorTest)church_04_shadow_want,
                                    (ProjectorTest)church_04_shadow_list,
                                    (ProjectorTest)church_04_shadow_draw,
                                    NULL};

// each stage's receiver rules, for both buffers. STG_CHRCH_03 has a second set
// for while a CHAR_ARUMA is in play
unsigned short church_01_rules[8] = {
#include "stage/set/church/church_01_rules.inc"
};

unsigned short church_03_rules_aruma[10] = {
#include "stage/set/church/church_03_rules_aruma.inc"
};

unsigned short church_03_rules[8] = {
#include "stage/set/church/church_03_rules.inc"
};

unsigned short church_04_rules[7] = {
#include "stage/set/church/church_04_rules.inc"
};

unsigned short church_05_rules[7] = {
#include "stage/set/church/church_05_rules.inc"
};

unsigned short church_02_rules[60] = {
#include "stage/set/church/church_02_rules.inc"
};

ModelNode *church_04_proximity_low_node;

ModelNode *church_05_node;

// the index of the CHAR_REI that casts church_04_shadow, or UNITS for none
int church_04_shadow_rei;

ModelNode *church_03_node_without_aruma;

// the index of the CHAR_DOKU that casts church_04_shadow, or UNITS for none
int church_04_shadow_doku;

ModelNode *church_04_proximity_high_node;

// the index of the CHAR_ARUMA that casts church_aruma_shadow
int church_aruma_shadow_unit;

ModelNode *church_03_node_with_aruma;

ModelNode *church_04_proximity_node;

int church_node_slots_reset(void)
{
    for (int i = 0; i < NODE_SLOTS - 1; i++) {
        model_node_slots[i].state = NODE_SLOT_FREE;
    }
    model_node_slots[NODE_SLOTS - 1].state = NODE_SLOT_END;
    return 0;
}

int church_01_step(Stage *stage, StageMessage *message)
{
    church_wind_switch(message->id);
    return 0;
}

int church_01_start(Stage *stage)
{
    stage_shadow_rules_set(stage, church_01_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, church_01_rules, SHADOW_BUFFER_CASTER);
    shadow_mode = SHADOW_MODE_IDLE;
    return 0;
}

// @hack link: forced in line for church_02_step and church_06_step
static __forceinline void turning_piece_kind_set(Stage *stage, short id)
{
    StagePiece *piece = stage->pieces;
    StageSignal *start = stage_signal_find(id, TURN_START_KEY);
    StageSignal *reset = stage_signal_find(id, TURN_RESET_KEY);
    unsigned short i;
    for (i = 0; i < STAGE_PIECES; i++, piece++) {
        if (piece->mesh == TURNING_MESH) {
            break;
        }
    }
    if (i != STAGE_PIECES) {
        if (start) {
            // @bug logic: the dispatch counts a signal's first step before this
            // runs. so steps is 0 only for a signal raised while the world is
            // paused, and any other never gives PIECE_TURNING_START
            piece->kind =
                start->steps == 0 ? PIECE_TURNING_START : PIECE_TURNING;
        }
        if (reset) {
            piece->kind = PIECE_TURNING_RESET;
        }
    }
}

int church_02_step(Stage *stage, StageMessage *message)
{
    turning_piece_kind_set(stage, STG_CHRCH_02);
    church_wind_switch(message->id);
    return 0;
}

int church_06_step(Stage *stage)
{
    turning_piece_kind_set(stage, STG_CHRCH_06);
    return 0;
}

int church_02_start(Stage *stage)
{
    stage_shadow_rules_set(stage, church_02_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, church_02_rules, SHADOW_BUFFER_CASTER);
    return 0;
}

int church_03_step(Stage *stage)
{
    unsigned int i;
    Unit *unit = units;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_ARUMA) {
            break;
        }
    }
    if (i != UNITS) {
        stage_shadow_rules_set(stage, church_03_rules_aruma,
                               SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, church_03_rules_aruma,
                               SHADOW_BUFFER_CASTER);
    } else {
        stage_shadow_rules_set(stage, church_03_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, church_03_rules, SHADOW_BUFFER_CASTER);
    }
    return 0;
}

#define CHURCH_03_CASTER_KEY 2

int church_03_start(Stage *stage)
{
    shadow_rule_slot_stages[SHADOW_BUFFER_CASTER] = stage - stages;
    shadow_rule_slot_keys[SHADOW_BUFFER_CASTER] = CHURCH_03_CASTER_KEY;
    shadow_mode = SHADOW_MODE_IDLE;
    node_slot_take(stage->model, &church_03_node_without_aruma, 0xb);
    node_slot_take(stage->model, &church_03_node_with_aruma, 0xc);
    church_03_scene_e_start(stage);
    return 0;
}

int church_03_draw(Stage *stage, StageMessage *message)
{
    if (scene_current == SCENE_NONE) {
        Unit *unit = units;
        for (unsigned int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_ARUMA) {
                focus_receivers_enabled = 0;
                fog_clear_asked = 1;
                fog_clear_wanted = 1;
                break;
            }
        }
    }
    church_03_nodes_draw(stage);
    if (scene_current == CHURCH_03_LIGHTS_SCENE) {
        church_03_scene_e_draw(stage);
    }
    return 0;
}

int church_04_start(Stage *stage)
{
    shadow_mode = SHADOW_MODE_IDLE;
    stage_shadow_rules_set(stage, church_04_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, church_04_rules, SHADOW_BUFFER_CASTER);
    church_04_rings_start(stage);
    Model *model = stage->model;
    node_slot_take(model, &church_04_proximity_node, 0x19);
    node_slot_take(model, &church_04_proximity_low_node, 7);
    node_slot_take(model, &church_04_proximity_high_node, 8);
    return 0;
}

int church_04_end(Stage *stage)
{
    shadow_projector_end(&church_04_shadow, NULL);
    node_slots_release(stage->model);
    stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_CASTER);
    return 0;
}

// the caster buffer switches keys at CHURCH_04_LATE_KEY_CLOCK
#define CHURCH_04_EARLY_KEY 5
#define CHURCH_04_LATE_KEY 3
#define CHURCH_04_LATE_KEY_CLOCK 0x12b6

int church_04_draw(Stage *stage)
{
    shadow_projector_step(&church_04_shadow, NULL);
    if (scene_clock < CHURCH_04_LATE_KEY_CLOCK) {
        shadow_rule_slot_stages[SHADOW_BUFFER_CASTER] = stage - stages;
        shadow_rule_slot_keys[SHADOW_BUFFER_CASTER] = CHURCH_04_EARLY_KEY;
    } else {
        shadow_rule_slot_stages[SHADOW_BUFFER_CASTER] = stage - stages;
        shadow_rule_slot_keys[SHADOW_BUFFER_CASTER] = CHURCH_04_LATE_KEY;
    }
    church_04_rings_draw(stage);
    church_04_proximity_nodes_draw(stage);
    tailon_a_proximity_fog_apply();
    return 0;
}

// the chapter where mesh 0x14 replaces 0x15
#define CHURCH_05_LATE_CHAPTER 12

int church_05_start(Stage *stage)
{
    if (chapter < CHURCH_05_LATE_CHAPTER) {
        node_slot_take(stage->model, &church_05_node, 0x15);
    } else {
        node_slot_take(stage->model, &church_05_node, 0x14);
    }
    stage_shadow_rules_set(stage, church_05_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, church_05_rules, SHADOW_BUFFER_CASTER);
    return 0;
}

int church_nodes_rules_end(Stage *stage)
{
    node_slots_release(stage->model);
    stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_CASTER);
    return 0;
}

int church_05_draw(Stage *stage)
{
    church_05_node_draw(stage);
    return 0;
}

// CHAR_ARUMA casts with the first node of each of these meshes
#define ARUMA_FIRST_MESH 0x19
#define ARUMA_MESHES 23

int church_aruma_shadow_want(void)
{
    int found = 0;
    if (scene_current == CHURCH_03_LIGHTS_SCENE) {
        return found;
    }
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_ARUMA &&
            unit->model) {
            found = PROJECTOR_START;
            church_aruma_shadow_unit = i;
            church_aruma_shadow.model = units[i].model->file;
            break;
        }
    }
    return found;
}

int church_aruma_shadow_list(void)
{
    ShadowCaster casters[ARUMA_MESHES + 1];
    ShadowCaster *at = casters;
    Unit *unit = &units[church_aruma_shadow_unit];
    at = shadow_casters_from_unit(at, unit, ARUMA_FIRST_MESH, ARUMA_MESHES);
    at->model = NULL;
    at->node = NULL;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

int church_aruma_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &units[church_aruma_shadow_unit].positions[0]);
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

// in scene_clock. CHAR_REI's shadow is off from after each _AFTER through its
// _THROUGH, and CHAR_DOKU's is on from DOKU_SHADOW_FROM
#define REI_NO_SHADOW_AFTER 0x474
#define REI_NO_SHADOW_THROUGH 0x762
#define REI_NO_SHADOW_AGAIN_AFTER 0x10cc
#define REI_NO_SHADOW_AGAIN_THROUGH 0x12a2
#define DOKU_SHADOW_FROM 0x8e8

// the shadow runs in a scene with a SOBJ_GL_SDW02, whose model's file holds its
// texture
int church_04_shadow_want(void)
{
    int found = 0;
    if (scene_current == SCENE_NONE) {
        return found;
    }
    unsigned int i;
    Unit *unit;
    for (i = 0, unit = units; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_REI &&
            unit->model) {
            church_04_shadow_rei = i;
            break;
        }
    }
    if (i == UNITS) {
        church_04_shadow_rei = UNITS;
    }
    if ((scene_clock > REI_NO_SHADOW_AFTER &&
         scene_clock <= REI_NO_SHADOW_THROUGH) ||
        (scene_clock > REI_NO_SHADOW_AGAIN_AFTER &&
         scene_clock <= REI_NO_SHADOW_AGAIN_THROUGH)) {
        church_04_shadow_rei = UNITS;
    }
    for (i = 0, unit = units; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_DOKU &&
            unit->model) {
            church_04_shadow_doku = i;
            break;
        }
    }
    if (i == UNITS) {
        church_04_shadow_doku = UNITS;
    }
    if (scene_clock < DOKU_SHADOW_FROM) {
        church_04_shadow_doku = UNITS;
    }
    for (i = 0, unit = units; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_SDW02 &&
            unit->model) {
            church_04_shadow.model = units[i].model->file;
            found = PROJECTOR_START;
            break;
        }
    }
    return found;
}

// it returns 0, to list the casters again each step as they come and go
int church_04_shadow_list(void)
{
    ShadowCaster casters[REI_MESHES + DOKU_MESHES + 1];
    ShadowCaster *at = casters;
    if (church_04_shadow_rei != UNITS) {
        Unit *unit = &units[church_04_shadow_rei];
        at = shadow_casters_from_unit(at, unit, REI_FIRST_MESH, REI_MESHES);
    }
    if (church_04_shadow_doku != UNITS) {
        Unit *unit = &units[church_04_shadow_doku];
        at = shadow_casters_from_unit(at, unit, DOKU_FIRST_MESH, DOKU_MESHES);
    }
    at->model = NULL;
    at->node = NULL;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 0;
}

int church_04_shadow_draw(void)
{
    Vector point;
    Vector eye;
    if (church_04_shadow_doku != UNITS && church_04_shadow_rei != UNITS) {
        vector_add(&point, &units[church_04_shadow_rei].positions[0],
                   &units[church_04_shadow_doku].positions[0]);
        vector_scale(&point, &point, 0.5F);
    } else if (church_04_shadow_doku != UNITS) {
        // @bug memory: this arm and the next are swapped. each aims the light
        // at the unit that isn't casting. its index is UNITS, so the point is
        // read past the end of units
        vector_copy3(&point, &units[church_04_shadow_rei].positions[0]);
    } else if (church_04_shadow_rei != UNITS) {
        vector_copy3(&point, &units[church_04_shadow_doku].positions[0]);
    } else {
        return 0;
    }
    shadow_light_behind(&eye, &point, &light_view_direction,
                        SHADOW_EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

// the skinned pass: a unit's meshes drawn again with the skinned shaders

#include "character/info.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/skinned.h"
#include "effect/unit.h"
#include "item/info.h"
#include "item/table.h"
#include "item/unit.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "object/info.h"
#include "render/pass_states.h"
#include "render/shader.h"
#include "render/skinned_shader.h"
#include "unit/fade.h"
#include "unit/lookup.h"
#include "unit/unit.h"

#define PASS_ALPHA 0.1F // what a unit fades to while it has the pass
#define FVF_TWO_WEIGHTS 0x8 // set in D3DFVF_XYZB2 to XYZB4, not in XYZB1

unsigned char unit_effect_records[UNITS][EFFECT_RECORD_KINDS];

void unit_skinned_pass_queue(Unit *unit)
{
    if (!unit) {
        return;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        return;
    }
    if (!unit->shown) {
        return;
    }
    if (!unit->model) {
        return;
    }
    if (unit->alpha <= 0.0F) {
        return;
    }
    unit_used_by_effects[unit - units] = 1;
    if (unit->family == UNIT_CHARACTER) {
        CharacterInfo *info = &character_infos[unit->record];
        if (info->in_use) {
            int count = model_mesh_count(unit->model);
            ModelNode *node = unit->model->nodes.first;
            unit_fade_for_one_step(unit, PASS_ALPHA, UNIT_FADE_SKINNED);
            for (int i = 0; i < count; i++) {
                switch (model_file_mesh(unit->model->file, i)->kind) {
                case MESH_KIND_PLACED_PART:
                case MESH_KIND_COMMAND:
                    shader_pair_queue(
                        skinned_pair_unweighted, node, PASS_STATES_MESH, 0, 0,
                        STATE_MATERIAL_CALLBACK(skinned_states_set_unweighted),
                        0, 0, 0);
                    break;
                case MESH_KIND_JOINT:
                    if (model_file_mesh(unit->model->file, i)
                            ->parts[0]
                            .material->run->vertex_shader &
                        FVF_TWO_WEIGHTS) {
                        shader_pair_queue(skinned_pair_two_weights, node,
                                          PASS_STATES_MESH, 0, 0,
                                          STATE_MATERIAL_CALLBACK(
                                              skinned_states_set_two_weights),
                                          0, 0, 0);
                    } else {
                        shader_pair_queue(skinned_pair_one_weight, node,
                                          PASS_STATES_MESH, 0, 0,
                                          STATE_MATERIAL_CALLBACK(
                                              skinned_states_set_one_weight),
                                          0, 0, 0);
                    }
                    break;
                }
                node = node->first_of_next_mesh;
            }
        }
        for (int slot = 0; slot < CHARACTER_SLOTS; slot++) {
            if (info->slot_items[slot] == ITEM_NONE) {
                return;
            }
            Unit *item = unit_carried_item(unit, slot);
            if (item && item_infos[item->record].in_use) {
                unit_skinned_pass_queue(item);
            }
        }
    } else if (unit->family == UNIT_ITEM) {
        ItemInfo *info = &item_infos[unit->record];
        if (!info->in_use) {
            return;
        }
        ModelNode *node = unit->model->nodes.first;
        unit_fade_for_one_step(unit, PASS_ALPHA, UNIT_FADE_SKINNED);
        for (int i = 0; i < info->part_count; i++) {
            if (unit->part_used[i]) {
                shader_pair_queue(
                    skinned_pair_unweighted, node, PASS_STATES_MESH, 0, 0,
                    STATE_MATERIAL_CALLBACK(skinned_states_set_unweighted), 0,
                    0, 0);
            }
            node = node->first_of_next_mesh;
        }
    } else if (unit->family == UNIT_OBJECT) {
        ObjectInfo *info = &object_infos[unit->record];
        if (!info->used) {
            return;
        }
        ModelNode *node = unit->model->nodes.first;
        unit_fade_for_one_step(unit, PASS_ALPHA, UNIT_FADE_SKINNED);
        for (int i = 0; i < info->part_count; i++) {
            if (unit->part_used[i]) {
                shader_pair_queue(
                    skinned_pair_unweighted, node, PASS_STATES_MESH, 0, 0,
                    STATE_MATERIAL_CALLBACK(skinned_states_set_unweighted), 0,
                    0, 0);
            }
            node = node->first_of_next_mesh;
        }
    }
}

void units_skinned_pass_queue(void)
{
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family != UNIT_NO_FAMILY && unit->family != UNIT_ITEM) {
            Unit **record =
                (Unit **)unit_effect_record(unit, EFFECT_SKINNED_PASS);
            if (record && *record) {
                unit_skinned_pass_queue(unit);
            }
        }
    }
}

void unit_skinned_pass_set(Unit *unit, int on)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    EffectRecordPool *pool = effect_record_pool_find(EFFECT_SKINNED_PASS);
    if (!pool) {
        return;
    }
    if (on == 1) {
        if (bytes[EFFECT_SKINNED_PASS] == EFFECT_NO_RECORD) {
            effect_skinned_pass_record_attach((Unit **)pool->records, unit);
        }
    } else {
        unit_fade_for_one_step(unit, 1.0F, UNIT_FADE_SKINNED);
        // @bug memory: a missing pass indexes past the 32 entries with
        // EFFECT_NO_RECORD. release treats any nonzero value there as a unit
        // pointer, clears its record byte and then clears the out-of-bounds
        // entry
        pool->release(pool->records, bytes[EFFECT_SKINNED_PASS], pool->kind);
    }
}

bool unit_has_skinned_pass(Unit *unit)
{
    unsigned char family = unit ? unit->family : UNIT_NO_FAMILY;
    if (family == UNIT_NO_FAMILY) {
        return false;
    }
    if (unit->tag == SKINNED_PASS_TAG) {
        return true;
    }
    if (family == UNIT_ITEM) {
        return unit_has_skinned_pass(item_unit_carrier_or_owner(unit));
    }
    Unit **record = (Unit **)unit_effect_record(unit, EFFECT_SKINNED_PASS);
    if (record) {
        return *record ? true : false;
    }
    return false;
}

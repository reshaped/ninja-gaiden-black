// the effect record pools, their attach and release, and the particle slots

#include "effect/record.h"
#include "effect/effect.h"
#include "effect/kind_records.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/record/values.inc"

void effect_blood_record_release(void *records, unsigned char index, int kind);
char effect_blood_record_attach(void *records, Unit *unit, int kind);
void effect_unit_in_water_record_release(void *records, unsigned char index,
                                         int kind);
char effect_unit_in_water_record_attach(void *records, Unit *unit, int kind);
void effect_skinned_pass_record_release(void *records, unsigned char index,
                                        int kind);
char effect_fire_ninpo_record_attach(void *records, Unit *unit, int kind);
void effect_wreck_sparks_record_release(void *records, unsigned char index,
                                        int kind);
char effect_wreck_sparks_record_attach(void *records, Unit *unit, int kind);
void unit_particle_slots_release(int unit);
void effect_rocket_record_release(void *records, unsigned char index, int kind);
char effect_rocket_record_attach(void *records, Unit *unit, int kind);
void effect_fire_ninpo_record_release(void *records, unsigned char index,
                                      int kind);
char effect_warp_record_attach(void *records, Unit *unit, int kind);
void effect_gunshot_record_release(void *records, unsigned char index,
                                   int kind);
char effect_gunshot_record_attach(void *records, Unit *unit, int kind);

static inline void particle_slot_release(ParticleSlot *slot)
{
    if (slot) {
        particle_list_free(slot->list);
        slot->list = 0;
    }
}

// the recovered sizes describe Xbox memory. index the live arrays with
// the same stride as the typed attach and release functions
#ifdef NGB_ARM64
#define EFFECT_RECORD_STRIDE(records, size) sizeof((records)[0])
#else
#define EFFECT_RECORD_STRIDE(records, size) size
#endif

EffectRecordPool effect_record_pools[] = {
    {EFFECT_RECORD_POOLS_0_KIND, EFFECT_RECORD_POOLS_0_FAMILY,
     EFFECT_RECORD_STRIDE(effect_blood_records, EFFECT_RECORD_POOLS_0_SIZE),
     effect_blood_record_release, effect_blood_record_attach,
     effect_blood_records},
    {EFFECT_RECORD_POOLS_1_KIND, EFFECT_RECORD_POOLS_1_FAMILY,
     EFFECT_RECORD_STRIDE(effect_unit_in_water_records,
                          EFFECT_RECORD_POOLS_1_SIZE),
     effect_unit_in_water_record_release, effect_unit_in_water_record_attach,
     effect_unit_in_water_records},
    {EFFECT_RECORD_POOLS_2_KIND, EFFECT_RECORD_POOLS_2_FAMILY,
     EFFECT_RECORD_STRIDE(effect_skinned_pass_records,
                          EFFECT_RECORD_POOLS_2_SIZE),
     effect_skinned_pass_record_release, 0, effect_skinned_pass_records},
    {EFFECT_RECORD_POOLS_3_KIND, EFFECT_RECORD_POOLS_3_FAMILY,
     EFFECT_RECORD_STRIDE(effect_wreck_sparks_records,
                          EFFECT_RECORD_POOLS_3_SIZE),
     effect_wreck_sparks_record_release, effect_wreck_sparks_record_attach,
     effect_wreck_sparks_records},
    {EFFECT_RECORD_POOLS_4_KIND, EFFECT_RECORD_POOLS_4_FAMILY,
     EFFECT_RECORD_STRIDE(effect_fire_ninpo_records,
                          EFFECT_RECORD_POOLS_4_SIZE),
     effect_fire_ninpo_record_release, effect_fire_ninpo_record_attach,
     effect_fire_ninpo_records},
    {EFFECT_RECORD_POOLS_5_KIND, EFFECT_RECORD_POOLS_5_FAMILY,
     EFFECT_RECORD_STRIDE(effect_rocket_records, EFFECT_RECORD_POOLS_5_SIZE),
     effect_rocket_record_release, effect_rocket_record_attach,
     effect_rocket_records},
    {EFFECT_RECORD_POOLS_6_KIND, EFFECT_RECORD_POOLS_6_FAMILY,
     EFFECT_RECORD_STRIDE(effect_rocket_records, EFFECT_RECORD_POOLS_6_SIZE),
     effect_rocket_record_release, effect_rocket_record_attach,
     effect_rocket_records},
    {EFFECT_RECORD_POOLS_7_KIND, EFFECT_RECORD_POOLS_7_FAMILY,
     EFFECT_RECORD_STRIDE(effect_warp_records, EFFECT_RECORD_POOLS_7_SIZE),
     effect_fire_ninpo_record_release, effect_warp_record_attach,
     effect_warp_records},
    {EFFECT_RECORD_POOLS_8_KIND, EFFECT_RECORD_POOLS_8_FAMILY,
     EFFECT_RECORD_STRIDE(effect_gunshot_records, EFFECT_RECORD_POOLS_8_SIZE),
     effect_gunshot_record_release, effect_gunshot_record_attach,
     effect_gunshot_records},
    {EFFECT_RECORD_POOLS_9_KIND, EFFECT_RECORD_POOLS_9_FAMILY,
     EFFECT_RECORD_POOLS_9_SIZE, 0, 0, 0},
};

#undef EFFECT_RECORD_STRIDE

EffectMeshes effect_blood_variant_1_meshes[2] = {
#include "effect/record/effect_blood_variant_1_meshes.inc"
};

EffectFireNinpoRecord effect_fire_ninpo_records[EFFECT_FIRE_NINPO_RECORDS];
EffectUnitInWaterRecord effect_unit_in_water_records[EFFECT_RECORDS];
EffectRocketRecord effect_rocket_records[EFFECT_RECORDS];
EffectWreckSparksRecord effect_wreck_sparks_records[EFFECT_RECORDS];
Unit *effect_skinned_pass_records[EFFECT_RECORDS];
EffectFireNinpoRecord effect_warp_records[EFFECT_FIRE_NINPO_RECORDS];
EffectGunshotRecord effect_gunshot_records[EFFECT_GUNSHOT_RECORDS];
EffectBloodRecord effect_blood_records[EFFECT_RECORDS];
// effect_records_release_all sets it. nothing reads it
int effect_records_released = 0;
ParticleSlot particle_slots[PARTICLE_SLOTS] = {0};

void effect_records_release_all(void)
{
    // @bug logic: releasing with kind 0 leaves the unit record index intact.
    // the only caller runs before any unit owns a record
    for (int i = 0; i < EFFECT_RECORDS; i++) {
        effect_blood_record_release(effect_blood_records, i, 0);
    }
    for (int i = 0; i < EFFECT_RECORDS; i++) {
        effect_unit_in_water_record_release(effect_unit_in_water_records, i, 0);
    }
    for (int i = 0; i < EFFECT_RECORDS; i++) {
        effect_skinned_pass_record_release(effect_skinned_pass_records, i, 0);
    }
    for (int i = 0; i < EFFECT_RECORDS; i++) {
        effect_wreck_sparks_record_release(effect_wreck_sparks_records, i, 0);
    }
    for (int i = 0; i < EFFECT_RECORDS; i++) {
        effect_rocket_record_release(effect_rocket_records, i, 0);
    }
    for (int i = 0; i < EFFECT_FIRE_NINPO_RECORDS; i++) {
        effect_fire_ninpo_record_release(effect_fire_ninpo_records, i, 0);
    }
    for (int i = 0; i < EFFECT_FIRE_NINPO_RECORDS; i++) {
        effect_fire_ninpo_record_release(effect_warp_records, i, 0);
    }
    for (int i = 0; i < EFFECT_GUNSHOT_RECORDS; i++) {
        effect_gunshot_record_release(effect_gunshot_records, i, 0);
    }
    effect_records_released = 1;
}

void unit_effect_records_release_all(unsigned char *bytes)
{
    for (int kind = 0; kind < EFFECT_RECORD_KINDS; kind++) {
        EffectRecordPool *pool = effect_record_pool_find(kind);
        if (pool && pool->release && bytes[kind] != EFFECT_NO_RECORD) {
            pool->release(pool->records, bytes[kind], pool->kind);
        }
        bytes[kind] = EFFECT_NO_RECORD;
    }
}

EffectRecordPool *effect_record_pool_find(int kind)
{
    for (EffectRecordPool *pool = effect_record_pools;
         pool->kind != EFFECT_NO_KIND; pool++) {
        if (pool->kind == kind) {
            return pool;
        }
    }
    return 0;
}

void *unit_effect_record(Unit *unit, int kind)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    // @hack redundant: the test of the row, which is never null
    if (!bytes) {
        return 0;
    }
    EffectRecordPool *pool = effect_record_pool_find(kind);
    if (!pool) {
        return 0;
    }
    unsigned char index = bytes[kind];
    if (index == EFFECT_NO_RECORD) {
        return 0;
    }
    return (char *)pool->records + index * pool->size;
}

void unit_effect_records_attach(Unit *unit)
{
    for (int kind = 0; kind < EFFECT_RECORD_KINDS; kind++) {
        EffectRecordPool *pool = effect_record_pool_find(kind);
        if (pool && pool->attach && unit->family == pool->family) {
            pool->attach(pool->records, unit, pool->kind);
        }
    }
}

void unit_effect_records_release(Unit *unit)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    // @hack redundant: the test of the row, which is never null
    if (bytes) {
        unit_effect_records_release_all(bytes);
    }
}

void effect_blood_record_release(void *records, unsigned char index, int kind)
{
    EffectBloodRecord *record = (EffectBloodRecord *)records + index;
    if (record->list) {
        particle_list_free(record->list);
    }
    if (record->unit) {
        unit_effect_records[record->unit - units][kind] = EFFECT_NO_RECORD;
    }
    record->unit = 0;
    record->kind = EFFECT_BLOOD_RECORD_FREE;
    record->between_kind = EFFECT_BLOOD_RECORD_FREE;
    record->list = 0;
}

// the kinds of particle of the variants that draw from LOADED_MODEL
#define VARIANT_1_EFFECT 0xcc
#define VARIANT_0_BETWEEN_EFFECT 0
#define VARIANT_1_BETWEEN_EFFECT 0xcd

char effect_blood_record_attach(void *records, Unit *unit, int kind)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    UnitKindVariant *entry = effect_blood_variant_find(unit->kind);
    if (!entry) {
        return -1;
    }
    if (entry->variant == EFFECT_BLOOD_SPARKS) {
        return -1;
    }
    EffectBloodRecord *record = (EffectBloodRecord *)records;
    unsigned char i;
    for (i = 0; i < EFFECT_RECORDS; i++, record++) {
        const unsigned short &record_kind = +record->kind;
        if (record_kind == EFFECT_BLOOD_RECORD_FREE) {
            break;
        }
    }
    if (i >= EFFECT_RECORDS) {
        return -1;
    }
    bytes[kind] = i;
    Model *model;
    // @bug logic: effect_blood_emit_between requires between_list. no case
    // allocates it, so the emitter never produces particles
    switch (entry->variant) {
    case EFFECT_BLOOD_PLAIN:
        record->kind = EFFECT_BLOOD;
        record->between_kind = VARIANT_0_BETWEEN_EFFECT;
        record->unit = 0;
        model = (Model *)loaded_files[LOADED_MODEL].data;
        record->list = particle_list_take(model, PARTICLE_DRAW_ANIMATED,
                                          particle_step_decal_at_hit,
                                          &effect_meshes[EFFECT_BLOOD]);
        break;
    case EFFECT_BLOOD_VARIANT_CC:
        record->kind = VARIANT_1_EFFECT;
        record->between_kind = VARIANT_1_BETWEEN_EFFECT;
        record->unit = 0;
        model = (Model *)loaded_files[LOADED_MODEL].data;
        record->list = particle_list_take(model, PARTICLE_DRAW_ANIMATED,
                                          particle_step_decal_at_hit,
                                          effect_blood_variant_1_meshes);
        break;
    case EFFECT_BLOOD_UNIT_MODEL:
        record->unit = unit;
        record->kind = EFFECT_BLOOD_UNIT_MODEL_EFFECT;
        record->between_kind = EFFECT_BLOOD_UNIT_MODEL_EFFECT;
        model = unit->model;
        record->list = particle_list_take(
            model, PARTICLE_DRAW_ANIMATED, particle_step_decal_at_hit,
            &effect_meshes[EFFECT_BLOOD_UNIT_MODEL_EFFECT]);
        break;
    default:
        // @bug memory: the unit index points to a free record. if another unit
        // claims it, releasing this unit frees the new owner's record
        return -1;
    }
    if (!record->list) {
        return -1;
    }
    record->list->meshes_end = PARTICLE_MESHES_REMOVE;
    return i;
}

void effect_unit_in_water_record_release(void *records, unsigned char index,
                                         int kind)
{
    EffectUnitInWaterRecord *record =
        (EffectUnitInWaterRecord *)records + index;
    if (record->unit) {
        unit_effect_records[record->unit - units][kind] = EFFECT_NO_RECORD;
    }
    record->unit = 0;
    record->unk_8 = 0;
    record->ending_steps = EFFECT_UNIT_IN_WATER_ENDING_UNSET;
    if (record->list) {
        particle_list_free(record->list);
    }
    for (int i = 0; i < EFFECT_UNIT_IN_WATER_POINTS; i++) {
        record->waits[i] = 0;
        record->volume_kinds[i] = 0;
    }
}

// the effect whose meshes EFFECT_UNIT_IN_WATER's list takes
#define UNIT_IN_WATER_LIST_EFFECT 0x2e

char effect_unit_in_water_record_attach(void *records, Unit *unit, int kind)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    EffectUnitInWaterRecord *record = (EffectUnitInWaterRecord *)records;
    unsigned char i;
    for (i = 0; i < EFFECT_RECORDS; i++, record++) {
        if (!record->unit) {
            break;
        }
    }
    if (i >= EFFECT_RECORDS) {
        return -1;
    }
    bytes[kind] = i;
    record->unit = unit;
    record->unk_8 = 0;
    record->ending_steps = EFFECT_UNIT_IN_WATER_ENDING_UNSET;
    record->list = particle_list_take(
        model, PARTICLE_DRAW_ANIMATED, particle_step_slow_banded,
        &effect_meshes[UNIT_IN_WATER_LIST_EFFECT]);
    if (!record->list) {
        return -1;
    }
    return i;
}

void effect_skinned_pass_record_release(void *records, unsigned char index,
                                        int kind)
{
    Unit **record = (Unit **)records + index;
    if (*record) {
        unit_effect_records[*record - units][kind] = EFFECT_NO_RECORD;
    }
    *record = 0;
}

char effect_skinned_pass_record_attach(Unit **records, Unit *unit)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    Unit **record = records;
    unsigned char i;
    for (i = 0; i < EFFECT_RECORDS; i++, record++) {
        if (!*record) {
            break;
        }
    }
    if (i >= EFFECT_RECORDS) {
        return -1;
    }
    bytes[EFFECT_SKINNED_PASS] = i;
    *record = unit;
    return i;
}

char effect_fire_ninpo_record_attach(void *records, Unit *unit, int kind)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    unsigned short unit_kind = unit->kind;
    Model *model = unit->model;
    if (unit_kind != ITEM_NINPO_00 && unit_kind != ITEM_KAEN_1 &&
        unit_kind != ITEM_KAEN_2 && unit_kind != ITEM_E_KAEN_3 &&
        unit_kind != ITEM_E_KAEN_1 && unit_kind != ITEM_E_KAEN_2) {
        return -1;
    }
    EffectFireNinpoRecord *record = (EffectFireNinpoRecord *)records;
    unsigned char i;
    for (i = 0; i < EFFECT_FIRE_NINPO_RECORDS; i++, record++) {
        if (!record->unit) {
            break;
        }
    }
    if (i >= EFFECT_FIRE_NINPO_RECORDS) {
        return -1;
    }
    bytes[kind] = i;
    record->unit = unit;
    record->list = particle_list_take(model, PARTICLE_DRAW_ANIMATED,
                                      particle_step_orbit_lit,
                                      &effect_meshes[EFFECT_FIRE_NINPO]);
    if (!record->list) {
        return -1;
    }
    // @hack redundant: the wind set as particle_list_take leaves it
    record->list->wind = 0.0F;
    record->list->meshes_end = PARTICLE_MESHES_REMOVE;
    return i;
}

void effect_wreck_sparks_record_release(void *records, unsigned char index,
                                        int kind)
{
    EffectWreckSparksRecord *record =
        (EffectWreckSparksRecord *)records + index;
    if (record->unit) {
        unit_effect_records[record->unit - units][kind] = EFFECT_NO_RECORD;
        unit_particle_slots_release(record->unit - units);
    }
    record->unit = 0;
    if (record->list) {
        particle_list_free(record->list);
    }
}

char effect_wreck_sparks_record_attach(void *records, Unit *unit, int kind)
{
    int unit_index = unit - units;
    unsigned char *bytes = unit_effect_records[unit_index];
    EffectWreckSparksRecord *record = (EffectWreckSparksRecord *)records;
    unsigned char i;
    for (i = 0; i < EFFECT_RECORDS; i++, record++) {
        if (!record->unit) {
            break;
        }
    }
    if (i >= EFFECT_RECORDS) {
        return -1;
    }
    if (unit->kind != CHAR_TANK && unit->kind != CHAR_HELI) {
        return -1;
    }
    bytes[kind] = i;
    record->unit = unit;
    record->list = particle_list_take(unit->model, PARTICLE_DRAW_ANIMATED,
                                      particle_step, 0);
    record->unk_48 = -1;
    record->below_shown = 0;
    if (!record->list) {
        return -1;
    }
    ParticleSlotKey key;
    // @hack spelling: fill the key and add the slots in each case instead of
    // once after the switch
    switch (unit->kind) {
    case CHAR_TANK:
        record->part = 0;
        record->offset.x = 0.0F;
        record->offset.y = 0.0F;
        record->offset.z = 0.0F;
        record->slots = 4;
        record->speed = 0.3F;
        record->scale = 0.4F;
        record->trails = 32;
        record->trail_speed = 0.15F;
        record->trail_scale = 1.0F;
        record->trail_distance = 15;
        record->centre_mesh = 0x14;
        record->point_mesh = 0x11;
        record->point_scale = 8.0F;
        record->point_lift = 8.0F;
        record->below_shown = 1;
        key.model = unit->model;
        key.unit = unit_index;
        key.source_mesh = 0x11;
        key.first_mesh = 0x12;
        key.second_mesh = 0x10;
        key.last_mesh = 0xf;
        for (int j = 0; j < record->slots; j++) {
            particle_slot_add(&key, PARTICLE_DRAW_QUEUED);
        }
        particle_slot_add(&key, PARTICLE_DRAW_MESHES);
        break;
    case CHAR_HELI:
        record->part = 0;
        record->offset.x = 0.0F;
        record->offset.y = -1.0F;
        record->offset.z = -1.0F;
        record->slots = 6;
        record->speed = 0.2F;
        record->scale = 1.0F;
        record->trails = 32;
        record->trail_speed = 0.2F;
        record->trail_scale = 2.0F;
        record->trail_distance = 8;
        record->centre_mesh = 0x16;
        record->point_mesh = 0x13;
        record->point_scale = 10.0F;
        record->point_lift = 8.0F;
        key.model = unit->model;
        key.unit = unit_index;
        key.source_mesh = 0x13;
        key.first_mesh = 0x14;
        key.second_mesh = 0x12;
        key.last_mesh = 0x11;
        for (int j = 0; j < record->slots; j++) {
            particle_slot_add(&key, PARTICLE_DRAW_QUEUED);
        }
        particle_slot_add(&key, PARTICLE_DRAW_MESHES);
        break;
    default:
        return -1;
    }
    return i;
}

ParticleSlot *particle_slot_find_free(void)
{
    ParticleSlot *result = 0;
    for (unsigned int i = 0; i < PARTICLE_SLOTS; i++) {
        if (!particle_slots[i].list) {
            result = &particle_slots[i];
            break;
        }
    }
    return result;
}

ParticleSlot *particle_slot_find(int unit, short draw, int n)
{
    int matched = 0;
    ParticleSlot *result = 0;
    for (unsigned int i = 0; i < PARTICLE_SLOTS; i++) {
        if (particle_slots[i].list && unit == particle_slots[i].key.unit &&
            draw == particle_slots[i].list->draw) {
            if (matched == n) {
                result = &particle_slots[i];
                break;
            }
            matched++;
        }
    }
    return result;
}

// a slot's sort depth until unit_particle_slots_set_sort sets another
#define SLOT_DEPTH 10.0F

ParticleSlot *particle_slot_add(const ParticleSlotKey *key, int draw)
{
    ParticleSlot *slot = particle_slot_find_free();
    if (!slot) {
        return 0;
    }
    slot->list = particle_list_take(key->model, draw, particle_slot_step, 0);
    if (!slot->list) {
        return 0;
    }
    // @hack redundant: the wind set as particle_list_take leaves it
    slot->list->wind = 0.0F;
    slot->list->meshes_end = PARTICLE_MESHES_REMOVE;
    slot->list->key.depth = SLOT_DEPTH;
    slot->key = *key;
    return slot;
}

void unit_particle_slots_release(int unit)
{
    for (unsigned int i = 0; i < PARTICLE_SLOTS; i++) {
        if (particle_slots[i].list && unit == particle_slots[i].key.unit) {
            particle_slot_release(&particle_slots[i]);
        }
    }
}

void unit_particle_slots_set_sort(int unit, float depth)
{
    for (unsigned int i = 0; i < PARTICLE_SLOTS; i++) {
        if (particle_slots[i].list && unit == particle_slots[i].key.unit) {
            particle_slots[i].list->key.depth = depth;
        }
    }
}

void effect_rocket_record_release(void *records, unsigned char index, int kind)
{
    EffectRocketRecord *record = (EffectRocketRecord *)records + index;
    if (record->unit) {
        unit_effect_records[record->unit - units][kind] = EFFECT_NO_RECORD;
    }
    record->unit = 0;
    if (record->list) {
        particle_list_free(record->list);
    }
}

char effect_rocket_record_attach(void *records, Unit *unit, int kind)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    if (unit->kind != ITEM_BULLT_07 && unit->kind != ITEM_M_BLT_07 &&
        unit->kind != ITEM_BULLT_09) {
        return -1;
    }
    EffectRocketRecord *record = (EffectRocketRecord *)records;
    unsigned char i;
    for (i = 0; i < EFFECT_RECORDS; i++, record++) {
        if (!record->unit) {
            break;
        }
    }
    if (i >= EFFECT_RECORDS) {
        return -1;
    }
    bytes[kind] = i;
    record->unit = unit;
    record->list = particle_list_take(unit->model, PARTICLE_DRAW_ANIMATED,
                                      particle_step_grow_phased, 0);
    if (!record->list) {
        return -1;
    }
    switch (unit->kind) {
    case ITEM_BULLT_07:
    case ITEM_M_BLT_07:
        record->mesh = 2;
        record->grown_mesh = 3;
        return i;
    case ITEM_BULLT_09:
        record->mesh = 0x20;
        record->grown_mesh = 0x21;
        return i;
    }
    return -1;
}

void effect_fire_ninpo_record_release(void *records, unsigned char index,
                                      int kind)
{
    EffectFireNinpoRecord *record = (EffectFireNinpoRecord *)records + index;
    if (record->unit) {
        unit_effect_records[record->unit - units][kind] = EFFECT_NO_RECORD;
    }
    record->unit = 0;
    if (record->list) {
        particle_list_free(record->list);
    }
}

char effect_warp_record_attach(void *records, Unit *unit, int kind)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    if (unit->kind != SOBJ_GL_WARP01) {
        return -1;
    }
    EffectFireNinpoRecord *record = (EffectFireNinpoRecord *)records;
    unsigned char i;
    for (i = 0; i < EFFECT_FIRE_NINPO_RECORDS; i++, record++) {
        if (!record->unit) {
            break;
        }
    }
    if (i >= EFFECT_FIRE_NINPO_RECORDS) {
        return -1;
    }
    bytes[kind] = i;
    record->unit = unit;
    record->list = particle_list_take(unit->model, PARTICLE_DRAW_MESHES,
                                      particle_step_facing_view, 0);
    if (!record->list) {
        return -1;
    }
    return i;
}

void effect_gunshot_record_release(void *records, unsigned char index, int kind)
{
    EffectGunshotRecord *record = (EffectGunshotRecord *)records + index;
    if (record->unit) {
        unit_effect_records[record->unit - units][kind] = EFFECT_NO_RECORD;
    }
    record->unit = 0;
    if (record->list) {
        particle_list_free(record->list);
    }
    if (record->blast_sparks) {
        particle_list_free(record->blast_sparks);
    }
}

// the effects whose meshes EFFECT_GUNSHOT's two lists take
#define GUNSHOT_LIST_EFFECT EFFECT_SHELL_CASING
#define GUNSHOT_SECOND_EFFECT EFFECT_BLAST_SPARKS

char effect_gunshot_record_attach(void *records, Unit *unit, int kind)
{
    unsigned char *bytes = unit_effect_records[unit - units];
    if (unit->kind != ITEM_AMY_GUN && unit->kind != ITEM_M_A_GUN) {
        return -1;
    }
    EffectGunshotRecord *record = (EffectGunshotRecord *)records;
    unsigned char i;
    for (i = 0; i < EFFECT_GUNSHOT_RECORDS; i++, record++) {
        if (!record->unit) {
            break;
        }
    }
    if (i >= EFFECT_GUNSHOT_RECORDS) {
        return -1;
    }
    bytes[kind] = i;
    record->unit = unit;
    record->list = particle_list_take(unit->model, PARTICLE_DRAW_MESHES,
                                      particle_step_bounce_sound,
                                      &effect_meshes[GUNSHOT_LIST_EFFECT]);
    if (!record->list) {
        // @bug memory: record->blast_sparks may still name the list that the
        // last release freed, which another record can hold by now. the next
        // release frees it again
        return -1;
    }
    record->blast_sparks = particle_list_take(
        unit->model, PARTICLE_DRAW_ANIMATED, particle_step_fade_from_peak,
        &effect_meshes[GUNSHOT_SECOND_EFFECT]);
    return i;
}

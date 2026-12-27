// effects share one record per unit and kind. particle slots hold lists keyed
// by unit and draw function
#ifndef EFFECT_RECORD_H
#define EFFECT_RECORD_H

#include "effect/kinds.h"
#include "math/vector.h"

struct Model;
struct Particle;
struct ParticleList;
struct Unit;

// record index in the pool for this effect kind and unit, or EFFECT_NO_RECORD
#define EFFECT_RECORD_KINDS 255
#define EFFECT_NO_RECORD 0xff
extern unsigned char unit_effect_records[][EFFECT_RECORD_KINDS];

// free records[index], with its lists. if it names a unit, clear that unit's
// byte for kind
typedef void (*EffectRecordRelease)(void *records, unsigned char index,
                                    int kind);
// return the record index or -1 if this unit gets no record. a failed
// allocation of list also returns -1 but leaves the unit holding a record with
// a null list. EFFECT_GUNSHOT's blast_sparks can be null in a record that
// attached
typedef char (*EffectRecordAttach)(void *records, Unit *unit, int kind);

// the records of one effect kind
struct EffectRecordPool {
    short kind;
    short family; // the UnitFamily of the units that hold them
    int size; // of a record, in bytes
    EffectRecordRelease release;
    EffectRecordAttach attach; // null for EFFECT_SKINNED_PASS
    void *records;
};

// EFFECT_BLOOD's: the list of a unit's blood, and the kinds its particles take.
// the list draws from the unit's model where both kinds are
// EFFECT_BLOOD_UNIT_MODEL_EFFECT, and otherwise from LOADED_MODEL
#define EFFECT_BLOOD_RECORD_FREE 0xff // both kinds of a free record
#define EFFECT_BLOOD_UNIT_MODEL_EFFECT EFFECT_DOKU_HIT
struct EffectBloodRecord {
    Unit *unit; // null for a list that draws from LOADED_MODEL
    ParticleList *list;
    // the list effect_blood_emit_between emits onto. nothing sets it
    ParticleList *between_list;
    unsigned short kind;
    // the kind effect_blood_emit_between gives its particles
    unsigned short between_kind;
};

// in every record below, unit is null while the record is free

// EFFECT_UNIT_IN_WATER's
#define EFFECT_UNIT_IN_WATER_POINTS 10
#define EFFECT_UNIT_IN_WATER_ENDING_UNSET (-256)
struct EffectUnitInWaterRecord {
    Unit *unit;
    ParticleList *list;
    short unk_8; // set to 0. nothing reads it
    // remaining steps of the Kage glow fade, or
    // EFFECT_UNIT_IN_WATER_ENDING_UNSET before the fade starts
    short ending_steps;
    // by water point, the steps before the point throws a ring again
    short waits[EFFECT_UNIT_IN_WATER_POINTS];
    // by water point, the kind of volume the point was last in
    unsigned char volume_kinds[EFFECT_UNIT_IN_WATER_POINTS];
    char pad_2a[2];
};

// EFFECT_GUNSHOT's
struct EffectGunshotRecord {
    Unit *unit;
    ParticleList *list; // its shell casings
    ParticleList *blast_sparks; // its EFFECT_BLAST_SPARKS
};

// EFFECT_FIRE_NINPO's and EFFECT_WARP's
struct EffectFireNinpoRecord {
    Unit *unit;
    ParticleList *list;
};

// EFFECT_HELI's and EFFECT_ARMY's, which share their records. the list's
// particles point back at the record
struct EffectRocketRecord {
    Unit *unit;
    ParticleList *list;
    short mesh;
    short grown_mesh; // mesh after the particle grows
};

// EFFECT_WRECK_SPARKS's: the sparks a unit throws from a point of one of its
// parts, and the trails beside them
struct EffectWreckSparksRecord {
    Unit *unit;
    ParticleList *list;
    int part;
    int pad_c;
    Vector offset; // the point, in the part's space
    int slots; // the particle slots of sparks, one spark emitted from each
    float speed; // of a spark
    float scale; // of a spark
    int trails; // how many effect_wreck_sparks_start throws
    float trail_speed;
    float trail_scale;
    int trail_distance; // a trail starts this many steps' travel away
    short centre_mesh; // drawn at the effect's position
    short point_mesh; // drawn at each of the effect's points
    float point_scale;
    float point_lift; // how far toward the camera point_mesh is drawn
    int unk_48; // set to -1. nothing reads it
    char below_shown; // whether point_mesh is also drawn below the position
    char pad_4d[3];
};

// the records in each pool, but for those sized below
#define EFFECT_RECORDS 32
#define EFFECT_FIRE_NINPO_RECORDS 5 // also in EFFECT_WARP's pool
#define EFFECT_GUNSHOT_RECORDS 10

extern EffectBloodRecord effect_blood_records[EFFECT_RECORDS];
extern EffectUnitInWaterRecord effect_unit_in_water_records[EFFECT_RECORDS];
extern EffectGunshotRecord effect_gunshot_records[EFFECT_GUNSHOT_RECORDS];
// the unit of each, or null while it is free
extern Unit *effect_skinned_pass_records[EFFECT_RECORDS];
extern EffectFireNinpoRecord
    effect_fire_ninpo_records[EFFECT_FIRE_NINPO_RECORDS];
extern EffectFireNinpoRecord effect_warp_records[EFFECT_FIRE_NINPO_RECORDS];
extern EffectRocketRecord effect_rocket_records[EFFECT_RECORDS];
extern EffectWreckSparksRecord effect_wreck_sparks_records[EFFECT_RECORDS];

// free every record of every pool. call it before any unit holds one, since it
// leaves the units' bytes as they are
void effect_records_release_all(void);
// free each record that bytes, a unit's row of unit_effect_records, names
void unit_effect_records_release_all(unsigned char *bytes);
// return the pool of kind, or null for none
EffectRecordPool *effect_record_pool_find(int kind);
// return the record for kind, or null. a record can have a null list.
// EFFECT_BLOOD_DEBRIS units have no blood record, but a stale index can return
// a free record or one owned by another unit
void *unit_effect_record(Unit *unit, int kind);
// give unit each record that its family and kind have. unit must hold none
void unit_effect_records_attach(Unit *unit);
void unit_effect_records_release(Unit *unit);
// put unit in the first free one of EFFECT_SKINNED_PASS's records, and return
// the record's index, or -1 when none is free
char effect_skinned_pass_record_attach(Unit **records, Unit *unit);

// a source sheds first-stage particles. each produces one second-stage
// particle, which produces one final particle. the slot key supplies the mesh
// at each stage
#define PARTICLE_SLOT_SOURCE 0
#define PARTICLE_SLOT_FIRST 1
#define PARTICLE_SLOT_SECOND 2
#define PARTICLE_SLOT_LAST 3
#define PARTICLE_SLOT_FLICKER 4 // a particle that only flickers and fades

struct ParticleSlotKey {
    Model *model; // what the list draws from
    int unit; // the index of the unit the slot is for
    short source_mesh;
    short first_mesh; // also a flicker's
    short second_mesh; // also used by particle_slot_emit for the first stage
    short last_mesh;
};

#define PARTICLE_SLOTS 12
struct ParticleSlot {
    ParticleSlotKey key;
    ParticleList *list; // null while the slot is free
};

// a slot's particles spin about z at a random rate, as far as half of this
// either way, in radians a step
#define PARTICLE_SLOT_SPIN_SPAN 0.23561947F

// return the n-th slot, from 0, that is for the unit at index unit and has a
// list that draws as draw, a ParticleDraw. it returns null for none
ParticleSlot *particle_slot_find(int unit, short draw, int n);
// take a free slot for key, with a new list that draws as draw. it returns null
// where no slot or no list is free
ParticleSlot *particle_slot_add(const ParticleSlotKey *key, int draw);
// the step of a slot's list
void particle_slot_step(ParticleList *list, Particle *particle);
// set the sort depth of every slot that is for the unit at index unit
void unit_particle_slots_set_sort(int unit, float depth);

// emit a particle onto slot's list. phase is PARTICLE_SLOT_SOURCE,
// PARTICLE_SLOT_FIRST or PARTICLE_SLOT_SECOND. the particle's size is scale, or
// 3 to 4 times scale for a source. it emits none while the list is full
void particle_slot_emit(ParticleSlot *slot, const float *position,
                        const float *velocity, int phase, float scale);

#endif

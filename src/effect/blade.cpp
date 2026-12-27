// surface impacts from blades, hammers and CHAR_DINO. this file also defines
// the effects array

#include "character/keyed_record.h"
#include "character/move.h"
#include "character/query.h"
#include "character/state.h"
#include "character/strike.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "effect/blade.h"
#include "effect/effect.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "input/rumble.h"
#include "item/table.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "sound/play.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/place.h"
#include "unit/unit.h"
#include "effect/blade/values.inc"

// a blade must exceed this squared displacement to trigger a sweep. some kinds
// use a different threshold
#define SWEEP_LEAST_MOVED 0.045F
#define SWEEP_RUMBLE_PRIORITY 8
#define SWEEP_SOUND 0x31 // most kinds'
#define ZP_POWER_SWEEP_SOUND 0xa9 // any kind's, on a SOBJ_ZP_POWER

// the kinds of mesh that a sweep throws sparks from
#define MESH_KIND_THROWS_SPARKS(kind)                                          \
    ((kind) == 0 || (kind) == 0xa || (kind) == 3 || (kind) == 9 ||             \
     (kind) == 0xe || (kind) == 7)
// the kinds that a sweep sounds on
#define MESH_KIND_SOUNDS(kind) (MESH_KIND_THROWS_SPARKS(kind) || (kind) == 1)
// the categories of item that sound on a SOBJ_ZP_POWER
#define ITEM_CATEGORY_SOUNDS_ON_ZP_POWER(category)                             \
    ((category) == ITEM_CATEGORY_DOWNWARD_02 ||                                \
     (category) == ITEM_CATEGORY_LIGHT_ZONE_HIT ||                             \
     (category) == ITEM_CATEGORY_DOWNWARD_15)

// the sweeps left before one sounds and rumbles again. blades and hammers share
// it. a striking blade's trail makes a sweep at each of its points, so this
// counts points and not steps
int blade_sweep_wait = BLADE_SWEEP_WAIT_INITIAL;
// cooldown in sweeps after a blade hits a surface
int blade_sweep_wait_length = BLADE_SWEEP_WAIT_LENGTH_INITIAL;
// cooldown for nunchaku and flails
int blade_sweep_wait_length_nchak = BLADE_SWEEP_WAIT_LENGTH_NCHAK_INITIAL;

// an ITEM_SMOKEBOM's sparks: their speed scale, life in steps and fall
float smokebom_hit_speed_scale = SMOKEBOM_HIT_SPEED_SCALE_INITIAL;
short smokebom_hit_life = SMOKEBOM_HIT_LIFE_INITIAL;
float smokebom_hit_fall = SMOKEBOM_HIT_FALL_INITIAL;

// the line probed for a floor under an ITEM_ONO or ITEM_G_FL, in the space of
// its part 0, or in its own while its motion_state is UNIT_MOTION_ENDED
Vector ono_probe_from = {
#include "effect/blade/ono_probe_from.inc"
};
Vector ono_probe_to = {
#include "effect/blade/ono_probe_to.inc"
};

// start of the floor probe in CHAR_DINO part 5 coordinates
Vector dino_probe_from = {
#include "effect/blade/dino_probe_from.inc"
};

// the line through a hammer's head, in the space of its part 0, or in its own
// while its motion_state is UNIT_MOTION_ENDED
Vector hammer_sweep_from = {
#include "effect/blade/hammer_sweep_from.inc"
};
Vector hammer_sweep_to = {
#include "effect/blade/hammer_sweep_to.inc"
};

// world position of hammer_sweep_from on the most recent sweep. all hammers
// share this value
Vector hammer_sweep_last;

Effect effects[EFFECTS];

#define NCHAK_SWEEP_SOUND 0x6f
#define SABER_SWEEP_SOUND 0x9a
#define ROD2_SWEEP_SOUND BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_ROD, 0x19)
#define ROD_SWEEP_SOUND BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_ROD, 0x15)
#define ROD_MESH_KIND_1_SOUND 0x6a

void blade_sweep_stage(Unit *unit, const float *to, const float *from,
                       const Vector *direction)
{
    unsigned short kind = unit->kind;
    float least;
    int sound;
    int wait;
    switch (kind) {
    case ITEM_NCHAK:
    case ITEM_MCHAK:
    case ITEM_FLAIL:
    case ITEM_E_NCHAK:
    case ITEM_E_FLAIL:
    case ITEM_E_FLAIL2:
        least = 0.0F;
        sound =
            kind == ITEM_FLAIL || kind == ITEM_E_FLAIL || kind == ITEM_E_FLAIL2
                ? SWEEP_SOUND
                : NCHAK_SWEEP_SOUND;
        wait = blade_sweep_wait_length_nchak;
        break;
    case ITEM_HAMMER:
    case ITEM_ZANBA:
    case ITEM_KOKU:
    case ITEM_BOKUX:
    case ITEM_E_HAMMER:
    case ITEM_E_ZANBA:
    case ITEM_E_KOKU:
    case ITEM_E_BOKUX:
    case ITEM_E_HAMMER2:
    case ITEM_E_ZANBA2:
    case ITEM_E_ZANBA3:
        least = 0.0001F;
        sound = kind == ITEM_BOKUX || kind == ITEM_E_BOKUX ? NCHAK_SWEEP_SOUND
                                                           : SWEEP_SOUND;
        wait = blade_sweep_wait_length;
        break;
    default:
        least = SWEEP_LEAST_MOVED;
        switch (kind) {
        case ITEM_BOKU:
        case ITEM_E_BOKU:
            sound = NCHAK_SWEEP_SOUND;
            break;
        case ITEM_SABER:
        case ITEM_SSABE:
        case ITEM_E_SABER:
        case ITEM_E_SSABE:
            sound = SABER_SWEEP_SOUND;
            break;
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3:
            least = 0.0002F;
            sound = ROD2_SWEEP_SOUND;
            break;
        case ITEM_ROD:
        case ITEM_E_ROD:
            least = 0.0002F;
            sound = ROD_SWEEP_SOUND;
            break;
        default:
            sound = SWEEP_SOUND;
            break;
        }
        wait = blade_sweep_wait_length;
        break;
    }
    // blade travel during the previous step. rods measure tip travel on even
    // frames only
    Vector moved;
    if (kind == ITEM_ROD || kind == ITEM_ROD2 || kind == ITEM_ROD3 ||
        kind == ITEM_E_ROD || kind == ITEM_E_ROD2 || kind == ITEM_E_ROD3) {
        if (!(system_state.frame_count & 1)) {
            Vector tip = {0.0F, 1.5F, 0.0F};
            Vector ends[2];
            const Matrix *before = &unit->matrices[1];
            matrix_transform_point(before, &ends[0].x, &tip.x);
            vector_add(&ends[0], &ends[0], &unit->positions[1]);
            const Matrix *before_last = &unit->matrices[2];
            float *end = &ends[1].x;
            matrix_transform_point(before_last, end, &tip.x);
            vector_add(&ends[1], &unit->positions[2], &ends[1]);
            vector_subtract(&moved, &ends[0], &ends[1]);
        } else {
            vector_copy3(&moved, &vector_zero);
        }
    } else {
        vector_subtract(&moved, &unit->positions[1], &unit->positions[2]);
    }
    float moved_squared = vector_length_squared(&moved);
    if (blade_sweep_wait > 0) {
        blade_sweep_wait--;
    }
    if (!(moved_squared > least)) {
        return;
    }
    Vector point;
    Vector normal;
    float distance;
    unsigned short surface;
    unsigned char met =
        probe_segment(0, from, to, &point, &normal, &distance, &surface);
    if (!met) {
        return;
    }
    unsigned short mesh_kind = SURFACE_MESH_KIND_OF(surface);
    if (mesh_kind == MESH_KIND_NOT_GROUND ||
        mesh_kind == MESH_KIND_SIGHT_ONLY ||
        mesh_kind == MESH_KIND_SIGHT_AND_FOES) {
        return;
    }
    if (blade_sweep_wait <= 0) {
        int met_index = PROBE_OBJECT_INDEX(met);
        // @bug memory: for a piece of the stage, met is PROBE_STAGE and the
        // unit read is units[254], far past the table
        Unit *met_unit = &units[met_index];
#ifdef NGB_ARM64
        // other data lies there than on the xbox, where it's no such object
        if (met != PROBE_STAGE && met_unit->family == UNIT_OBJECT &&
            met_unit->kind == SOBJ_ZP_POWER) {
#else
        if (met_unit->family == UNIT_OBJECT &&
            met_unit->kind == SOBJ_ZP_POWER) {
#endif
            int index = unit - units;
            // @bug mismatched-call: passing a unit index as an item ID lets
            // another item's category decide whether the sound plays
            char category = item_category(index);
            if (ITEM_CATEGORY_SOUNDS_ON_ZP_POWER(category)) {
                effect_sound(EFFECT_BLADE_SPARKS, ZP_POWER_SWEEP_SOUND,
                             &unit->positions[0], index, surface);
            }
            if (direction_tilt_band(&normal.x) == TILT_BAND_LEVEL &&
                character_at(0)) {
                player_move_rumble(PLAYER_RUMBLE_CLASH, SWEEP_RUMBLE_PRIORITY);
            }
        } else if (MESH_KIND_SOUNDS(mesh_kind)) {
            unsigned short kind_again = unit->kind;
            switch (kind_again) {
            case ITEM_ROD:
            case ITEM_ROD2:
            case ITEM_ROD3:
                if (mesh_kind == 1) {
                    sound = ROD_MESH_KIND_1_SOUND;
                }
                break;
            case ITEM_E_ROD:
            case ITEM_E_ROD2:
            case ITEM_E_ROD3:
                if (mesh_kind == 1) {
                    sound = ROD_MESH_KIND_1_SOUND;
                }
                break;
            }
            int index = unit - units;
            effect_sound(EFFECT_BLADE_SPARKS, sound, &unit->positions[0], index,
                         surface);
            if (direction_tilt_band(&normal.x) == TILT_BAND_LEVEL &&
                character_at(0)) {
                player_move_rumble(PLAYER_RUMBLE_CLASH, SWEEP_RUMBLE_PRIORITY);
            }
        }
        blade_sweep_wait = wait;
    }
    if (MESH_KIND_THROWS_SPARKS(mesh_kind)) {
        // @bug logic: the light never starts. a wait that had run out was set
        // again above, to a length above 0
        if (blade_sweep_wait <= 0) {
            Vector off;
            vector_scale(&off, &normal, 0.4F);
            Vector at;
            vector_add(&at, &point, &off);
            EffectLightStart start;
            // @hack spelling: the stores to start ignore the member order of
            // EffectLightStart. following that order sets the same members
            start.preset = EFFECT_LIGHT_PRESET_YELLOW;
            start.group = 1;
            start.priority = 0;
            start.unk_0 = 0;
            start.steps = 9;
            effect_start_at(EFFECT_POINT_LIGHT, &at.x, &start, 0, 0);
        }
        blade_sparks_emit(direction, &point.x, &normal, unit);
    }
}

void blade_sparks_emit(const Vector *direction, const float *point,
                       const Vector *normal, Unit *unit)
{
    Particle params;
    Vector velocity;
    Vector spread;
    particle_reset(&params);
    vector_normalize(&velocity, direction);
    float cosine = vector_dot_inline(&velocity, normal);
    int back;
    if (cosine < 0.17F && cosine > -0.17F) {
        vector_scale(&velocity, normal, 0.1F);
        back = 0;
    } else if (cosine < -0.9F || cosine > 0.9F) {
        vector_scale(&velocity, normal, 0.1F);
        back = 0;
    } else if (cosine < 0.0F) {
        vector_scale(&velocity, direction, -0.3F);
        back = 1;
    } else {
        vector_scale(&velocity, direction, 0.4F);
        back = 0;
    }
    floats3_copy(&params.position.x, point);
    vector_copy3(&params.velocity, &velocity);
    params.kind = EFFECT_BLADE_SPARKS;
    if (!back) {
        vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    } else {
        vector_scale(&spread, &params.velocity, 10.0F);
    }
    params.life = 20;
    params.color = color_pack(effect_colors[2]);
    params.fall = 1.2F;
    params.trail_count = 2;
    params.bounce = 0.0F;
    params.model = burst_strips->model;
    params.meshes = burst_strips->meshes;
    if (unit->family == UNIT_ITEM && unit->kind == ITEM_SMOKEBOM) {
        vector_scale(&params.velocity, &params.velocity,
                     smokebom_hit_speed_scale);
        params.life = smokebom_hit_life;
        params.fall = smokebom_hit_fall;
    }
    for (int i = 0; i < params.trail_count; i++) {
        vector_copy3(&params.trail[i], &params.position);
    }
    for (int i = 0; i < 6; i++) {
        particle_emit(burst_strips, &params, &spread.x);
    }
    unsigned short kind = unit->kind;
    if (kind == ITEM_KATANA || kind == ITEM_SKATA || kind == ITEM_SABER ||
        kind == ITEM_SSABE || kind == ITEM_E_KATA || kind == ITEM_E_SKATA ||
        kind == ITEM_E_SABER || kind == ITEM_E_SSABE) {
        fade_particles->model = (Model *)loaded_files[LOADED_MODEL].data;
        // @hack redundant: kind, and bounce below, set again as they stand
        params.kind = EFFECT_BLADE_SPARKS;
        params.life = fade_particles->meshes->life;
        params.fall = 0.8F;
        params.color = 0xffffffff;
        params.bounce = 0.0F;
        float size = random_fraction() * 0.6F;
        size += 0.6F;
        vector_set(&params.size, size, size, size, 0.0F);
        params.mesh = fade_particles->meshes->first;
        params.model = fade_particles->model;
        params.meshes = fade_particles->meshes;
        vector_scale(&spread, &params.velocity, 10.0F);
        particle_emit(fade_particles, &params, &spread.x);
    }
}

void effect_ground_impact_under_guuru_item(Unit *unit)
{
    if (!unit || unit->family != UNIT_ITEM) {
        return;
    }
    if (unit->kind != ITEM_ONO && unit->kind != ITEM_G_FL) {
        return;
    }
    if (unit->carrier == UNIT_NONE) {
        return;
    }
    Unit *carrier = &units[unit->carrier];
    if (carrier->family != UNIT_CHARACTER || carrier->kind != CHAR_GUURU) {
        return;
    }
    Effect *effect = effects;
    int i = 0;
    while (i < EFFECTS) {
        if (effect->kind == EFFECT_GROUND_IMPACT && effect->unit == carrier) {
            return;
        }
        i++;
        effect++;
    }
    matrix_push(0);
    matrix_load_at(&unit->matrices[0], unit->position);
    if (unit->motion_state != UNIT_MOTION_ENDED) {
        matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + 0]);
    }
    Vector from;
    Vector to;
    Vector along;
    Vector point;
    Vector normal;
    float distance;
    unsigned short surface;
    matrix_current_transform_point(&from.x, &ono_probe_from.x);
    matrix_current_transform_point(&to.x, &ono_probe_to.x);
    vector_subtract(&along, &to, &from);
    if (probe_segment(0, &from.x, &to.x, &point, &normal, &distance,
                      &surface)) {
        vector_normalize(&normal, &normal);
        vector_normalize(&along, &along);
        if (ABS(vector_dot(&normal, &along)) > 0.7F && normal.y > 0.7F) {
            EffectGroundImpactStart place;
            Vector offset;
            vector_copy3(&place.position, &point);
            vector_copy3(&place.normal, &normal);
            vector_scale(&offset, &normal, 0.05F);
            vector_add(&place.position, &offset, &place.position);
            place.surface = surface;
            // @bug mismatched-call: the effect is started on the CHAR_GUURU,
            // where effect_ground_impact_start keeps it only on a CHAR_DINO or
            // an item. it is released at once, and none shows
            effect_start(EFFECT_GROUND_IMPACT, carrier, &place, 0);
        }
    }
    matrix_pop(1);
}

void effect_ground_impact_under_dino(Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->kind != CHAR_DINO) {
        return;
    }
    Effect *effect = effects;
    int i = 0;
    while (i < EFFECTS) {
        if (effect->kind == EFFECT_GROUND_IMPACT && effect->unit == unit) {
            return;
        }
        i++;
        effect++;
    }
    matrix_push(0);
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + 5]);
    Vector from;
    Vector to;
    Vector along;
    Vector point;
    Vector normal;
    Vector offset;
    float distance;
    unsigned short surface;
    matrix_current_transform_point(&from.x, &dino_probe_from.x);
    vector_copy3(&to, &from);
    to.y -= 0.5F;
    vector_subtract(&along, &to, &from);
    if (probe_segment(0, &from.x, &to.x, &point, &normal, &distance,
                      &surface)) {
        vector_normalize(&normal, &normal);
        vector_normalize(&along, &along);
        if (ABS(vector_dot(&normal, &along)) > 0.7F && normal.y > 0.7F) {
            // @bug uninitialized: place.variant still holds stack data. a stray
            // EFFECT_GROUND_IMPACT_RISE starts the rising variant
            EffectGroundImpactStart place;
#ifdef NGB_ARM64
            // the xbox value is unknown. choose the impact any other word gives
            place.variant = EFFECT_GROUND_IMPACT_THROW;
#endif
            vector_copy3(&place.position, &point);
            vector_copy3(&place.normal, &normal);
            vector_scale(&offset, &normal, 0.05F);
            vector_add(&place.position, &offset, &place.position);
            place.surface = surface;
            effect_start(EFFECT_GROUND_IMPACT, unit, &place, 0);
        }
    }
    matrix_pop(1);
}

// the first three hammer motions leave ground marks (EFFECT_GROUND_IMPACT)
// alongside EFFECT_IMPACT. HAMMER_MOTION_NO_MARK starts neither. other motions
// start EFFECT_IMPACT alone
#define HAMMER_MOTION_MARK 0x7a3 // one mark
#define HAMMER_MOTION_SCATTER_RING 0x7a5 // a ring of marks
#define HAMMER_MOTION_RISE_RING 0x7a7 // a ring of marks that rise
#define HAMMER_MOTION_NO_MARK 0x76e // nothing
#define HAMMER_RING_POINTS 5
#define HAMMER_SWEEP_WAIT 9

#define HAMMER_MARK_SOUND BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HAMMER, 0xe)
#define HAMMER_RISE_RING_SOUND                                                 \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HAMMER, 0xd)
#define HAMMER_SCATTER_RING_SOUND                                              \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HAMMER, 0xe)

void hammer_sweep_stage(Unit *unit)
{
    if (!unit || unit->family != UNIT_ITEM) {
        return;
    }
    if (unit->kind != ITEM_HAMMER && unit->kind != ITEM_E_HAMMER &&
        unit->kind != ITEM_E_HAMMER2) {
        return;
    }
    if (unit->carrier == UNIT_NONE) {
        return;
    }
    Unit *carrier = &units[unit->carrier];
    if (carrier->family != UNIT_CHARACTER) {
        return;
    }
    if (carrier->kind != CHAR_RYU && carrier->kind != CHAR_E_RYU) {
        return;
    }
    if (blade_sweep_wait > 0) {
        blade_sweep_wait--;
    }
    matrix_push(0);
    matrix_load_at(&unit->matrices[0], unit->position);
    if (unit->motion_state != UNIT_MOTION_ENDED) {
        matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + 0]);
    }
    Vector from;
    Vector to;
    matrix_current_transform_point(&from.x, &hammer_sweep_from.x);
    matrix_current_transform_point(&to.x, &hammer_sweep_to.x);
    Vector along;
    vector_subtract(&along, &to, &from);
    Vector moved;
    vector_subtract(&moved, &from, &hammer_sweep_last);
    vector_copy3(&hammer_sweep_last, &from);
    if (vector_length_squared(&moved) > SWEEP_LEAST_MOVED) {
        Vector point;
        Vector normal;
        float distance;
        unsigned short surface;
        unsigned char met = probe_segment(0, &from.x, &to.x, &point, &normal,
                                          &distance, &surface);
        if (met) {
            vector_normalize(&normal, &normal);
            vector_normalize(&along, &along);
            unsigned short mesh_kind = SURFACE_MESH_KIND_OF(surface);
            if (mesh_kind != MESH_KIND_NOT_GROUND &&
                mesh_kind != MESH_KIND_SIGHT_ONLY &&
                mesh_kind != MESH_KIND_SIGHT_AND_FOES) {
                if (blade_sweep_wait <= 0) {
                    // @bug memory: for a piece of the stage, met is PROBE_STAGE
                    // and the unit read is units[254], far past the table
                    Unit *met_unit = &units[PROBE_OBJECT_INDEX(met)];
#ifdef NGB_ARM64
                    // as in the test above
                    if (met != PROBE_STAGE && met_unit->family == UNIT_OBJECT &&
                        met_unit->kind == SOBJ_ZP_POWER) {
#else
                    if (met_unit->family == UNIT_OBJECT &&
                        met_unit->kind == SOBJ_ZP_POWER) {
#endif
                        int index = unit - units;
                        // @bug mismatched-call: passing a unit index as an item
                        // ID lets another item's category decide whether the
                        // sound plays
                        char category = item_category(index);
                        if (ITEM_CATEGORY_SOUNDS_ON_ZP_POWER(category)) {
                            effect_sound(EFFECT_BLADE_SPARKS,
                                         ZP_POWER_SWEEP_SOUND,
                                         &unit->positions[0], index, surface);
                        }
                        if (direction_tilt_band(&normal.x) == TILT_BAND_LEVEL &&
                            character_at(0)) {
                            player_move_rumble(PLAYER_RUMBLE_CLASH,
                                               SWEEP_RUMBLE_PRIORITY);
                        }
                    } else if (MESH_KIND_SOUNDS(mesh_kind)) {
                        effect_sound(EFFECT_BLADE_SPARKS, SWEEP_SOUND,
                                     &unit->positions[0], unit - units,
                                     surface);
                        if (direction_tilt_band(&normal.x) == TILT_BAND_LEVEL &&
                            character_at(0)) {
                            player_move_rumble(PLAYER_RUMBLE_CLASH,
                                               SWEEP_RUMBLE_PRIORITY);
                        }
                    }
                    blade_sweep_wait = HAMMER_SWEEP_WAIT;
                }
                // @hack spelling: offset sits in the outer scope, though the
                // block that uses it could declare it
                Vector offset;
                if (MESH_KIND_THROWS_SPARKS(mesh_kind)) {
                    Particle params;
                    particle_reset(&params);
                    // @bug logic: the light never starts. a wait that had run
                    // out was set again above
                    if (blade_sweep_wait <= 0) {
                        Vector off;
                        vector_scale(&off, &normal, 0.4F);
                        EffectLightStart start;
                        Vector at;
                        vector_add(&at, &off, &point);
                        // @hack spelling: the stores to start ignore the member
                        // order of EffectLightStart. following that order sets
                        // the same members
                        start.preset = EFFECT_LIGHT_PRESET_YELLOW;
                        start.group = 1;
                        start.priority = 0;
                        start.unk_0 = 0;
                        start.steps = 9;
                        effect_start_at(EFFECT_POINT_LIGHT, &at.x, &start, 0,
                                        0);
                    }
                    Vector back;
                    vector_scale(&back, &along, -0.3F);
                    params.position.x = point.x;
                    params.position.y = point.y;
                    params.position.z = point.z;
                    params.velocity.x = back.x;
                    params.velocity.y = back.y;
                    params.velocity.z = back.z;
                    params.kind = EFFECT_BLADE_SPARKS;
                    Vector spread;
                    // @hack redundant: a scale of spread that never runs
                    if (false) {
                        vector_scale(&spread, &normal, 1.0F);
                    }
                    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
                    params.life = 20;
                    params.color = color_pack(effect_colors[2]);
                    params.fall = 1.2F;
                    params.trail_count = 2;
                    params.bounce = 0.0F;
                    params.model = burst_strips->model;
                    params.meshes = burst_strips->meshes;
                    for (int i = 0; i < params.trail_count; i++) {
                        vector_copy3(&params.trail[i], &params.position);
                    }
                    for (int i = 0; i < 10; i++) {
                        particle_emit(burst_strips, &params, &spread.x);
                    }
                }
                if (ABS(vector_dot(&normal, &along)) > 0.7F &&
                    normal.y > 0.7F) {
                    Vector at;
                    EffectGroundImpactStart place;
                    EffectImpactStart start;
                    place.surface = surface;
                    switch (carrier->motion) {
                    case HAMMER_MOTION_MARK: {
                        // @hack spelling: the variant store sits between
                        // position and normal. the three could follow the
                        // member order of EffectGroundImpactStart
                        vector_copy3(&place.position, &point);
                        place.variant = EFFECT_GROUND_IMPACT_THROW;
                        vector_copy3(&place.normal, &normal);
                        vector_scale(&offset, &normal, 0.05F);
                        vector_add(&place.position, &offset, &place.position);
                        effect_start(EFFECT_GROUND_IMPACT, unit, &place, 0);
                        vector_copy3(&start.position, &point);
                        // @hack redundant: here and below, vector_normalize
                        // rescales the already unit normal as it copies it. a
                        // copy is enough
                        vector_normalize(&start.direction, &normal);
                        start.variant = EFFECT_IMPACT_FAINT_RISE;
                        effect_start(EFFECT_IMPACT, unit, &start, 0);
                        effect_sound(EFFECT_GROUND_IMPACT, HAMMER_MARK_SOUND,
                                     &unit->positions[0], unit - units, 0);
                        break;
                    }
                    case HAMMER_MOTION_SCATTER_RING:
                    case HAMMER_MOTION_RISE_RING: {
                        if (carrier->motion == HAMMER_MOTION_RISE_RING) {
                            place.variant = EFFECT_GROUND_IMPACT_RISE;
                            effect_sound(EFFECT_ZANBA, HAMMER_RISE_RING_SOUND,
                                         &unit->positions[0], unit - units, 0);
                        } else {
                            place.variant = EFFECT_GROUND_IMPACT_THROW_LESS;
                            effect_sound(EFFECT_ZANBA,
                                         HAMMER_SCATTER_RING_SOUND,
                                         &unit->positions[0], unit - units, 0);
                        }
                        // the ring is tilted to the ground the player last
                        // rested on, whichever character carries the
                        // hammer
                        Vector rest;
                        unit_ground_normals_get(0, &rest.x, 0);
                        Vector centre;
                        unit_offset_point(&centre.x, carrier);
                        Vector radius = {0.0F, 0.0F, 1.5F, 0.0F};
                        // @bug logic: the unsigned angle turns the ring the
                        // wrong way when the carrier faces toward -x
                        float angle_from_z = vector_angle_radians(
                            &axis_z,
                            (Vector *)&carrier->matrices[0].m[MATRIX_ROW_Z]);
                        Vector side;
                        vector_cross(&side, &axis_y, &rest);
                        vector_normalize(&side, &side);
                        matrix_load_base();
                        matrix_move(&centre.x);
                        matrix_rotate_axis_radians(
                            &side.x, vector_angle_radians(&axis_y, &rest));
                        matrix_rotate_y_radians(angle_from_z);
                        __declspec(align(16)) Matrix ring;
                        matrix_current_get(&ring);
                        for (int i = 0; i < HAMMER_RING_POINTS; i++) {
                            matrix_load(&ring);
                            matrix_rotate_y_radians(
                                i * (TURN_RADIANS / HAMMER_RING_POINTS));
                            matrix_current_transform_point(&at.x, &radius.x);
                            vector_copy3(&place.position, &at);
                            vector_copy3(&place.normal, &normal);
                            vector_scale(&offset, &normal, 0.05F);
                            vector_add(&place.position, &offset,
                                       &place.position);
                            effect_start(EFFECT_GROUND_IMPACT, unit, &place, 0);
                            vector_copy3(&start.position, &at);
                            vector_normalize(&start.direction, &normal);
                            start.variant = EFFECT_IMPACT_FAINT_RISE;
                            effect_start(EFFECT_IMPACT, unit, &start, 0);
                        }
                        break;
                    }
                    case HAMMER_MOTION_NO_MARK:
                        break;
                    default:
                        vector_copy3(&start.position, &point);
                        vector_normalize(&start.direction, &normal);
                        start.variant = EFFECT_IMPACT_FAINT_RISE;
                        effect_start(EFFECT_IMPACT, unit, &start, 0);
                        break;
                    }
                }
            }
        }
    }
    matrix_pop(1);
}

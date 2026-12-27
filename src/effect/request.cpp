// effect_request: what each number starts, ends, emits or changes

#include <stdlib.h>
#include "effect/kinds.h"
#include "actor/actor.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "character/blow.h"
#include "character/info.h"
#include "character/query.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "effect/arc.h"
#include "effect/effect.h"
#include "effect/hit.h"
#include "effect/pending.h"
#include "effect/puff.h"
#include "effect/record.h"
#include "effect/request.h"
#include "effect/run.h"
#include "effect/skinned.h"
#include "effect/slot.h"
#include "effect/splash.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "game/play.h"
#include "item/drop.h"
#include "item/unit.h"
#include "map/map.h"
#include "map/volume.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/graphics.h"
#include "render/pass_states.h"
#include "screen/overlay.h"
#include "screen/ripple.h"
#include "sound/play.h"
#include "stage/ids.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// on is a command for these requests. outward puffs select a part.
// the overlay and both charge effects can follow the current motion
#define EFFECT_REQUEST_STOP 0
#define EFFECT_REQUEST_START 1
#define EFFECT_REQUEST_PUFFS_PART_23 2
#define EFFECT_REQUEST_PUFFS_PART_20 3
#define EFFECT_REQUEST_HOLD_MOTION 4

// the camera's shake as an ITEM_WH_LASER hits
#define WH_LASER_SHAKE 25

// an age past the 75 steps in which an untimed overlay fades in and grows
#define EFFECT_WEAPON_OVERLAY_SETTLED_AGE 0xff

// how far along its unit's z axis an EFFECT_POINT_LIGHT stands
#define EFFECT_POINT_LIGHT_AHEAD 0.3F

// maximum depth of the ground burst probe
#define EFFECT_IMPACT_PROBE_DEPTH 10.0F

#define EFFECT_SOHEI_MAGIC_BURST_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_SOHEI, 4)
// shock arc sounds by striking item
#define SHOCK_ARCS_HAND_OR_BEAM_SOUND                                          \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_UNAGI, 0x11) |               \
     SOUND_CUT_BY_HIT)
#define SHOCK_ARCS_TNDER_SOUND                                                 \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_MARUB, 0x20) |               \
     SOUND_CUT_BY_HIT)
// played as the arcs start, and again as they end
#define UNAGI_ARCS_SOUND                                                       \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_UNAGI, 0x10) |               \
     SOUND_CUT_BY_HIT)
#define EFFECT_KAGE_PUFFS_START_SOUND                                          \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_KAGE, 0xe)
#define EFFECT_KAGE_PUFFS_END_SOUND                                            \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_KAGE, 0xf)
// the sphere above the unit that must be in view for either to play
#define EFFECT_KAGE_PUFFS_SEEN_RADIUS 0.5F
#define EFFECT_KAGE_PUFFS_SEEN_RISE 1.0F

// return the first effect of kind whose unit is unit, or null for none
static inline Effect *unit_effect_find(unsigned char kind, Unit *unit)
{
    Effect *entry = effects;
    // @hack redundant: kind < EFFECT_NO_KIND, true for every caller's kind
    if (unit && kind < EFFECT_NO_KIND) {
        for (int i = 0; i < EFFECTS; i++, entry++) {
            if (entry->kind == kind && entry->unit == unit) {
                return entry;
            }
        }
    }
    return 0;
}

// on == 1 starts one effect. for state == repeated, start eight copies followed
// by one in state closing. any other on value ends matching effects on the
// unit. always return 1
static __forceinline unsigned char
effect_request_by_state(unsigned char kind, Unit *unit, void *data,
                        unsigned char on, unsigned short state,
                        unsigned short repeated, unsigned short closing)
{
    if (on == 1) {
        if (state != repeated) {
            effect_start(kind, unit, data, 1);
            return 1;
        }
        for (int i = 0; i < 8; i++) {
            effect_start(kind, unit, data, 1);
        }
        state = closing;
        effect_start(kind, unit, &state, 1);
        return 1;
    }
    effects_end_on_unit_state(kind, unit, state);
    return 1;
}

int hit_flash_armed = 0;

unsigned char effect_request(unsigned char id, Unit *unit, void *data,
                             unsigned char on)
{
    if (world_paused) {
        return 0;
    }
    if (effects_held) {
        return 0;
    }
    if (unit && unit->sounds_and_effects_off == 1) {
        return 0;
    }
    switch (id) {
    case EFFECT_SARW_BUBBLE:
        effect_emit(EFFECT_SARW_BUBBLE, unit, 1);
        return 1;
    case EFFECT_STRIP_BURST:
        effect_emit(EFFECT_STRIP_BURST, unit, 0);
        return 1;
    case EFFECT_FORWARD_PAIR:
        effect_emit(EFFECT_FORWARD_PAIR, unit, 0);
        return 1;
    case EFFECT_LASTING_BLOOD: {
        if (on) {
            effect_emit(EFFECT_LASTING_BLOOD, unit, 1);
            return 1;
        }
        // its particles go onto EFFECT_BLOOD's list, through its emitter
        EffectBloodRecord *record =
            (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
        if (!record || !record->list) {
            return 0;
        }
        particle_list_remove_effect_unit(record->list, unit);
        return 1;
    }
    case EFFECT_GROUND_BURST:
        effect_start(EFFECT_GROUND_BURST, unit, data, 0);
        return 1;
    case EFFECT_SOHEI_MESH:
        effect_start(EFFECT_SOHEI_MESH, unit, 0, 1);
        return 1;
    case EFFECT_SOHEI_TRAIL:
        if (on) {
            effect_slot_start(EFFECT_SOHEI_TRAIL, -1, 1, unit, 0);
            unit_trail_set(EFFECT_SOHEI_TRAIL, unit, TRAIL_SET_HOLD, 0);
            return 1;
        }
        effect_slot_release(EFFECT_SOHEI_TRAIL, unit);
        unit_trail_set(EFFECT_SOHEI_TRAIL, unit, TRAIL_SET_LET_GO, 0);
        return 1;
    case EFFECT_SOHEI_MAGIC: {
        unsigned short start[2];
        start[0] = *(unsigned short *)data;
        start[1] = on;
        switch (start[0]) {
        case EFFECT_SOHEI_MAGIC_FLARE_SKINNED:
        case EFFECT_SOHEI_MAGIC_FLARE:
            if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_SOHEI) {
                return 0;
            }
            effect_start(EFFECT_SOHEI_MAGIC, unit, start, 1);
            return 1;
        case EFFECT_SOHEI_MAGIC_SHOWN:
            // @bug logic: the && test lets through every item and any other
            // unit whose kind has the same number as ITEM_SO_MAGIC. using ||
            // would let through only items of kind ITEM_SO_MAGIC.
            // effect_sohei_magic_start then plays the sound even when it goes
            // on to release the effect
            if (unit->family != UNIT_ITEM && unit->kind != ITEM_SO_MAGIC) {
                return 0;
            }
            effect_start(EFFECT_SOHEI_MAGIC, unit, start, 1);
            return 1;
        case EFFECT_SOHEI_MAGIC_FADING:
        case EFFECT_SOHEI_MAGIC_BURST: {
            Effect *entry = effects;
            if (!unit || unit->family != UNIT_ITEM ||
                unit->kind != ITEM_SO_MAGIC) {
                return 0;
            }
            for (int i = 0; i < EFFECTS; i++, entry++) {
                if (entry->kind == EFFECT_SOHEI_MAGIC && entry->other == unit) {
                    entry->variant = start[0];
                    entry->sohei_magic_item.change_age = entry->age;
                    if (start[0] == EFFECT_SOHEI_MAGIC_BURST) {
                        effect_sound(EFFECT_SOHEI_MAGIC,
                                     EFFECT_SOHEI_MAGIC_BURST_SOUND,
                                     &unit->positions[0], unit - units, 0);
                        Vector *mark = entry->sohei_magic_item.marks;
                        for (int j = 0; j < EFFECT_SOHEI_MAGIC_MARKS;
                             j++, mark++) {
                            mark->x = (random_fraction() - 0.5F) * 0.6F;
                            mark->y = (random_fraction() - 0.5F) * 0.6F;
                            mark->z = random_fraction() * HALF_TURN_RADIANS;
                            mark->w = random_fraction() * HALF_TURN_RADIANS;
                        }
                        Particle particle;
                        particle_reset(&particle);
                        particle.position.x = entry->position.x;
                        particle.position.y = entry->position.y;
                        particle.position.z = entry->position.z;
                        particle.unit = entry->unit;
                        particle.nodes[0] =
                            model_node_subtractive_queue(entry->model, 0x26);
                        particle.kind = EFFECT_SOHEI_MAGIC;
                        effect_sohei_magic_emit(&particle);
                        return 1;
                    }
                    break;
                }
            }
            return 1;
        }
        }
        break;
    }
    case EFFECT_SOHEI_SCATTER:
        effect_slot_start(EFFECT_SOHEI_SCATTER, -1, 1, unit, 0);
        return 1;
    case EFFECT_BLADE_GLINT:
        effect_start(EFFECT_BLADE_GLINT, unit, data, 1);
        return 1;
    case EFFECT_WALL_BLOOD:
        effect_start(EFFECT_WALL_BLOOD, unit, data, 1);
        return 1;
    case EFFECT_SHOCK_ARCS: {
        short strength = 4;
        Unit *striker = &units[unit->contacts[0].strikes[0].striker];
        arc_source_set(EFFECT_SHOCK_ARCS, unit, on, &strength, *(int *)data);
        if (striker->family != UNIT_ITEM) {
            break;
        }
        switch (striker->kind) {
        case ITEM_HAND:
        case ITEM_BEAM_02:
            effect_sound(EFFECT_SHOCK_ARCS, SHOCK_ARCS_HAND_OR_BEAM_SOUND,
                         &unit->positions[0], unit - units, 0);
            return 1;
        case ITEM_MA_TNDER:
            effect_sound(EFFECT_SHOCK_ARCS, SHOCK_ARCS_TNDER_SOUND,
                         &unit->positions[0], unit - units, 0);
            return 1;
        }
        break;
    }
    case EFFECT_ITEM_ARCS: {
        short strength = 6;
        arc_source_set(EFFECT_ITEM_ARCS, unit, on, &strength, -1);
        return 1;
    }
    case EFFECT_LIT_ARCS:
        arc_source_set(EFFECT_LIT_ARCS, unit, on, (short *)data, -1);
        return 1;
    case EFFECT_UNAGI_ARCS: {
        short strength = 8;
        arc_source_set(EFFECT_UNAGI_ARCS, unit, on, &strength, -1);
        effect_sound(EFFECT_UNAGI_ARCS, UNAGI_ARCS_SOUND, &unit->positions[0],
                     unit - units, 0);
        return 1;
    }
    case EFFECT_STRETCH_FADE: {
        int count = rand() % 2 + 1;
        for (int i = 0; i < count; i++) {
            effect_start(EFFECT_STRETCH_FADE, unit, data, 1);
        }
        break;
    }
    case EFFECT_WHITE_FLICKER:
        effect_slot_start(EFFECT_WHITE_FLICKER, 100, 1, 0, 0);
        return 1;
    case EFFECT_ARMED_FLASH:
        effect_start(EFFECT_ARMED_FLASH, unit, data, 0);
        return 1;
    case EFFECT_FOG_FLASH:
        if (on) {
            effect_start_at(EFFECT_FOG_FLASH, 0, data, unit, 0);
            return 1;
        }
        // @bug logic: the flash started without a unit, so this lookup misses
        // it. even a match would be discarded without ending the effect
        unit_effect_find(EFFECT_FOG_FLASH, unit);
        break;
    case EFFECT_POINT_LIGHT: {
        if (on) {
            // only these presets keep the unit, to find the light and end it
            unsigned short preset = *(unsigned short *)data;
            switch (preset) {
            case EFFECT_LIGHT_PRESET_BLUE:
            case EFFECT_LIGHT_PRESET_ORANGE: {
                EffectLightStart start;
                Vector offset;
                Vector point;
                start.priority = 0;
                start.unk_0 = 0;
                start.preset = preset;
                start.group = 1;
                start.steps = -1;
                vector_set_length(
                    &offset, (const Vector *)&unit->matrices[0].m[MATRIX_ROW_Z],
                    EFFECT_POINT_LIGHT_AHEAD);
                point.x = unit->position[0] + offset.x;
                point.y = unit->position[1] + offset.y;
                point.z = unit->position[2] + offset.z;
                effect_start_at(EFFECT_POINT_LIGHT, &point.x, &start, unit, 0);
                return 1;
            }
            }
            break;
        }
        Effect *found = unit_effect_find(EFFECT_POINT_LIGHT, unit);
        if (found) {
            effect_release(found);
        }
        return 1;
    }
    case EFFECT_KATANA_OVERLAY: {
        if (on) {
            if (unit->kind != ITEM_KATANA && unit->kind != ITEM_E_KATA) {
                break;
            }
            effect_start(EFFECT_KATANA_OVERLAY, unit, data, 1);
            return 1;
        }
        // it fades out over the life it is given
        Effect *found = unit_effect_find(EFFECT_KATANA_OVERLAY, unit);
        if (found) {
            found->age = 0;
            found->life = 20;
        }
        particle_list_set_kind_life(effect_weapon_overlay_particles,
                                    EFFECT_KATANA_OVERLAY, 20);
        return 1;
    }
    case EFFECT_WEAPON_OVERLAY:
        if (unit->family != UNIT_CHARACTER) {
            return 0;
        }
        switch (on) {
        case EFFECT_REQUEST_STOP: {
            Unit *item = unit_carried_item(unit, 0);
            Effect *found = unit_effect_find(EFFECT_WEAPON_OVERLAY, item);
            if (found) {
                found->age = 0;
                found->life = 20;
                found->variant = EFFECT_WEAPON_OVERLAY_ENDING;
            }
            particle_list_set_unit_kind_life(effect_weapon_overlay_particles,
                                             EFFECT_WEAPON_OVERLAY, item, 20);
            effect_request(EFFECT_POINT_LIGHT, item, 0, 0);
            return 1;
        }
        case EFFECT_REQUEST_START:
            effect_start(EFFECT_WEAPON_OVERLAY, unit, data, 1);
            return 1;
        case EFFECT_REQUEST_HOLD_MOTION: {
            // it stands at full alpha until the unit's motion changes
            Unit *item = unit_carried_item(unit, 0);
            Effect *found = unit_effect_find(EFFECT_WEAPON_OVERLAY, item);
            if (found) {
                found->age = EFFECT_WEAPON_OVERLAY_SETTLED_AGE;
                found->life = -1;
                found->variant = unit->motion;
            }
            return 1;
        }
        }
        break;
    case EFFECT_KATANA_SWELL:
        if (unit->family != UNIT_CHARACTER) {
            return 0;
        }
        effect_start(EFFECT_KATANA_SWELL, unit, data, 1);
        return 1;
    case EFFECT_WEAPON_SPARKS:
        if (unit->family != UNIT_CHARACTER) {
            return 0;
        }
        switch (on) {
        case EFFECT_REQUEST_STOP:
            effects_end_on_unit(EFFECT_WEAPON_SPARKS, unit);
            return 1;
        case EFFECT_REQUEST_START:
            effect_start(EFFECT_WEAPON_SPARKS, unit, data, 1);
            return 1;
        }
        break;
    case EFFECT_GLINT:
        switch (on) {
        case EFFECT_REQUEST_STOP:
            effects_end_on_unit(EFFECT_GLINT, unit);
            return 1;
        case EFFECT_REQUEST_START:
            effect_start(EFFECT_GLINT, unit, data, 1);
            return 1;
        }
        break;
    case EFFECT_OVERLAY_ON_UNIT:
        if (on && unit_enabled_at(0)) {
            ScreenOverlayParams params;
            Matrix to_screen;
            Vector point;
            const EffectOverlayOnUnitRequest *overlay =
                (const EffectOverlayOnUnitRequest *)data;
            params.version = SCREEN_OVERLAY_PARAMS_VERSION;
            params.frames = overlay->frames;
            params.curve = EASE_LINE;
            params.alpha = SCREEN_OVERLAY_START_ALPHA;
            params.fade_delay = 0;
            // @hack redundant: this version of the overlay parameters ignores
            // blend
            params.blend = 0;
            // the unit's first point on the screen, in pixels
            matrix_push_base();
            matrix_product(&matrix_current, &matrix_current,
                           &camera_matrices.view);
            matrix_product(&matrix_current, &matrix_current,
                           &camera_matrices.plain_projection);
            matrix_current_get(&to_screen);
            matrix_pop(1);
            point_transform(&point.x, &unit->points[0].x, &to_screen);
            vector_scale_all(&point, &point, 1.0F / point.w);
            int x = (int)((float)present_parameters.BackBufferWidth *
                          ((point.x + 1.0F) * 0.5F));
            int y = (int)((1.0F - (point.y + 1.0F) * 0.5F) *
                          (float)present_parameters.BackBufferHeight);
            screen_overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_POINT, &params);
            // @bug logic: SCREEN_CAPTURED blocks the new overlay. these writes
            // change the existing overlay instead
            screen_overlay.zoom_y = screen_overlay.zoom_x = overlay->scale;
            screen_overlay.zoom_point_x = (float)x;
            screen_overlay.zoom_point_y = (float)y;
            return 1;
        }
        screen_overlay_reset();
        return 1;
    case EFFECT_PART_UPDRAFT:
        if (on == 1) {
            effect_emit(EFFECT_PART_UPDRAFT, unit, 1);
            return 1;
        }
        particle_list_remove_effect_unit(meshes_0d_particles, unit);
        return 1;
    case EFFECT_BREATH:
        if (on == 1) {
            effect_emit(EFFECT_BREATH, unit, 1);
            return 1;
        }
        particle_list_remove_effect_unit(meshes_0d_particles, unit);
        return 1;
    case EFFECT_PART_PUFF:
        if (on == 1) {
            effect_emit(EFFECT_PART_PUFF, unit, 1);
            return 1;
        }
        particle_list_remove_effect_unit(meshes_0d_particles, unit);
        particle_list_remove_effect_unit(distortion_particles, unit);
        return 1;
    case EFFECT_SHORT_PART_PUFF:
        if (on == 1) {
            effect_emit(EFFECT_SHORT_PART_PUFF, unit, 1);
            return 1;
        }
        particle_list_remove_effect_unit(meshes_0d_particles, unit);
        particle_list_remove_effect_unit(distortion_particles, unit);
        return 1;
    case EFFECT_OUTWARD_PUFFS:
        switch (on) {
        case EFFECT_REQUEST_PUFFS_PART_23:
            effect_outward_puffs_emit_rings(10, unit, 0x17);
            return 1;
        case EFFECT_REQUEST_PUFFS_PART_20:
            effect_outward_puffs_emit_rings(10, unit, 0x14);
            return 1;
        }
        break;
    case EFFECT_REAR_JETS:
        if (on) {
            unsigned short variant = EFFECT_HELI_REAR_JETS;
            effect_start(EFFECT_HELI, unit, &variant, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_HELI, unit);
        return 1;
    case EFFECT_FRONT_JETS:
        if (on) {
            unsigned short variant = EFFECT_HELI_FRONT_JETS;
            effect_start(EFFECT_HELI, unit, &variant, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_HELI, unit);
        return 1;
    case EFFECT_BOMB_BURST_REQUEST:
        effect_start(EFFECT_BOMB_BURST, unit, data, 1);
        return 1;
    case EFFECT_LIT_BURST:
        effect_start(EFFECT_LIT_BURST, unit, data, 1);
        return 1;
    case EFFECT_GUNSHOT:
        if (!unit || unit->family == UNIT_NO_FAMILY) {
            return 0;
        }
        effect_start(EFFECT_GUNSHOT, unit, data, 1);
        return 1;
    case EFFECT_TRACER:
        effect_tracer_emit(unit);
        return 1;
    case EFFECT_SYURI_TRAIL:
        if (on) {
            effect_settings_set(EFFECT_SYURI_TRAIL,
                                EFFECT_SETTINGS_SYURI_COPIES_ON, 1);
            // @bug logic: the preceding call already set effect_syuri_copies_on
            // to 1, so this test always passes
            if (effect_syuri_copies_on == 1 && unit->kind != ITEM_EX_SYURI &&
                unit->kind != ITEM_E_EX_SYU) {
                effect_start(EFFECT_SYURI_COPIES, unit, data, 1);
            }
            unit_trail_set(EFFECT_RIBBON_TRAIL, unit, TRAIL_SET_HOLD, 0);
            return 1;
        }
        unit_trail_set(EFFECT_RIBBON_TRAIL, unit, TRAIL_SET_LET_GO, 0);
        return 1;
    case EFFECT_ITEM_HIT: {
        if (unit->family == UNIT_ITEM && unit->kind == ITEM_SMOKEBOM) {
            break;
        }
        // @hack spelling: repeat the end of this block instead of sharing it.
        // EFFECT_ITEM_HIT_FLASH ignores the data in both calls
        Unit *other = (Unit *)data;
        if (other && other->family == UNIT_CHARACTER) {
            int other_kind = other->kind;
            if (other_kind == CHAR_ARUMA || other_kind == CHAR_DOKU) {
                break;
            }
            effect_start(EFFECT_ITEM_HIT_FLASH, unit, &id, 0);
            effect_emit(EFFECT_RISING_PUFFS, unit, 0);
            if (unit->kind == ITEM_EX_SYURI || unit->kind == ITEM_EX_SYU2 ||
                unit->kind == ITEM_E_EX_SYU) {
                effect_emit(EFFECT_FUSE_SPARKS, unit, 1);
                effect_emit(EFFECT_FUSE_PUFFS, unit, 1);
                return 1;
            }
            break;
        }
        int kind = EFFECT_ITEM_HIT_FLASH;
        unsigned char volume = volume_kind(unit->position);
        if (volume == VOLUME_WATER || volume == VOLUME_SPLASH) {
            effect_emit(EFFECT_SPLASH, unit, 0);
            return 1;
        }
        effect_start(EFFECT_ITEM_HIT_FLASH, unit, &kind, 0);
        effect_emit(EFFECT_RISING_PUFFS, unit, 0);
        if (unit->kind == ITEM_EX_SYURI || unit->kind == ITEM_EX_SYU2 ||
            unit->kind == ITEM_E_EX_SYU) {
            effect_emit(EFFECT_FUSE_SPARKS, unit, 1);
            effect_emit(EFFECT_FUSE_PUFFS, unit, 1);
            return 1;
        }
        break;
    }
    case EFFECT_RYU_HIT_FLASH: {
        Particle particle;
        particle_reset(&particle);
        effect_start(EFFECT_RYU_HIT_FLASH, unit, data, 0);
        particle.position.x = ((float *)data)[0];
        particle.position.y = ((float *)data)[1];
        particle.position.z = ((float *)data)[2];
        effect_rising_puffs_emit(&particle);
        return 1;
    }
    case EFFECT_UNIT_IN_WATER:
        if (!unit || unit->family != UNIT_CHARACTER) {
            break;
        }
        if (map_state == MAP_STATE_RUNNING &&
            map_state_late == MAP_STATE_STARTED) {
            unit_water_points_sync(unit);
            return 1;
        }
        if (unit->kind == CHAR_RYU || unit->kind == CHAR_KAGE ||
            unit->kind == CHAR_FISH || unit->kind == CHAR_B_FISH ||
            unit->kind == CHAR_E_RYU) {
            unit_splashes_step(unit);
        }
        if ((unit->kind == CHAR_RYU || unit->kind == CHAR_FISH ||
             unit->kind == CHAR_B_FISH || unit->kind == CHAR_E_RYU) &&
            (unit->move_class == MOVE_CLASS_UNDERWATER ||
             unit->move_class == MOVE_CLASS_AFLOAT)) {
            unit_wake_ripples(unit);
            return 1;
        }
        break;
    case EFFECT_WATER_ENTRY:
        unit_water_entry_emit(unit);
        return 1;
    case EFFECT_RIBBON_TRAIL:
        unit_trail_set(EFFECT_RIBBON_TRAIL, unit, on, 0);
        return 1;
    case EFFECT_KAGE_PUFFS: {
        if (on) {
            effect_start(EFFECT_KAGE_PUFFS, unit, data, 1);
            Vector sphere;
            vector_copy3(&sphere, &unit->positions[0]);
            sphere.w = EFFECT_KAGE_PUFFS_SEEN_RADIUS;
            sphere.y += EFFECT_KAGE_PUFFS_SEEN_RISE;
            if (camera_sphere_visible(&sphere) == 1) {
                effect_sound(EFFECT_KAGE_PUFFS, EFFECT_KAGE_PUFFS_START_SOUND,
                             &unit->positions[0], unit - units, 0);
                return 1;
            }
            break;
        }
        Effect *found = unit_effect_find(EFFECT_KAGE_PUFFS, unit);
        if (found) {
            found->age = 0;
            found->life = 40;
            Vector sphere;
            vector_copy3(&sphere, &unit->positions[0]);
            sphere.w = EFFECT_KAGE_PUFFS_SEEN_RADIUS;
            sphere.y += EFFECT_KAGE_PUFFS_SEEN_RISE;
            if (camera_sphere_visible(&sphere) == 1) {
                effect_sound(EFFECT_KAGE_PUFFS, EFFECT_KAGE_PUFFS_END_SOUND,
                             &unit->positions[0], unit - units, 0);
            }
        }
        return 1;
    }
    case EFFECT_DEFEAT:
        effect_start(EFFECT_DEFEAT, unit, data, 1);
        return 1;
    case EFFECT_CHARACTER_VARIANT:
        effect_start(EFFECT_CHARACTER_VARIANT, unit, data, 1);
        return 1;
    case EFFECT_MSQUARE:
        effect_start(EFFECT_MSQUARE, unit, data, 1);
        return 1;
    case EFFECT_REVIVE:
        effect_start(EFFECT_REVIVE, unit, data, 0);
        return 1;
    case EFFECT_HIT:
    case EFFECT_STRONG_HIT:
    case EFFECT_PUFF_HIT:
    case EFFECT_HEAVY_HIT:
    case EFFECT_OFFSET_PUFF_HIT:
        hit_effect_start(id, unit, (Unit *)data, on);
        return 1;
    case EFFECT_PARRY:
    case EFFECT_FULL_PARRY:
    case EFFECT_SMALL_PARRY:
    case EFFECT_OFFSET_PARRY:
    case EFFECT_TALLIED_PARRY:
    case EFFECT_SMALL_TALLIED_PARRY:
    case EFFECT_OFFSET_TALLIED_PARRY: {
        Unit *other = (Unit *)data;
        if (!other) {
            if (!unit || unit->family != UNIT_CHARACTER) {
                break;
            }
            unsigned short index;
            if (!unit_contact_index_get(&index, unit)) {
                break;
            }
            other = &units[index];
        }
        pending_effect_add(id, unit, on, 1, other);
        return 1;
    }
    case EFFECT_GUN_BLAST:
        effect_start(EFFECT_GUN_BLAST, unit, 0, 1);
        effect_start(EFFECT_BLAST_SCATTER, unit, 0, 1);
        effect_emit(EFFECT_BLAST_SPARKS, unit, 0);
        return 1;
    case EFFECT_SKINNED_PASS:
        unit_skinned_pass_set(unit, on);
        return 1;
    case EFFECT_YOKU_BEAM: {
        Unit *other;
        int i;
        for (i = 0, other = units; i < UNITS; i++, other++) {
            if (other->family == UNIT_CHARACTER && other->kind == CHAR_YOKU) {
                if (on) {
                    effect_start(EFFECT_YOKU_BEAM, other, data, 1);
                    return 1;
                }
                effects_end_on_unit(EFFECT_YOKU_BEAM, other);
                return 1;
            }
        }
        return 1;
    }
    case EFFECT_BEAM_BURST:
        if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_YOKU) {
            break;
        }
        effect_start(EFFECT_BEAM_BURST, unit, data, 1);
        return 1;
    case EFFECT_BONE_TAIL: {
        if (on) {
            effect_start(EFFECT_BONE_TAIL, unit, data, 1);
            return 1;
        }
        effects_end_on_unit(EFFECT_BONE_TAIL, unit);
        Unit *other;
        int i;
        for (i = 0, other = units; i < UNITS; i++, other++) {
            if (other->family == UNIT_CHARACTER && other->kind == CHAR_KASEK) {
                effect_start(EFFECT_BONE_BURST, other, unit, 1);
                return 1;
            }
        }
        return 1;
    }
    case EFFECT_FIRE_NINPO:
        effect_start(EFFECT_FIRE_NINPO, unit, data, 1);
        return 1;
    case EFFECT_ONIBI:
        if (on) {
            effect_start(EFFECT_ONIBI, unit, data, 1);
            return 1;
        }
        channels_stop(EFFECT_ONIBI_SOUND);
        effects_end_on_unit(EFFECT_ONIBI, unit);
        return 1;
    case EFFECT_PLAYER_BILLBOARDS:
        if (!unit_effect_find(EFFECT_PLAYER_BILLBOARDS, unit)) {
            effect_start(EFFECT_PLAYER_BILLBOARDS, unit, data, 1);
        }
        return 1;
    case EFFECT_HYOGA:
        effect_start(EFFECT_HYOGA, unit, data, 1);
        return 1;
    case EFFECT_HYOGA_PIECES:
        if (!unit_effect_find(EFFECT_HYOGA_PIECES, unit)) {
            effect_start(EFFECT_HYOGA_PIECES, unit, data, 1);
        }
        break;
    case EFFECT_SPARK:
        effect_start(EFFECT_SPARK, unit, data, 1);
        return 1;
    case EFFECT_SPARK_BOLT:
        effect_start(EFFECT_SPARK_BOLT, unit, data, 1);
        return 1;
    case EFFECT_KL_TWIST:
        effect_start(EFFECT_KL_TWIST, unit, data, 1);
        return 1;
    case EFFECT_ARROW_STREAK: {
        if (unit->family != UNIT_ITEM) {
            return 0;
        }
        if (on) {
            effect_start(EFFECT_ARROW_STREAK, unit, data, 1);
            return 1;
        }
        // the effect runs on, drawing nothing
        Effect *found = unit_effect_find(EFFECT_ARROW_STREAK, unit);
        if (found) {
            found->arrow_streak_words.shown = 0;
        }
        return 1;
    }
    case EFFECT_ARW03_BLAST:
        effect_start(EFFECT_ARW03_BLAST, unit, data, 1);
        return 1;
    case EFFECT_SURFACE_SPRAY:
        pending_effect_add(id, unit, on, 1, data);
        return 1;
    case EFFECT_SURFACE_SPLASH:
        // @hack spelling: this case and 0x69 duplicate the EFFECT_SURFACE_SPRAY
        // body
        pending_effect_add(id, unit, on, 1, data);
        return 1;
    case EFFECT_BODY_PUFFS:
        if (!unit) {
            return 0;
        }
        if (unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) {
            for (int i = 0; i < CONTACT_STRIKES; i++) {
                if (!unit->contacts[0].strikes[i].used) {
                    continue;
                }
                Unit *striker = &units[unit->contacts[0].strikes[i].striker];
                if (striker->family == UNIT_ITEM &&
                    striker->kind == ITEM_GB_MAG) {
                    Unit *carrier_or_owner =
                        item_unit_carrier_or_owner(striker);
                    if (carrier_or_owner &&
                        carrier_or_owner->kind == CHAR_GOBU &&
                        carrier_or_owner->coloring == 1) {
                        actor_take(carrier_or_owner, 0x8100, 0, 0, 0);
                        return 1;
                    }
                } else if (striker->family == UNIT_ITEM &&
                           striker->kind == ITEM_HAND &&
                           striker->move == 0xf9) {
                    Unit *carrier_or_owner =
                        item_unit_carrier_or_owner(striker);
                    if (carrier_or_owner) {
                        actor_take(carrier_or_owner, 0x8680, 0, 0, 0);
                        // this ends only the loop. the puffs may still start
                        break;
                    }
                } else if (striker->family == UNIT_ITEM &&
                           striker->kind == ITEM_WH_LASER) {
                    Unit *carrier_or_owner =
                        item_unit_carrier_or_owner(striker);
                    if (carrier_or_owner) {
                        effect_start(EFFECT_BODY_PUFFS, unit, carrier_or_owner,
                                     0);
                        EffectImpactStart at;
                        vector_copy3(&at.position, &unit->points[0]);
                        at.direction.x = axis_y.x;
                        at.direction.y = axis_y.y;
                        at.direction.z = axis_y.z;
                        at.variant = EFFECT_IMPACT_CHARGE_TILTED;
                        effect_start(EFFECT_IMPACT, striker, &at, 0);
                        effect_request(EFFECT_SHADE_FLASH, 0, 0, 1);
                        camera_rig_shake_at(camera_system.current,
                                            WH_LASER_SHAKE, &at.position.x);
                        return 1;
                    }
                }
            }
        }
        // the puffs leave from the shapes of the unit's parts
        if (!unit->model) {
            return 0;
        }
        if (model_file_section_kind(unit->model->file, MODEL_SECTION_SHAPES) ==
                MODEL_SECTION_ABSENT ||
            unit->kind == CHAR_UFO) {
            break;
        }
        effect_start(EFFECT_BODY_PUFFS, unit, 0, 0);
        return 1;
    case EFFECT_GROUND_BLOOD:
        effect_start(EFFECT_GROUND_BLOOD, unit, data, 1);
        return 1;
    case EFFECT_VELOCITY_ALIGNED:
        pending_effect_add(id, unit, on, 1, data);
        return 1;
    case EFFECT_CARRIER_FLASH_1:
        effect_start(EFFECT_CARRIER_FLASH_1, unit, data, 1);
        effect_start(EFFECT_CARRIER_FLASH_2, unit, data, 1);
        return 1;
    case EFFECT_DEFLECT:
        effect_start(EFFECT_DEFLECT, unit, data, 1);
        return 1;
    case EFFECT_SHADE_FLASH:
        effect_slot_start(EFFECT_SHADE_FLASH, 16, 1, 0, 0);
        return 1;
    case EFFECT_WHITE_FLASH:
        effect_slot_start(EFFECT_WHITE_FLASH, 16, 1, 0, 0);
        return 1;
    case EFFECT_RED_FLASH:
        effect_slot_start(EFFECT_RED_FLASH, 16, 1, 0, 0);
        return 1;
    case EFFECT_IMPACT: {
        if (!unit || unit->family == UNIT_NO_FAMILY) {
            break;
        }
        EffectImpactStart at;
        short value = *(short *)data;
        // @bug logic: the bitwise OR is always nonzero. on selects the point
        // even when the caller leaves EFFECT_IMPACT_POINT_GIVEN clear
        if (value | EFFECT_IMPACT_POINT_GIVEN) {
            at.variant = value & 0xff;
            at.point = on;
        } else {
            at.variant = value;
            at.point = -1;
        }
        switch (at.variant) {
        case EFFECT_IMPACT_STAGGERED_RUNS:
            if (unit->kind == ITEM_AMY_GUN || unit->kind == ITEM_M_A_GUN) {
                __declspec(align(16)) Matrix matrix;
                matrix_copy(&matrix, &unit->matrices[0]);
                matrix._41 = unit->position[0];
                matrix._42 = unit->position[1];
                matrix._43 = unit->position[2];
                point_transform(&at.position.x, &effect_muzzle_point.x,
                                &matrix);
                vector_scale(&at.direction, (const Vector *)&unit->matrices[0],
                             -1.0F);
            } else {
                at.position.x = unit->position[0];
                at.position.y = unit->position[1];
                at.position.z = unit->position[2];
                at.direction.x = unit->matrices[0]._11;
                at.direction.y = unit->matrices[0]._12;
                at.direction.z = unit->matrices[0]._13;
            }
            effect_outward_puffs_emit_circle(
                &at.position.x, 6, 0, &at.direction, 0.2F,
                EFFECT_OUTWARD_PUFFS_ALONG_DIRECTION);
            break;
        case EFFECT_IMPACT_S_MUR_CROSSED:
            if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_S_MUR) {
                return 0;
            }
            vector_copy3(&at.position, &unit->points[4]);
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_DOKU_CROSSED:
            if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_DOKU) {
                return 0;
            }
            vector_copy3(&at.position, &unit->points[1]);
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_TITAN_CROSSED:
            if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_TITAN) {
                return 0;
            }
            vector_copy3(&at.position, &unit->points[2]);
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_CROSSED:
        case EFFECT_IMPACT_CHARGE_CROSSED:
        case EFFECT_IMPACT_FULL_CROSSED:
        case EFFECT_IMPACT_CROSSED_ALT:
        case EFFECT_IMPACT_LONG_CHARGE_CROSSED:
        case EFFECT_IMPACT_LONG_FULL_CROSSED:
        case EFFECT_IMPACT_SMALL_CROSSED:
        case EFFECT_IMPACT_TINTED_CROSSED:
            if (at.point < 0) {
                vector_copy3(&at.position, &unit->points[1]);
            } else {
                vector_copy3(&at.position, &unit->points[at.point]);
            }
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_S_MUR_TILTED:
            if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_S_MUR) {
                return 0;
            }
            vector_copy3(&at.position, &unit->points[2]);
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_DOKU_TILTED:
            if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_DOKU) {
                return 0;
            }
            vector_copy3(&at.position, &unit->points[0]);
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_TITAN_TILTED:
            if (unit->family != UNIT_CHARACTER || unit->kind != CHAR_TITAN) {
                return 0;
            }
            vector_copy3(&at.position, &unit->points[1]);
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_TILTED:
        case EFFECT_IMPACT_FACING_RUNS:
        case EFFECT_IMPACT_CHARGE_TILTED:
        case EFFECT_IMPACT_FULL_TILTED:
        case EFFECT_IMPACT_TILTED_ALT:
        case EFFECT_IMPACT_LONG_CHARGE_TILTED:
        case EFFECT_IMPACT_LONG_FULL_TILTED:
        case EFFECT_IMPACT_SMALL_TILTED:
            if (at.point < 0) {
                vector_copy3(&at.position, &unit->points[0]);
            } else {
                vector_copy3(&at.position, &unit->points[at.point]);
            }
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_FLAT:
        case EFFECT_IMPACT_CHARGE_FLAT:
        case EFFECT_IMPACT_FULL_FLAT:
            vector_copy3(&at.position, &unit->points[0]);
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        // @hack spelling: cases 30 and 8 each repeat the preceding case's body
        // instead of sharing it
        case EFFECT_IMPACT_FACING_FLASH:
            vector_copy3(&at.position, &unit->points[0]);
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_FAINT_RISE:
            at.position.x = unit->position[0];
            at.position.y = unit->position[1];
            at.position.z = unit->position[2];
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            effect_outward_puffs_emit_rings(3, unit, 2);
            break;
        case EFFECT_IMPACT_RISE:
            if (at.point < 0) {
                at.position.x = unit->position[0];
                at.position.y = unit->position[1];
                at.position.z = unit->position[2];
            } else {
                vector_copy3(&at.position, &unit->points[at.point]);
            }
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_LONG_FLASH_DISTORTED:
        case EFFECT_IMPACT_LONG_FLASH:
            at.position.x = unit->position[0];
            at.position.y = unit->position[1];
            at.position.z = unit->position[2];
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_DOUBLE_RISE:
            at.position.x = unit->position[0];
            at.position.y = unit->position[1];
            at.position.z = unit->position[2];
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            effect_outward_puffs_emit_rings(2, unit, 2);
            break;
        case EFFECT_IMPACT_RISE_EACH_STEP:
            at.position.x = unit->position[0];
            at.position.y = unit->position[1];
            at.position.z = unit->position[2];
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            effect_outward_puffs_emit_rings(2, unit, 2);
            break;
        case EFFECT_IMPACT_CIRCLE_RISE:
            at.position.x = unit->position[0];
            at.position.y = unit->position[1];
            at.position.z = unit->position[2];
            vector_normalize(&at.direction,
                             (const Vector *)&character_infos[unit->record]
                                 .matrices[0]
                                 .m[MATRIX_ROW_Y]);
            effect_outward_puffs_emit_circle(&at.position.x, 6, 0,
                                             &at.direction, 0.5F,
                                             EFFECT_OUTWARD_PUFFS_OUTWARD);
            break;
        case EFFECT_IMPACT_GROUND_BURST: {
            CharacterInfo *info = &character_infos[unit->record];
            if (!unit->move_class) {
                at.position.x = unit->position[0];
                at.position.y = unit->position[1];
                at.position.z = unit->position[2];
            } else {
                Vector down;
                Vector to;
                Vector hit;
                Vector normal;
                float distance;
                unsigned short surface;
                vector_scale(&down, &axis_y, -EFFECT_IMPACT_PROBE_DEPTH);
                vector_add(&to, &unit->positions[0], &down);
                if (!probe_segment(0, unit->position, &to.x, &hit, &normal,
                                   &distance, &surface)) {
                    // @bug uninitialized: break exits the switch. the burst
                    // still starts with no position or direction and puts a
                    // light at the unset position
                    break;
                }
                vector_copy3(&at.position, &hit);
            }
            vector_normalize(
                &at.direction,
                (const Vector *)&info->matrices[0].m[MATRIX_ROW_Z]);
            break;
        }
        // only the parry burst below fills in position and direction. the
        // switches and distortion passes do not need them
        case EFFECT_IMPACT_ARM_FLASH:
            hit_flash_armed = on == 1;
            break;
        case EFFECT_IMPACT_QUEUE_HEAVY_HIT:
            if (heavy_hit_wait <= 0) {
                pending_effect_add(EFFECT_HEAVY_HIT, unit, 1, 5, 0);
                heavy_hit_wait = HEAVY_HIT_WAIT;
            }
            break;
        case EFFECT_IMPACT_HOLD_EFFECTS:
            effect_slot_start(EFFECT_HOLD_EFFECTS, 12, 0, 0, 0);
            effect_slot_start(EFFECT_SHADE_FLASH, 16, 1, 0, 0);
            break;
        case EFFECT_IMPACT_SHADE_FLASH:
            effect_slot_start(EFFECT_SHADE_FLASH, 16, 1, 0, 0);
            break;
        case EFFECT_IMPACT_PARRY_BURST:
            if (at.point >= 0) {
                vector_copy3(&at.position, &unit->points[at.point]);
            }
            at.direction.x = unit->velocity[0];
            at.direction.y = unit->velocity[1];
            at.direction.z = unit->velocity[2];
            break;
        case EFFECT_IMPACT_DISTORTION:
        case EFFECT_IMPACT_SMOKE_DISTORTION:
            break;
        default:
            return 0;
        }
        effect_start(EFFECT_IMPACT, unit, &at, 0);
        break;
    }
    case EFFECT_STREAKS: {
        // @hack redundant: stopping the emitter still reads the pattern
        unsigned short pattern = *(unsigned short *)data;
        if (on != 1) {
            particle_list_remove_effect_unit(trail_particles, unit);
            return 1;
        }
        effect_streaks_emit(unit, pattern, 1, 0, 0);
        return 1;
    }
    case EFFECT_RIPPLE_LONG:
        ripple_start_long((const Matrix *)data);
        return 1;
    case EFFECT_RIPPLE_SHORT:
        ripple_start_short((const Matrix *)data);
        return 1;
    case EFFECT_HOLD_EFFECTS:
        effect_slot_start(EFFECT_HOLD_EFFECTS, *(short *)data, 0, 0, 0);
        return 1;
    case EFFECT_DA_RAIL: {
        if (on) {
            effect_start(EFFECT_DA_RAIL, unit, data, 1);
            effect_slot_start(EFFECT_DA_RAIL, -1, 1, unit, 0);
            Effect *found = unit_effect_find(EFFECT_DA_RAIL, unit);
            // @bug memory: effect_slot_find returns null where every slot was
            // taken and none runs EFFECT_DA_RAIL. this writes through it
            effect_slot_find(EFFECT_DA_RAIL)->effect = found;
            return 1;
        }
        Effect *found = unit_effect_find(EFFECT_DA_RAIL, unit);
        EffectSlot *slot = effect_slot_find(EFFECT_DA_RAIL);
        if (found) {
            found->life = found->age + 10;
        }
        if (!slot) {
            break;
        }
        slot->time = slot->age + 10;
        return 1;
    }
    case EFFECT_DA_STAMP: {
        if (on) {
            effect_start(EFFECT_DA_STAMP, unit, data, 1);
            return 1;
        }
        Unit *carrier_or_owner = item_unit_carrier_or_owner(unit);
        // the stamp expires 20 steps after fade_age. setting fade_age to 1
        // makes older stamps expire on the next update
        Effect *found = unit_effect_find(EFFECT_DA_STAMP, carrier_or_owner);
        if (found) {
            found->da_stamp_words.fade_age = 1;
            return 1;
        }
        effects_end_on_unit(EFFECT_DA_STAMP, unit);
        return 1;
    }
    case EFFECT_DAINA_HIT:
        effect_start(EFFECT_DAINA_HIT, unit, &units[0], 1);
        return 1;
    case EFFECT_DAINA_HIT_OTHER:
        effect_start(EFFECT_DAINA_HIT, unit, data, 1);
        return 1;
    case EFFECT_DAINA_PLAYER:
        if (on) {
            effect_start(EFFECT_DAINA_PLAYER, unit, data, 1);
            return 1;
        }
        effects_end_on_unit(EFFECT_DAINA_PLAYER, unit);
        return 1;
    case EFFECT_PART_FLICKER: {
        if (on) {
            effect_start(EFFECT_PART_FLICKER, unit, data, 1);
            return 1;
        }
        Effect *found = unit_effect_find(EFFECT_PART_FLICKER, unit);
        if (found) {
            found->life = 10;
            return 1;
        }
        effects_end_on_unit(EFFECT_PART_FLICKER, unit);
        return 1;
    }
    case EFFECT_FURAU_ICE: {
        if (unit->family != UNIT_ITEM) {
            return 0;
        }
        int variant = *(int *)data;
        if (variant < EFFECT_FURAU_ICE_PIECE ||
            variant > EFFECT_FURAU_ICE_TRAIL) {
            break;
        }
        effect_start(EFFECT_FURAU_ICE, unit, data, 1);
        return 1;
    }
    case EFFECT_MARUB: {
        if (on) {
            effect_start(EFFECT_MARUB, unit, data, 0);
            return 1;
        }
        Effect *found = unit_effect_find(EFFECT_MARUB, unit);
        if (found) {
            if (found->variant == EFFECT_MARUB_BALL) {
                unsigned short variant = EFFECT_MARUB_BALL_BURST;
                effect_request(EFFECT_MARUB, found->unit, &variant, 1);
            }
            effect_release(found);
            return 1;
        }
        effects_end_on_unit(EFFECT_MARUB, unit);
        return 1;
    }
    case EFFECT_ARUMA:
        if (on) {
            effect_start(EFFECT_ARUMA, unit, data, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_ARUMA, unit);
        return 1;
    case EFFECT_LINE_TRAIL:
        unit_trail_set(EFFECT_LINE_TRAIL, unit, on, 0);
        return 1;
    case EFFECT_BLADE_14_TRAIL:
        unit_trail_set(EFFECT_BLADE_14_TRAIL, unit, on, 0);
        return 1;
    case EFFECT_BLADE_15_TRAIL:
        unit_trail_set(EFFECT_BLADE_15_TRAIL, unit, on, 0);
        return 1;
    case EFFECT_BLADE_16_TRAIL:
        unit_trail_set(EFFECT_BLADE_16_TRAIL, unit, on, 0);
        return 1;
    case EFFECT_BLADE_17_TRAIL:
        unit_trail_set(EFFECT_BLADE_17_TRAIL, unit, on, 0);
        return 1;
    case EFFECT_BLADE_18_TRAIL:
        unit_trail_set(EFFECT_BLADE_18_TRAIL, unit, on, 0);
        return 1;
    case EFFECT_BLADE_19_TRAIL:
        unit_trail_set(EFFECT_BLADE_19_TRAIL, unit, on, 0);
        return 1;
    case EFFECT_PUFF_PAIR:
        if (on) {
            puffs_add_pair((const float *)data);
        } else {
            puffs_reset();
        }
        // fall through
    case EFFECT_KASEK_DEBRIS:
        effect_start(EFFECT_KASEK_DEBRIS, unit, data, 0);
        break;
    case EFFECT_PULSING_SPURT:
        if (on) {
            effect_start(EFFECT_PULSING_SPURT, unit, data, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_PULSING_SPURT, unit);
        return 1;
    case EFFECT_SWAT:
        if (on == 1) {
            effect_start(EFFECT_SWAT, unit, data, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_SWAT, unit);
        return 1;
    case EFFECT_ARMY:
        effect_start(EFFECT_ARMY, unit, data, 0);
        return 1;
    case EFFECT_UFO:
        if (on == 1) {
            effect_start(EFFECT_UFO, unit, data, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_UFO, unit);
        return 1;
    case EFFECT_TANK: {
        if (on == 1) {
            effect_start(EFFECT_TANK, unit, data, 0);
            return 1;
        }
        // the state's last effect ends, or takes data's second word as speed
        short state = *(short *)data;
        if (!state) {
            break;
        }
        Effect *found = 0;
        Effect *entry = effects;
        for (int i = 0; i < EFFECTS; i++, entry++) {
            if (entry->kind == id && entry->unit == unit &&
                entry->words[0] == state) {
                found = entry;
            }
        }
        if (!found) {
            break;
        }
        if (!on) {
            effect_release(found);
            return 1;
        }
        found->tank_words.jet_speed = ((short *)data)[1];
        return 1;
    }
    case EFFECT_HELI:
        if (on) {
            effect_start(EFFECT_HELI, unit, data, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_HELI, unit);
        return 1;
    case EFFECT_DOKU:
        return effect_request_by_state(EFFECT_DOKU, unit, data, on,
                                       *(unsigned short *)data,
                                       EFFECT_DOKU_HOMING, EFFECT_DOKU_FLASH);
    case EFFECT_S_DOK:
        return effect_request_by_state(EFFECT_S_DOK, unit, data, on,
                                       *(unsigned short *)data,
                                       EFFECT_S_DOK_HOMING, EFFECT_S_DOK_FLASH);
    case EFFECT_CHARGE_FULL:
        switch (on) {
        case EFFECT_REQUEST_STOP: {
            // even a stop request reads the streak pattern
            int pattern = EFFECT_STREAKS_CHARGE_FULL;
            // @hack redundant: set preset twice and pass &preset instead of
            // null data. EFFECT_POINT_LIGHT reads no data on an end request
            int preset = EFFECT_LIGHT_PRESET_BLUE;
            Unit *item = unit_carried_item(unit, 0);
            effects_end_on_unit(EFFECT_CHARGE_FULL, unit);
            effect_request(EFFECT_STREAKS, item, &pattern, 0);
            preset = EFFECT_LIGHT_PRESET_ORANGE;
            effect_request(EFFECT_POINT_LIGHT, unit, &preset, 0);
            screen_overlay_fade_out(EFFECT_CHARGE_OVERLAY_FADE);
            channels_stop(EFFECT_CHARGE_SOUND);
            player_charge_filled = 0;
            return 1;
        }
        case EFFECT_REQUEST_START:
            effect_start(EFFECT_CHARGE_FULL, unit, data, 0);
            return 1;
        case EFFECT_REQUEST_HOLD_MOTION: {
            Unit *item = unit_carried_item(unit, 0);
            Effect *found = unit_effect_find(EFFECT_CHARGE_FULL, item);
            if (found) {
                found->life = -1;
                found->variant = unit->motion;
            }
            return 1;
        }
        }
        break;
    case EFFECT_CHARGE_RISING:
        switch (on) {
        case EFFECT_REQUEST_STOP: {
            int pattern = EFFECT_STREAKS_CHARGE_RISING;
            // @hack redundant: set preset to EFFECT_LIGHT_PRESET_BLUE twice and
            // pass &preset even though data can be null
            int preset = EFFECT_LIGHT_PRESET_BLUE;
            Unit *item = unit_carried_item(unit, 0);
            effects_end_on_unit(EFFECT_CHARGE_RISING, unit);
            effect_request(EFFECT_STREAKS, item, &pattern, 0);
            preset = EFFECT_LIGHT_PRESET_BLUE;
            effect_request(EFFECT_POINT_LIGHT, unit, &preset, 0);
            screen_overlay_fade_out(EFFECT_CHARGE_OVERLAY_FADE);
            channels_stop(EFFECT_CHARGE_SOUND);
            return 1;
        }
        case EFFECT_REQUEST_START:
            effect_start(EFFECT_CHARGE_RISING, unit, data, 0);
            return 1;
        case EFFECT_REQUEST_HOLD_MOTION: {
            Unit *item = unit_carried_item(unit, 0);
            Effect *found = unit_effect_find(EFFECT_CHARGE_RISING, item);
            if (found) {
                found->life = -1;
                found->variant = unit->motion;
            }
            return 1;
        }
        }
        break;
    case EFFECT_MOTES:
        if (on == 1) {
            effect_start(EFFECT_MOTES, unit, data, 1);
            return 1;
        }
        effects_end_on_unit(EFFECT_MOTES, unit);
        return 1;
    case EFFECT_WEAPON_FLASH:
        effect_start(EFFECT_WEAPON_FLASH, unit, data, 0);
        return 1;
    case EFFECT_PART_SPURT:
        effect_start(EFFECT_PART_SPURT, unit, data, 0);
        return 1;
    case EFFECT_KASEK:
        effect_start(EFFECT_KASEK, unit, data, 1);
        return 1;
    case EFFECT_ZANBA:
        effect_start(EFFECT_ZANBA, unit, data, 1);
        return 1;
    case EFFECT_BOKU:
        effect_start(EFFECT_BOKU, unit, data, 1);
        return 1;
    case EFFECT_YOTO:
        return effect_request_by_state(EFFECT_YOTO, unit, data, on,
                                       *(unsigned short *)data,
                                       EFFECT_YOTO_HOMING, EFFECT_YOTO_FLASH);
    case EFFECT_KOKU:
        if (on == 1) {
            effect_start(EFFECT_KOKU, unit, data, 1);
            return 1;
        }
        effects_end_on_unit(EFFECT_KOKU, unit);
        return 1;
    case EFFECT_FU_SYURI:
        effect_start(EFFECT_FU_SYURI, unit, data, 1);
        return 1;
    case EFFECT_HITODAMA:
        if (on == 1) {
            effect_start(EFFECT_HITODAMA, unit, data, 1);
            return 1;
        }
        effects_end_on_unit(EFFECT_HITODAMA, unit);
        return 1;
    case EFFECT_KOTEI:
        if (on == 1) {
            effect_start(EFFECT_KOTEI, unit, data, 1);
            return 1;
        }
        channels_stop(EFFECT_KOTEI_SOUND);
        effects_end_on_unit(EFFECT_KOTEI, unit);
        return 1;
    case EFFECT_SUMAU:
        if (on == 1) {
            effect_start(EFFECT_SUMAU, unit, data, 1);
            return 1;
        }
        effects_end_on_unit(EFFECT_SUMAU, unit);
        return 1;
    case EFFECT_UNAGI_BALL:
        if (on == 1) {
            effect_start(EFFECT_UNAGI_BALL, unit, data, 1);
            return 1;
        }
        effects_end_on_unit(EFFECT_UNAGI_BALL, unit);
        return 1;
    case EFFECT_ACTOR_START:
        actor_start(unit, ((unsigned short *)data)[0], ((short *)data)[1]);
        return 1;
    case EFFECT_ENMY_BL: {
        if (on == 1) {
            effect_start(EFFECT_ENMY_BL, unit, data, 0);
            return 1;
        }
        Effect *found = unit_effect_find(EFFECT_ENMY_BL, unit);
        if (found) {
            found->age = 0;
            found->life = 60;
        }
        return 1;
    }
    case EFFECT_ACTOR_COMMAND:
        switch (*(unsigned short *)data) {
        case 0: {
            int stage = unit->stage;
            actor_start(unit, 0x8010,
                        stage != STG_TOMB_12
                            ? (stage != STG_TLNB_05 ? 0x73 : 0x79)
                            : 0x7f);
            return 1;
        }
        case 1:
            actor_take(unit, 0x8032, 0, 0, 0);
            return 1;
        case 2:
            actor_take(unit, 0x8030, 0, 0, 0);
            return 1;
        }
        break;
    case EFFECT_RAY_FLARE:
        if (on == 1) {
            effect_start(EFFECT_RAY_FLARE, unit, data, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_RAY_FLARE, unit);
        return 1;
    case EFFECT_ITEM_GLOW:
        if (on == 1) {
            effect_start(EFFECT_ITEM_GLOW, unit, data, 1);
            return 1;
        }
        effects_end_on_unit(EFFECT_ITEM_GLOW, unit);
        return 1;
    case EFFECT_EMPTY:
        effect_start(EFFECT_EMPTY, unit, data, 1);
        return 1;
    case EFFECT_DROP_COLLECT:
        effect_start(EFFECT_DROP_COLLECT, unit, data, 0);
        return 1;
    case EFFECT_ROD_RISE:
        effect_start(EFFECT_ROD_RISE, unit, data, 1);
        return 1;
    case EFFECT_ROD_SPREAD:
        effect_start(EFFECT_ROD_SPREAD, unit, data, 1);
        return 1;
    case EFFECT_BREATH_PULSE:
        if (on == 1) {
            effect_start(EFFECT_BREATH_PULSE, unit, data, 0);
            return 1;
        }
        particle_list_remove_effect_unit(meshes_0d_particles, unit);
        effects_end_on_unit(EFFECT_BREATH_PULSE, unit);
        return 1;
    case EFFECT_SCENE_BLOOD:
        effect_start(EFFECT_SCENE_BLOOD, unit, data, 0);
        return 1;
    case EFFECT_OVERHEAD_OVERLAY:
        if (on == 1) {
            effect_start(EFFECT_OVERHEAD_OVERLAY, unit, data, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_OVERHEAD_OVERLAY, unit);
        return 1;
    case EFFECT_PLAYER_BLOOD_SPRAY:
        effect_start(EFFECT_PLAYER_BLOOD_SPRAY, unit, data, 1);
        return 1;
    case EFFECT_PLAYER_BLOOD_BURST:
        effect_start(EFFECT_PLAYER_BLOOD_BURST, unit, data, 0);
        return 1;
    case EFFECT_TOGGLE_OFF_FLASH:
        effect_start(EFFECT_TOGGLE_OFF_FLASH, unit, data, 0);
        return 1;
    case EFFECT_TOGGLE_FLASH:
        effect_start(EFFECT_TOGGLE_FLASH, unit, data, 0);
        return 1;
    case EFFECT_TITAN_SWORD:
        if (on == 1) {
            unit_trail_texture_set(unit, TRAIL_BLADE_18, 0x4f);
            effect_start(EFFECT_TITAN_SWORD, unit, data, 0);
            return 1;
        }
        effects_end_on_unit(EFFECT_TITAN_SWORD, unit);
        return 1;
    case EFFECT_T_FIRE:
        if (on == 1) {
            effect_start(EFFECT_T_FIRE, unit, data, 0);
        } else {
            effects_end_on_unit(EFFECT_T_FIRE, unit);
        }
    }
    return 1;
}

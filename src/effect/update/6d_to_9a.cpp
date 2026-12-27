// the updates of EFFECT_SOHEI_MAGIC to EFFECT_BONE_BURST in the game's order

#include <stdlib.h>
#include "camera/view.h"
#include "character/defeat.h"
#include "character/info.h"
#include "character/move.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/request.h"
#include "effect/run.h"
#include "effect/skinned.h"
#include "effect/trail.h"
#include "effect/update.h"
#include "file/loaded.h"
#ifdef NGB_ARM64
#include "item/unit.h"
#endif
#include "lighting/effect_light.h"
#include "map/map.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/update/6d_to_9a/values.inc"

#define GROWTH_STEPS 15

void effect_boku_burst_update(Effect *effect);
void effect_yoto_motion_update(Effect *effect);
void effect_yoto_homing_update(Effect *effect);
void effect_fu_syuri_sparks_update(Effect *effect);

static inline void effect_fade_by_age(Effect *effect)
{
    float level = 1.0F;
    if (effect->life > 0) {
        level = 1.0F - (1.0F / effect->life) * effect->age;
    }
    effect->fade = level;
}
// @hack link: keep this lookup local. another call to unit_trail_find_owned
// would emit a separate function body
static inline Trail *unit_trail_effect_bands_of(Unit *unit, void *owner)
{
    unsigned short index;
    return trail_find(&index, unit, TRAIL_EFFECT_BANDS, owner, 1);
}
// value at step n of a linear ramp that starts at from and reaches to at
// GROWTH_STEPS
static inline float growth_lerp(float from, float to, int n)
{
    float grown = n * (FLOAT_QUOTIENT((to - from), GROWTH_STEPS));
    return grown + from;
}
// what EFFECT_ZANBA's scale grows by along y, from 1, over the effect's life
float effect_zanba_stretch = EFFECT_ZANBA_STRETCH_INITIAL;

// fraction of each direction vector added to the Zanba passes per step
float effect_zanba_drift = EFFECT_ZANBA_DRIFT_INITIAL;

// the steps by which the second_scale of EFFECT_DA_STAMP and EFFECT_BONE_BURST
// lags the first_scale
int effect_growth_delay = EFFECT_GROWTH_DELAY_INITIAL;

int effects_queued_late = EFFECTS_QUEUED_LATE_INITIAL;

// the play_steps at which EFFECT_BONE_BURST last stepped its textures
int effect_bone_burst_stepped_at = 0;

int effect_furau_ice_stand_animated = 0;

int effect_furau_ice_piece_animated = 0;

#define EFFECT_SOHEI_MAGIC_TURN (TURN_RADIANS / 72)
#define EFFECT_SOHEI_MAGIC_FAST_TURN (TURN_RADIANS / 64)

void effect_sohei_magic_update(Effect *effect)
{
    switch (effect->variant) {
    case EFFECT_SOHEI_MAGIC_FLARE_SKINNED:
    case EFFECT_SOHEI_MAGIC_FLARE:
        effect->sohei_magic_flare.spin_turns[0].x -= EFFECT_SOHEI_MAGIC_TURN;
        effect->sohei_magic_flare.spin_turns[0].y += EFFECT_SOHEI_MAGIC_TURN;
        effect->sohei_magic_flare.spin_turns[1].x -=
            EFFECT_SOHEI_MAGIC_FAST_TURN;
        effect->sohei_magic_flare.spin_turns[1].y +=
            EFFECT_SOHEI_MAGIC_FAST_TURN;
        effect->sohei_magic_flare.spin_turns[2].x -= EFFECT_SOHEI_MAGIC_TURN;
        effect->sohei_magic_flare.spin_turns[2].y += EFFECT_SOHEI_MAGIC_TURN;
        if (effect->variant == EFFECT_SOHEI_MAGIC_FLARE_SKINNED &&
            effect->age == 3) {
            unit_skinned_pass_set(effect->unit, effect->skinned_pass_on);
        }
        break;
    case EFFECT_SOHEI_MAGIC_SHOWN:
    case EFFECT_SOHEI_MAGIC_FADING:
    case EFFECT_SOHEI_MAGIC_BURST:
        if (!effect->other) {
            effect_release(effect);
            return;
        }
        if (effect->variant != EFFECT_SOHEI_MAGIC_FADING &&
            effect->other->move == 9) {
            effect->variant = EFFECT_SOHEI_MAGIC_FADING;
            effect->sohei_magic_item.change_age = effect->age;
        }
        if (!effect->model) {
            effect_release(effect);
        }
        break;
    }
}

void effect_sohei_mesh_update(Effect *effect)
{
    if (effect->unit->alpha < FADED_ALPHA && !unit_undefeated(effect->unit)) {
        effect_release(effect);
        return;
    }
    ModelNode *node = model_node_find_inline(effect->model, 0x14);
    // @bug memory: without mesh 0x14 this reads animations through null
    if (node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
}

// the facing scale grows until age 20, and both scales from age 40
void effect_katana_swell_update(Effect *effect)
{
    if (effect->katana_swell_words.start_motion != effect->other->motion) {
        effect_release(effect);
        return;
    }
    unsigned short age = effect->age;
    float share;
    if (age < 40) {
        if (age < 20) {
            share = age * 0.05F;
            float wide = share;
            float tall = share;
            unsigned short kind = effect->unit->kind;
            if (kind == ITEM_SKATA || kind == ITEM_E_SKATA) {
                wide = share * 4.0F;
                tall = share * 3.0F;
            }
            effect->katana_swell.facing_scale.x =
                effect->katana_swell.facing_scale.z = wide * 0.5F + 1.0F;
            effect->katana_swell.facing_scale.y = tall;
            effect->katana_swell.facing_scale.w = share;
        }
        if (effect->age < 20) {
            effect->katana_swell.spin_scale.w = effect->age * 0.05F;
        }
    } else {
        float wide = 0.1F;
        float tall = 0.1F;
        switch (effect->unit->kind) {
        case ITEM_SKATA:
        case ITEM_SSABE:
        case ITEM_E_SKATA:
        case ITEM_E_SSABE:
            tall = 0.3F;
            wide = 0.4F;
            break;
        // @hack redundant: the other four kinds' case, which sets the rates
        // they hold already
        case ITEM_KATANA:
        case ITEM_SABER:
        case ITEM_E_KATA:
        case ITEM_E_SABER:
            wide = 0.1F;
            tall = 0.1F;
            break;
        }
        // @hack spelling: steps refers to past, which holds age - 20. the
        // product could use age - 20 directly
        int past = age - 20;
        const int &steps = past;
        float level = (1.0F / (effect->life - 20)) * steps;
        share = level;
        // @bug arithmetic: the last 20 steps use a fraction measured from
        // age 20. for the starting life of 65 the alpha jumps from 1 to 19 /
        // 45 in one step
        if (age > effect->life - 20) {
            level = 1.0F - level;
        } else {
            level = 1.0F;
        }
        float alpha = level;
        // @hack spelling: the x, y and z stores go through first, a reference,
        // rather than naming effect->katana_swell.facing_scale
        Vector *const &first = &effect->katana_swell.facing_scale;
        wide *= share;
        tall *= share;
        first->x += wide;
        first->z += wide;
        first->y += tall;
        effect->katana_swell.facing_scale.w = alpha;
        effect->katana_swell.spin_scale.x += wide;
        effect->katana_swell.spin_scale.z += wide;
        effect->katana_swell.spin_scale.y += tall;
        effect->katana_swell.spin_scale.w = alpha;
    }
    effect->katana_swell.first_spin += effect->katana_swell.first_spin_step;
    effect->katana_swell.second_spin += effect->katana_swell.second_spin_step;
}

void effect_zanba_update(Effect *effect)
{
    unsigned short age = effect->age;
    if (age <= 5) {
        float steps = age;
        effect->zanba.scale.w = steps * 0.2F;
        effect->zanba.scale.z += (steps * 0.1F);
    } else if (age > effect->life - EFFECT_ZANBA_LAST_STEPS) {
        // @hack type: past is a short rather than an int
        short past = age - effect->life + EFFECT_ZANBA_LAST_STEPS;
        float level = 1.0F - past * 0.05F;
        effect->zanba.scale.w = level * level;
        effect->zanba.scale.x = 1.0F;
    }
    effect->zanba.scale.y =
        (1.0F / effect->life) * age * effect_zanba_stretch + 1.0F;
    for (int i = 0; i < EFFECT_ZANBA_PASSES; i++) {
        Vector step;
        vector_scale(&step, &effect->zanba.pass_directions[i],
                     effect_zanba_drift);
        vector_add(&effect->zanba.pass_points[i], &effect->zanba.pass_points[i],
                   &step);
    }
}

// EFFECT_BOKU_LOW_HEALTH stores the carrier in other
void effect_boku_update(Effect *effect)
{
    switch (effect->boku_words.state) {
    case EFFECT_BOKU_BURST:
        effect_boku_burst_update(effect);
        break;
    case EFFECT_BOKU_LOW_HEALTH: {
        // @bug memory: without a carrier, other is &units[UNIT_NONE], past
        // units
#ifdef NGB_ARM64
        unsigned char record = effect->other < &units[UNITS]
                                   ? effect->other->record
                                   : unit_none_record();
        // with 16 trails the xbox reads past character_infos. keep the last
        // answer then
        if (record >= CHARACTERS) {
            break;
        }
        CharacterInfo *info = &character_infos[record];
#else
        CharacterInfo *info = &character_infos[effect->other->record];
#endif
        float health_share =
            (float)info->health_total / (float)info->health_max_total;
        // @hack spelling: each branch tests low_health before storing it. one
        // assignment of health_share < 0.25F could replace these tests
        if (health_share < 0.25F) {
            if (effect->boku_words.low_health == 0) {
                effect->boku_words.low_health = 1;
            }
        } else {
            if (effect->boku_words.low_health != 0) {
                effect->boku_words.low_health = 0;
            }
        }
        break;
    }
    default:
        effect_release(effect);
        break;
    }
}

void effect_boku_burst_update(Effect *effect)
{
    int life = effect->life;
    unsigned short age = effect->age;
    if (age > life - 5) {
        effect->boku.ground_alpha = 1.0F - (age - life + 5) * 0.2F;
    } else {
        effect->boku.ground_alpha = 1.0F;
    }
    if (age > life - 20) {
        int past = age - life + 20;
        effect->boku.unk_74 = 1.0F - past * 0.05F;
        effect->boku.pair_scale_y = 4.0F - past * 0.4F;
        effect->boku.pair_alpha = 1.0F - past * 0.1F;
        if (0.0F > effect->boku.pair_scale_y) {
            effect->boku.pair_scale_y = 0.0F;
            effect->boku.pair_alpha = 0.0F;
        }
    } else {
        effect->boku.unk_74 = 1.0F;
        effect->boku.pair_scale_y = 4.0F;
        effect->boku.pair_alpha = 1.0F;
    }
    if (age < EFFECT_BOKU_BURST_EARLY_STEPS) {
        effect->boku.early_ground_alpha = 1.0F - age * 0.05F;
    } else {
        effect->boku.early_ground_alpha = 0.0F;
    }
    if (age > life - 21) {
        effect->boku.upright_alpha = 1.0F - (age - life + 21) * (1.0F / 15.0F);
        if (0.0F > effect->boku.upright_alpha) {
            effect->boku.upright_alpha = 0.0F;
        }
    } else {
        effect->boku.upright_alpha = 1.0F;
    }
    if (age > life - 20) {
        effect->boku.wide_ground_alpha = 1.0F - (age - life + 20) * 0.2F;
        if (0.0F > effect->boku.wide_ground_alpha) {
            effect->boku.wide_ground_alpha = 0.0F;
        }
    } else {
        effect->boku.wide_ground_alpha = 1.0F;
    }
    if (age < 5) {
        effect->boku.ground_scale.z = effect->boku.ground_scale.x =
            (effect->boku.ground_scale.w * 0.2F) * age;
    }
    if (age < EFFECT_BOKU_BURST_EARLY_STEPS) {
        effect->boku.early_ground_scale.z = effect->boku.early_ground_scale.y =
            effect->boku.early_ground_scale.x =
                ((effect->boku.ground_scale.w * 0.1F) * age) * 2.2F;
    }
    if (age > 10) {
        if (age - 10 < 10) {
            effect->boku.unk_0[1] =
                (effect->boku.upright_scale * 0.1F) * (age - 10);
        } else {
            effect->boku.unk_0[1] = effect->boku.upright_scale;
        }
    } else {
        effect->boku.unk_0[1] = 0.0F;
    }
    if (age > EFFECT_BOKU_BURST_LATE_AGE) {
        effect->boku.pair_scale_z = effect->boku.pair_scale_x =
            (age - EFFECT_BOKU_BURST_LATE_AGE) * 0.06F + 1.0F;
    }
    if (age == 10) {
        short variant = EFFECT_IMPACT_FULL_FLAT;
        effect_request(EFFECT_IMPACT, effect->unit, &variant, 0);
    }
    vector_add(&effect->boku.upright_turns, &effect->boku.upright_turns,
               &effect->boku.upright_turn_steps);
}

// EFFECT_YOTO_BRIEF replaces effects_update's fade. so does EFFECT_YOTO_LASTING
// while its life is negative
void effect_yoto_update(Effect *effect)
{
    // @hack spelling: the switch lists its cases out of order
    switch (effect->yoto_words.state) {
    case EFFECT_YOTO_LASTING:
        if (effect->life < 0) {
            effect->fade = 1.0F;
        }
        break;
    case EFFECT_YOTO_BRIEF:
        effect->fade = 1.0F - (1.0F / effect->life) * effect->age;
        break;
    case EFFECT_YOTO_MOTION:
        effect_yoto_motion_update(effect);
        break;
    case EFFECT_YOTO_HOMING:
        effect_yoto_homing_update(effect);
        break;
    }
}

// @bug logic: the change of motion stops EFFECT_S_DOK_SOUND, though the start
// played EFFECT_YOTO_START_SOUND
void effect_yoto_motion_update(Effect *effect)
{
    if (effect->life < 0) {
        Unit *other = effect->other;
        if (effect->yoto_words.motion != other->motion) {
            effect->age = 0;
            effect->life = 10;
            effect->yoto_words.motion = other->motion;
            channels_stop(EFFECT_S_DOK_SOUND);
        }
    }
    effect_fade_by_age(effect);
}

// the effect homes on the player's part 0, and ends there or with its life
void effect_yoto_homing_update(Effect *effect)
{
    // @hack spelling: effect_home is written out and the ending appears twice.
    // one test of the age and of effect_home could guard a single ending
    if (effect->age >= effect->life) {
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_LET_GO, effect);
        Trail *trail = unit_trail_effect_bands_of(effect->unit, effect);
        if (trail) {
            trail_reset(trail);
        }
        effect_release(effect);
        return;
    }
    Vector toward;
    vector_subtract(&toward, &units[0].points[0], &effect->position);
    if (vector_dot_inline(&toward, &toward) > EFFECT_HOME_REACH_SQUARED) {
        if (effect->age < EFFECT_HOME_SLOW_STEPS) {
            vector_set_length(&toward, &toward, EFFECT_HOME_SLOW_STEP);
        } else {
            vector_set_length(&toward, &toward, EFFECT_HOME_STEP);
        }
        vector_add(&effect->velocity, &effect->velocity, &toward);
        vector_add(&effect->position, &effect->position, &effect->velocity);
    } else {
        unit_trail_set(EFFECT_BAND_TRAIL_OF_EFFECT, effect->unit,
                       TRAIL_SET_LET_GO, effect);
        Trail *trail = unit_trail_effect_bands_of(effect->unit, effect);
        if (trail) {
            trail_reset(trail);
        }
        effect_release(effect);
    }
}

// the scene in which EFFECT_KOKU fades, and the scene_clock it fades from
#define EFFECT_KOKU_SCENE 0x3a
#define EFFECT_KOKU_FADE_START 470
#define EFFECT_KOKU_FADE_STEPS 180

// on an ITEM_KOKU or an ITEM_E_KOKU the effect ends once no scene plays, unless
// the item is in move 3. it lasts on any other item
void effect_koku_update(Effect *effect)
{
    int playing = 0;
    if (effect->koku_words.state == 0) {
        Unit *unit = effect->unit;
        if (unit && unit->family == UNIT_ITEM) {
            unsigned short kind = unit->kind;
            if (kind != ITEM_KOKU && kind != ITEM_E_KOKU) {
                return;
            }
            playing = scene_is_playing();
            if (!playing && unit->move == 3) {
                return;
            }
        }
    }
    if (!playing) {
        effect_release(effect);
        return;
    }
    if (scene_current == EFFECT_KOKU_SCENE) {
        unsigned int now = scene_clock;
        if (now <= EFFECT_KOKU_FADE_START) {
            effect->fade = 1.0F;
        } else if (now <= EFFECT_KOKU_FADE_START + EFFECT_KOKU_FADE_STEPS) {
            effect->fade = 1.0F - (int)(now - EFFECT_KOKU_FADE_START) *
                                      (1.0F / EFFECT_KOKU_FADE_STEPS);
        } else {
            effect->fade = 0.0F;
        }
    }
}

void effect_fu_syuri_update(Effect *effect)
{
    if (effect->fu_syuri_words.state != 0) {
        effect_release(effect);
    } else {
        effect_fu_syuri_sparks_update(effect);
    }
}

#define EFFECT_FU_SYURI_SOUND 0x31
// the steps between EFFECT_FU_SYURI's sounds
#define EFFECT_FU_SYURI_SOUND_STEPS 9
#define EFFECT_FU_SYURI_LIGHT_STEPS 6000

// in moves 8 and 9, place the effect once at the intersection of the item z
// axis with the stage, or at the item on a miss. both throw sparks. a hit on
// any but the six surfaces below places nothing, and the next step probes again
void effect_fu_syuri_sparks_update(Effect *effect)
{
    Vector spread;
    Vector cone;
    Vector scaled;
    PointLight light;
    Particle particle;
    Unit *unit = effect->unit;
    if ((unit->move == 4 && unit->move_before != 4) ||
        (unit->move == 6 && unit->move_before != 6)) {
        unit_trail_set(EFFECT_RIBBON_TRAIL, unit, TRAIL_SET_HOLD, 0);
    } else if ((unit->move == 12 && unit->move_before != 12) ||
               (unit->move == 1 && unit->move_before != 1)) {
        unit_trail_set(EFFECT_RIBBON_TRAIL, unit, TRAIL_SET_LET_GO, 0);
    }
    unsigned short move = effect->unit->move;
    if (move != 8 && move != 9) {
        if (effect->light >= 0) {
            effect_light_release(effect->light);
            effect->light = EFFECT_LIGHT_NO_INDEX;
        }
        effect->fu_syuri_words.placed = 0;
        return;
    }
    // nothing reads the scaled colour, but its random_fraction steps rand
    vector_scale(&scaled, &effect->color, random_fraction());
    light.position[0] = effect->unit->position[0];
    light.position[1] = effect->unit->position[1];
    light.position[2] = effect->unit->position[2];
    light.color[0] = effect->color.x;
    light.color[1] = effect->color.y;
    light.color[2] = effect->color.z;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.15F;
    light.attenuation[2] = 0.05F;
    light.group = 1;
    light.priority = 1;
    light.range = 2.0F;
    if (effect->fu_syuri_words.placed) {
        effect_light_set(effect->light, &light);
        if (effect->age % effect->fu_syuri_words.sound_period == 0) {
            effect_sound(EFFECT_BLADE_SPARKS, EFFECT_FU_SYURI_SOUND,
                         &effect->unit->positions[0], effect->unit - units,
                         effect->fu_syuri_words.surface);
        }
    } else {
        Vector way;
        vector_set_length(&way, (Vector *)&effect->unit->matrices[0].m[8],
                          1.0F);
        Vector ahead;
        floats3_add(&ahead.x, effect->unit->position, &way.x);
        vector_scale(&way, &way, -1.0F);
        Vector behind;
        floats3_add(&behind.x, effect->unit->position, &way.x);
        Vector point;
        Vector normal;
        float distance;
        unsigned short surface;
        if (probe_segment(0, &behind.x, &ahead.x, &point, &normal, &distance,
                          &surface)) {
            unsigned short kind = SURFACE_MESH_KIND_OF(surface);
            if (kind != 0 && kind != 0xa && kind != 3 && kind != 9 &&
                kind != 0xe && kind != 7) {
                return;
            }
            effect->fu_syuri_words.surface = surface;
            vector_copy3(&effect->fu_syuri.surface_normal, &normal);
            vector_copy3(&effect->position, &point);
            vector_set_length(&effect->fu_syuri.throw_direction, &normal, 1.0F);
            effect_sound(EFFECT_BLADE_SPARKS, EFFECT_FU_SYURI_SOUND,
                         &effect->unit->positions[0], effect->unit - units,
                         surface);
        } else {
            floats3_copy(&effect->position.x, effect->unit->position);
            vector_copy3(&effect->fu_syuri.throw_direction, &way);
        }
        effect->fu_syuri_words.placed = 1;
        effect->fu_syuri_words.sound_period = EFFECT_FU_SYURI_SOUND_STEPS;
        effect->light = effect_light_take(&light, EFFECT_FU_SYURI_LIGHT_STEPS);
    }
    particle_reset(&particle);
    particle.position.x = effect->position.x;
    particle.position.y = effect->position.y;
    particle.position.z = effect->position.z;
    particle.kind = EFFECT_WEAPON_SPARKS;
    floats4_set(&spread.x, 1.0F, 1.0F, 1.0F, 1.0F);
    particle.life = 20;
    particle.color = color_pack(effect_colors[2]);
    particle.fall = 1.2F;
    particle.trail_count = 4;
    particle.bounce = 0.0F;
    particle.model = weapon_spark_strips->model;
    particle.meshes = weapon_spark_strips->meshes;
    for (int i = 0; i < particle.trail_count; i++) {
        vector_copy3(&particle.trail[i], &particle.position);
    }
    for (int i = 0; i < 5; i++) {
        vector_random_cone(&cone, &effect->fu_syuri.throw_direction, 1.0F,
                           TURN_RADIANS / 8);
        vector_scale(&particle.velocity, &cone, 0.1F);
        particle_emit(weapon_spark_strips, &particle, &spread.x);
    }
    particle.fall = 0.8F;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.kind = EFFECT_FU_SYURI;
    particle.life = 18;
    particle.color = OPAQUE_WHITE;
    particle.bounce = 0.0F;
    float size = random_fraction() * 0.6F;
    size += 0.6F;
    floats4_set(&particle.size.x, size, size, size, 0.0F);
    particle.mesh = 0x29;
    particle.meshes = 0;
    vector_scale(&spread, &particle.velocity, 10.0F);
    particle_emit(fade_particles, &particle, &spread.x);
}

void effect_katana_overlay_update(Effect *effect)
{
    if (effect->unit->alpha < FADED_ALPHA && !unit_undefeated(effect->unit)) {
        // @bug logic: the release falls through to a write of the freed
        // effect's fade. the age is now 0. effect_start resets the fade
        // before reuse
        effect_release(effect);
    }
    unsigned short age = effect->age;
    if (effect->life < 0) {
        float alpha;
        if (age < 75) {
            alpha = age * 0.013333334F;
        } else {
            alpha = 1.0F;
        }
        effect->fade = alpha;
        if (age > 20 && age < 70) {
            effect->katana_overlay.mesh_scale.x += 0.01F;
            effect->katana_overlay.mesh_scale.y += 0.01F;
        }
    } else if (age < 20) {
        effect->fade = 1.0F - age * 0.05F;
    }
}

// variant holds the carrier's motion at the start. once that changes, a flail's
// effect ends at once, and any other's fades out over 20 steps
void effect_weapon_overlay_update(Effect *effect)
{
    ModelNode *nodes[10];
    ModelNode **found;
    // @hack redundant: 36 bytes nothing reads or writes
    char unused[36];
    Unit *unit = effect->unit;
    if (unit->carrier != UNIT_NONE &&
        effect->variant != EFFECT_WEAPON_OVERLAY_ENDING &&
        effect->other->motion != effect->variant) {
        unsigned short kind = unit->kind;
        if (kind == ITEM_FLAIL || kind == ITEM_E_FLAIL ||
            kind == ITEM_E_FLAIL2) {
            particle_lists_remove_unit(unit);
            effect_release(effect);
        } else {
            effect->age = 0;
            effect->life = 20;
            effect->variant = EFFECT_WEAPON_OVERLAY_ENDING;
            particle_lists_remove_unit(unit);
        }
        // @bug logic: on a flail the release clears effect->unit. the request
        // then leaves the item's effect of kind EFFECT_POINT_LIGHT running
        effect_request(EFFECT_POINT_LIGHT, effect->unit, 0, 0);
        return;
    }
    int count;
    switch (unit->kind) {
    case ITEM_YOTO:
    case ITEM_E_YOTO:
    case ITEM_YOTO_1:
    case ITEM_YOTO_3:
        nodes[0] = model_node_find(effect->model, 3);
        count = 1;
        effect->frame = 3;
        break;
    // @hack redundant: here and at ITEM_KOKU, the case repeats the body above.
    // both labels could share one body
    case ITEM_DO_SW:
        nodes[0] = model_node_find(effect->model, 3);
        count = 1;
        effect->frame = 3;
        break;
    case ITEM_S_SPR:
        nodes[0] = model_node_find(effect->model, 2);
        count = 1;
        effect->frame = 2;
        break;
    case ITEM_KATANA:
    case ITEM_ZANBA:
    case ITEM_SKATA:
    case ITEM_BOKU:
    case ITEM_SABER:
    case ITEM_BOKUX:
    case ITEM_SSABE:
    case ITEM_E_KATA:
    case ITEM_E_ZANBA:
    case ITEM_E_SKATA:
    case ITEM_E_BOKU:
    case ITEM_E_SABER:
    case ITEM_E_BOKUX:
    case ITEM_E_SSABE:
    case ITEM_E_ZANBA2:
    case ITEM_E_ZANBA3:
        effect->frame = 0;
        count = 0;
        if (effect->age == 1 &&
            effect->variant != EFFECT_WEAPON_OVERLAY_ENDING) {
            effect_weapon_overlay_emit(unit);
        }
        break;
    case ITEM_KOKU:
    case ITEM_E_KOKU:
        effect->frame = 0;
        count = 0;
        if (effect->age == 1 &&
            effect->variant != EFFECT_WEAPON_OVERLAY_ENDING) {
            effect_weapon_overlay_emit(unit);
        }
        break;
    case ITEM_HAMMER:
    case ITEM_E_HAMMER:
    case ITEM_E_HAMMER2:
        effect->frame = 0xd;
        count = 0;
        if (effect->age == 1 &&
            effect->variant != EFFECT_WEAPON_OVERLAY_ENDING) {
            effect_weapon_overlay_emit(unit);
        }
        break;
    case ITEM_NCHAK:
    case ITEM_E_NCHAK:
        nodes[0] = model_node_find(effect->model, 8);
        count = 1;
        effect->frame = 8;
        break;
    case ITEM_FLAIL:
    case ITEM_E_FLAIL:
    case ITEM_E_FLAIL2:
        nodes[0] = model_node_find(effect->model, 9);
        nodes[1] = model_node_find(effect->model, 10);
        count = 2;
        effect->frame = 9;
        break;
    case ITEM_ROD:
    case ITEM_ROD2:
    case ITEM_ROD3:
    case ITEM_E_ROD:
    case ITEM_E_ROD2:
    case ITEM_E_ROD3:
        count = 0;
        effect->frame = 0xa;
        break;
    default:
        effect_release(effect);
        return;
    }
    if (effect->other->alpha < FADED_ALPHA && !unit_undefeated(effect->other)) {
        effect_release(effect);
        return;
    }
    found = nodes;
    for (int i = 0; i < count; i++, found++) {
        ModelNode *node = *found;
        // @bug memory: a missing mesh leaves a null node in the array. the
        // update reads animations through it
        if (node->animations) {
            texture_animations_tick(node->animations);
        }
        texture_animations_queue(&node->states, node->animations);
    }
    if (effect->life < 0) {
        unsigned short age = effect->age;
        float alpha;
        if (age < 75) {
            alpha = age * 0.013333334F;
        } else {
            alpha = 1.0F;
        }
        effect->fade = alpha;
        unsigned short kind = effect->unit->kind;
        if (kind != ITEM_ZANBA && kind != ITEM_E_ZANBA &&
            kind != ITEM_E_ZANBA2 && kind != ITEM_E_ZANBA3 && age > 20 &&
            age < 70) {
            effect->weapon_overlay.scale.x += 0.01F;
            effect->weapon_overlay.scale.y += 0.01F;
        }
    } else {
        unsigned short age = effect->age;
        if (age < 20) {
            effect->fade = 1.0F - age * 0.05F;
        }
    }
}

// variant is EFFECT_DA_RAIL_NONE until an ITEM_DA_RAIL is found, and then the
// index of its unit. the effect ends once that unit is gone
void effect_da_rail_update(Effect *effect)
{
    int i;
    for (i = 0; i < 2; i++) {
        effect->da_rail.turns[i].x += effect->da_rail.turns[i].w;
        effect->da_rail.turns[i].y += effect->da_rail.turns[i].w;
        effect->da_rail.turns[i].z += effect->da_rail.turns[i].w;
    }
    if (effect->variant == EFFECT_DA_RAIL_NONE) {
        for (i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_ITEM && units[i].kind == ITEM_DA_RAIL) {
                effect->variant = i;
                vector_copy3(&effect->da_rail.rail_position,
                             &units[effect->variant].positions[0]);
            }
        }
        if (effect->life < 0 &&
            effect->da_rail_words.start_motion != effect->unit->motion) {
            short data = 0;
            effect_request(EFFECT_DA_RAIL, effect->unit, &data, 0);
        }
    } else if (units[effect->variant].family != UNIT_NO_FAMILY) {
        effect->da_rail.rail_position.x = units[effect->variant].position[0];
        effect->da_rail.rail_position.y = units[effect->variant].position[1];
        effect->da_rail.rail_position.z = units[effect->variant].position[2];
    } else {
        effect_release(effect);
    }
}

// the 20-step fade begins as the ITEM_DA_STAMP disappears or enters move 2
void effect_da_stamp_update(Effect *effect)
{
    if (effect->da_stamp_words.fade_age == 0) {
        Unit *other = effect->other;
        if (other->family != UNIT_ITEM || other->kind != ITEM_DA_STAMP ||
            unit_begins_move(other, 2)) {
            effect->da_stamp_words.fade_age = effect->age;
        }
    }
    unsigned short age = effect->age;
    if (age < 71) {
        if (age > GROWTH_STEPS) {
            int past = age - GROWTH_STEPS;
            effect->da_stamp.first_scale.x = effect->da_stamp.first_scale.z =
                past * 0.4F + 5.0F;
            effect->da_stamp.first_scale.w = 1.0F - past * 0.2F;
            LEVEL_CLAMP(effect->da_stamp.first_scale.w);
        } else {
            effect->da_stamp.first_scale.x = effect->da_stamp.first_scale.z =
                growth_lerp(0.74F, 5.0F, age);
            effect->da_stamp.first_scale.w = 1.0F;
        }
        if (age > effect_growth_delay) {
            int past = age - effect_growth_delay;
            if (past > GROWTH_STEPS) {
                past -= GROWTH_STEPS;
                effect->da_stamp.second_scale.x =
                    effect->da_stamp.second_scale.z = past * 0.4F + 5.0F;
                effect->da_stamp.second_scale.w = 1.0F - past * 0.2F;
                LEVEL_CLAMP(effect->da_stamp.second_scale.w);
            } else {
                effect->da_stamp.second_scale.x =
                    effect->da_stamp.second_scale.z =
                        growth_lerp(0.75F, 5.0F, past);
                effect->da_stamp.second_scale.w = 1.0F;
            }
        } else {
            effect->da_stamp.second_scale.w = 0.0F;
        }
        if (age > GROWTH_STEPS) {
            int past = age - GROWTH_STEPS;
            effect->da_stamp.tall_scale.x = effect->da_stamp.tall_scale.z =
                past * (4.0F / 15.0F) + 8.0F;
            effect->da_stamp.tall_scale.y = past * (2.0F / 15.0F) + 5.0F;
            effect->da_stamp.tall_scale.w = 1.0F - past * (1.0F / 15.0F);
            LEVEL_CLAMP(effect->da_stamp.tall_scale.w);
        } else {
            effect->da_stamp.tall_scale.x = effect->da_stamp.tall_scale.z =
                growth_lerp(0.5F, 8.0F, age);
            effect->da_stamp.tall_scale.y = growth_lerp(0.25F, 5.0F, age);
            effect->da_stamp.tall_scale.w = 1.0F;
            effect->da_stamp.unk_50.y = growth_lerp(0.1F, -1.0F, age);
        }
        if (age < 35) {
            effect_da_stamp_emit(effect->unit, age,
                                 &effect->da_stamp.tall_scale.x);
        }
    }
    if (effect->age < 5) {
        effect->da_stamp.facing_scale.w = effect->age * 0.2F;
        LEVEL_CLAMP(effect->da_stamp.facing_scale.w);
        effect->da_stamp.facing_scale.x = effect->da_stamp.facing_scale.w;
        effect->da_stamp.facing_scale.y = effect->da_stamp.facing_scale.w;
        effect->da_stamp.facing_scale.z = effect->da_stamp.facing_scale.w;
    }
    unsigned short ending = effect->da_stamp_words.fade_age;
    if (ending) {
        int past = effect->age - ending;
        if (past >= 20) {
            effect_release(effect);
            return;
        }
        effect->da_stamp.facing_scale.w = 1.0F - past * 0.05F;
        LEVEL_CLAMP(effect->da_stamp.facing_scale.w);
    }
}

void effect_daina_hit_update(Effect *effect)
{
    if (effect->age < effect->daina_hit_words.burst_end_age &&
        effect->age % 6 == 0) {
        effect_daina_hit_emit_burst(effect->unit, effect->model);
    }
    if (effect->age < effect->daina_hit_words.scatter_end_age) {
        effect_daina_hit_emit_scatter(effect->unit, effect->model);
    }
    if (effect->age > effect->daina_hit_words.shapes_start_age) {
        effect_daina_hit_emit_shapes(effect->unit, effect->model);
    }
}

void effect_d1_update(Effect *effect)
{
    unsigned short motion = effect->unit->motion;
    if (motion != 0x258 && motion != 0x259 && motion != 0x25a) {
        effect_release(effect);
        return;
    }
    for (int i = 0; i < EFFECT_D1_MESHES; i++) {
        effect->kind_d1.meshes[i].alpha = random_fraction();
        if (effect->kind_d1_words.steps_left[i]-- <= 0) {
            effect->kind_d1.meshes[i].height = random_fraction() * 0.4F + 0.8F;
            effect->kind_d1.meshes[i].turn = random_fraction() * TURN_RADIANS;
            effect->kind_d1_words.steps_left[i] = rand() % 20 + 20;
        }
    }
}

#define EFFECT_KAGE_GLOW_ENDING_STEPS 60

// the glow needs a water record. when unit_undefeated fails, ending_steps in
// that record counts down the remaining glow. all past_points start on part 1
// and begin trailing it once effects_queued_late is set
void effect_kage_glow_update(Effect *effect)
{
    EffectUnitInWaterRecord *record =
        (EffectUnitInWaterRecord *)unit_effect_record(effect->unit,
                                                      EFFECT_UNIT_IN_WATER);
    if (!record) {
        effect_release(effect);
        return;
    }
    // @hack redundant: toward worked out, though nothing reads it
    Vector toward;
    vector_subtract(&toward, &camera.position, &camera.target);
    vector_set_length(&toward, &toward, 0.25F);
    vector_copy3(&effect->position, &effect->unit->points[1]);
    if (effects_queued_late) {
        for (int i = EFFECT_PAST_POINTS - 1; i > 0; i--) {
            vector_copy3(&effect->kage_glow.past_points[i],
                         &effect->kage_glow.past_points[i - 1]);
        }
        vector_copy3(&effect->kage_glow.past_points[0],
                     &effect->unit->points[1]);
    } else {
        // @hack redundant: position takes the same point a second time
        vector_copy3(&effect->position, &effect->unit->points[1]);
        for (int i = 0; i < EFFECT_PAST_POINTS; i++) {
            vector_copy3(&effect->kage_glow.past_points[i], &effect->position);
        }
    }
    short count = record->ending_steps;
    if (count == EFFECT_UNIT_IN_WATER_ENDING_UNSET || count > 0) {
        if (!unit_undefeated(effect->unit)) {
            if (count < 0) {
                record->ending_steps = EFFECT_KAGE_GLOW_ENDING_STEPS;
            } else {
                record->ending_steps = count - 1;
            }
            return;
        }
    }
    if (count == 0 && !unit_undefeated(effect->unit)) {
        effect_release(effect);
    }
}

// the newest entry in past_points trails the effect by one step
void effect_syuri_copies_update(Effect *effect)
{
    Unit *unit = effect->unit;
    if (!unit_trail(unit, TRAIL_RIBBON)) {
        effect_release(effect);
        return;
    }
    for (int i = EFFECT_PAST_POINTS - 1; i > 0; i--) {
        vector_copy3(&effect->syuri_copies.past_points[i],
                     &effect->syuri_copies.past_points[i - 1]);
    }
    vector_copy3(&effect->syuri_copies.past_points[0], &effect->position);
    vector_copy3(&effect->position, &effect->unit->positions[0]);
}

void effect_3b_update(Effect *effect)
{
    effect->at_end = EFFECT_HOLD_AT_END;
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &effect->unit->matrices[0]);
    vector_copy((Vector *)&matrix.m[12], &effect->unit->positions[0]);
    matrix_product(&matrix,
                   &effect->unit->matrices[UNIT_OWN_MATRICES + EFFECT_3B_PART],
                   &matrix);
    vector_copy((Vector *)&matrix.m[12], &effect->unit->points[EFFECT_3B_PART]);
    matrix_transform_point(&matrix, &effect->position.x,
                           &effect->kind_3b.part_offset.x);
}

// the size EFFECT_ARROW_STREAK's effect grows to
#define EFFECT_ARROW_STREAK_MOST_SIZE 16.0F

#define EFFECT_ARROW_STREAK_SARW_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_SGUN, 4)

// the effect stands along part 0's negative z, further out as size grows. on an
// ITEM_ARW10 it stays 0.64 out
void effect_arrow_streak_update(Effect *effect)
{
    Vector reach = {0.0F, 0.0F, -0.64F, 1.0F};
    // @hack redundant: reach can replace base_reach for ITEM_ARW10
    Vector base_reach = {0.0F, 0.0F, -0.64F, 1.0F};
    Unit *unit = effect->unit;
    // @hack spelling: here and in the test below, the move checks spell out
    // what unit_begins_move tests
    if ((unit->move == 2 && unit->move_before != 2) ||
        (unit->move == 7 && unit->move_before != 7)) {
        if (unit->kind == ITEM_ARW03 || unit->kind == ITEM_E_ARW03) {
            effect_start(EFFECT_ARW03_BLAST, unit, 0, 1);
        }
        effect_release(effect);
        return;
    }
    if ((unit->move == 4 && unit->move_before != 4) ||
        (unit->move == 5 && unit->move_before != 5) ||
        (unit->move == 6 && unit->move_before != 6) ||
        (unit->move == 0xf && unit->move_before != 0xf)) {
        unsigned char volume = volume_kind(unit->position);
        // @hack spelling: here and below, the unit is read through
        // effect->unit. the local unit could serve until the release in move 5
        if (volume == VOLUME_WATER || volume == VOLUME_SPLASH) {
            if (effect->unit->kind == ITEM_SARW) {
                // @hack redundant: here and below, starting EFFECT_ARROW_HIT
                // never reads data. the calls could pass 0
                int data = 0x5f;
                effect_start(EFFECT_ARROW_HIT, effect->unit, &data, 0);
            } else if (effect->unit->kind == ITEM_ARW03 ||
                       effect->unit->kind == ITEM_E_ARW03) {
                effect_start(EFFECT_ARW03_BLAST, effect->unit, 0, 1);
            }
        } else if (effect->unit->kind == ITEM_ARW03 ||
                   effect->unit->kind == ITEM_E_ARW03) {
            effect_start(EFFECT_ARW03_BLAST, effect->unit, 0, 1);
        } else {
            int data = 0x5f;
            effect_start(EFFECT_ARROW_HIT, effect->unit, &data, 0);
            effect_emit(EFFECT_ARROW_HIT, effect->unit, 0);
            if (effect->unit->kind == ITEM_SARW) {
                effect_sound(EFFECT_ARROW_HIT, EFFECT_ARROW_STREAK_SARW_SOUND,
                             &effect->unit->positions[0], effect->unit - units,
                             0);
            }
        }
        effect_release(effect);
        return;
    }
    Vector placed;
    if (unit->kind != ITEM_ARW10) {
        effect->size += 0.4F;
        if (effect->size > EFFECT_ARROW_STREAK_MOST_SIZE) {
            effect->size = EFFECT_ARROW_STREAK_MOST_SIZE;
        }
        vector_scale(&placed, &reach,
                     (1.0F - 1.0F / effect->size) * effect->size);
    } else {
        effect->size += 0.4F;
        if (effect->size > EFFECT_ARROW_STREAK_MOST_SIZE) {
            effect->size = EFFECT_ARROW_STREAK_MOST_SIZE;
        }
        vector_scale(&placed, &base_reach, 1.0F);
    }
    matrix_copy_inline(&matrix_current, &effect->unit->matrices[0]);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Matrix matrix;
    matrix_copy_inline(&matrix, &matrix_current);
    floats4_transform(&effect->position.x, &placed.x, &matrix);
    effect->position.x += effect->unit->position[0];
    effect->position.y += effect->unit->position[1];
    effect->position.z += effect->unit->position[2];
    unsigned char first;
    unsigned char last;
#ifdef NGB_ARM64
    // no case takes ITEM_ARW00. the xbox value is unknown, so choose the mesh
    // that most arrows have
    first = last = 2;
#endif
    switch (effect->unit->kind) {
    case ITEM_ARW01:
    case ITEM_ARW02:
    case ITEM_ARW03:
    case ITEM_E_ARW03:
        first = 2;
        last = 2;
        break;
    // @hack redundant: here and at ITEM_ARW11, the body matches the first case.
    // merging the labels removes the copy
    case ITEM_ARW10:
        first = 2;
        last = 2;
        break;
    case ITEM_SARW:
        first = 2;
        last = 2;
        if (units[0].move_class == MOVE_CLASS_UNDERWATER &&
            effect->unit->move == 1 && effect->age > 3) {
            Particle particle;
            particle_reset(&particle);
            particle.kind = EFFECT_SARW_BUBBLE;
            particle.unit = effect->other;
            particle.trail_count = 1;
            particle.wave_way = PARTICLE_WAVE_UNDRAGGED;
            Vector step;
            step.x =
                effect->unit->position_before[0] - effect->unit->position[0];
            step.y =
                effect->unit->position_before[1] - effect->unit->position[1];
            step.z =
                effect->unit->position_before[2] - effect->unit->position[2];
            particle.velocity.x = 0.0F;
            particle.velocity.y = 0.0F;
            particle.velocity.z = 0.0F;
            particle.velocity.w = 0.0F;
            vector_scale(&step, &step, 0.1F);
            const float *from = effect->unit->position;
            Vector at;
            at.x = from[0];
            at.y = from[1];
            at.z = from[2];
            for (int i = 0; i < 8; i++) {
                particle.position.x = at.x;
                particle.position.y = at.y;
                particle.position.z = at.z;
                effect_arrow_streak_emit(&particle);
                at.x += step.x;
                at.y += step.y;
                at.z += step.z;
            }
        }
        if (effect->unit->move == 5) {
            int data = 0x5f;
            // @hack redundant: here and below, effect_release does this too
            effect_light_release(effect->light);
            effect_release(effect);
            // @bug logic: the release has made effect->unit null, so
            // effect_start starts no effect of kind EFFECT_ARROW_HIT
            effect_start(EFFECT_ARROW_HIT, effect->unit, &data, 0);
            return;
        }
        if (effect->unit->move == 0xe) {
            effect_light_release(effect->light);
            effect_release(effect);
            return;
        }
        break;
    case ITEM_ARW11:
        first = 2;
        last = 2;
        break;
    }
    // @bug uninitialized: startup accepts kinds missing from the switch. the
    // frame test then reads an unset last mesh and can select an unset first
    // mesh
    if (effect->age > 0 && rand() % 4 == 0) {
        if (++effect->frame > last) {
            effect->frame = first;
        }
    }
    if (scene_is_playing()) {
        return;
    }
    int past_life = effect->age - effect->life;
    float level = past_life / (past_life - 1.0F);
    PointLight light;
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.15F;
    light.attenuation[2] = 0.05F;
    light.range = 4.0F;
    light.priority = 0;
    light.position[0] = effect->unit->position[0];
    light.position[1] = effect->unit->position[1];
    light.position[2] = effect->unit->position[2];
    light.color[0] = level * 1.4F;
    light.color[1] = level * 1.4F;
    light.color[2] = level * 1.8F;
    light.group = 1;
    effect_light_set(effect->light, &light);
}

// the loads, in percent, below which the update picks the short life
#define EFFECT_ARW03_BLAST_SHORT_CPU_LOAD 95.0F
#define EFFECT_ARW03_BLAST_SHORT_GPU_LOAD 80.0F
// load percentage at which drift emission stops
#define EFFECT_ARW03_BLAST_FULL_LOAD 95.0F

void effect_arw03_blast_update(Effect *effect)
{
    // @bug logic: the test is the wrong way round. it cuts a blast short once
    // both loads are low, and lets it run on while either is high
    if (system_state.cpu_load < EFFECT_ARW03_BLAST_SHORT_CPU_LOAD &&
        system_state.gpu_load < EFFECT_ARW03_BLAST_SHORT_GPU_LOAD) {
        effect->life = EFFECT_ARW03_BLAST_SHORT_LIFE;
        effect->arw03_blast_words.burst_end_age =
            EFFECT_ARW03_BLAST_SHORT_BURST_END_AGE;
    }
    if (effect->age < effect->arw03_blast_words.burst_end_age &&
        effect->age % 4 == 0) {
        effect_arw03_blast_emit_burst(effect->unit, effect->model,
                                      effect->arw03_blast.particle_scale);
    }
    if (effect->age < effect->arw03_blast_words.scatter_end_age) {
        effect_arw03_blast_emit_scatter(effect->unit, effect->model,
                                        effect->arw03_blast.particle_scale);
    }
    if (effect->age > effect->arw03_blast_words.drift_start_age &&
        effect->age % 2 == 0 &&
        system_state.cpu_load < EFFECT_ARW03_BLAST_FULL_LOAD &&
        system_state.gpu_load < EFFECT_ARW03_BLAST_FULL_LOAD) {
        effect_arw03_blast_emit_drift(effect->unit, effect->model,
                                      effect->arw03_blast.particle_scale);
    }
}

void effect_gunshot_update(Effect *effect)
{
    if (!effect->model) {
        effect_release(effect);
        return;
    }
    float share = (1.0F / effect->life) * effect->age;
    float height = (random_fraction() * 0.2F + share * 0.1F + 0.3F) * 0.9F;
    // @hack spelling: the next loop keeps i from this one-pass loop. point_set
    // and a loop from 1 could be used instead
    int i;
    for (i = 0; i < 1; i++) {
        point_set(&effect->vectors[i], 0.3F, 0.3F, height);
    }
    share *= 0.2F;
    float side = share + 0.3F;
    for (; i < 5; i++) {
        point_set(&effect->vectors[i], side, side,
                  random_fraction() * 0.2F + share + 0.5F);
        vector_scale(&effect->vectors[i], &effect->vectors[i], 0.5F);
    }
}

// variant is the age at which the wait ends. from then on the glow starts again
// at random, with a new wait
void effect_stick_glow_update(Effect *effect)
{
    Unit *unit = effect->unit;
    if (unit->alpha < FADED_ALPHA && !unit_undefeated(effect->other)) {
        effect_release(effect);
        return;
    }
    if (unit->kind == ITEM_M_STICK) {
        effect->variant = 60;
        return;
    }
    unsigned short wait = effect->variant;
    if (wait <= 0) {
        if (rand() % 10 == 0) {
            effect->variant = rand() % 15;
            effect->frame = effect_meshes[effect->kind].first;
            effect->age = 0;
        }
    } else if (effect->age > wait) {
        effect->variant = 0;
    }
}

#define EFFECT_FURAU_ICE_STAND_GROW_SOUND                                      \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_FURAU, 0xf)
#define EFFECT_FURAU_ICE_STAND_END_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_FURAU, 0xa)

void effect_furau_ice_stand_update(Effect *effect)
{
    short meshes[6] = {0x54, 0x55, 0x56, 0x57, 0x52, 0x58};
    Particle particle;
    if (unit_begins_move(effect->unit, 6)) {
        effect->furau_ice_words.last_move = 6;
        effect->age = 0;
    }
    if (unit_begins_move(effect->unit, 2)) {
        effect->furau_ice_words.last_move = 2;
        effect->age = 0;
        effect_sound(EFFECT_FURAU_ICE, EFFECT_FURAU_ICE_STAND_GROW_SOUND,
                     &effect->position, effect->unit - units, 0);
    }
    if (unit_begins_move(effect->unit, 3)) {
        // @hack redundant: last_move, which is stored again below
        effect->furau_ice_words.last_move = 3;
        particle_reset(&particle);
        particle.position.x = effect->position.x;
        particle.position.y = effect->position.y;
        particle.position.z = effect->position.z;
        particle.unit = effect->unit;
        particle.tied_to_unit = 0;
        particle.model = effect->model;
        particle.trail_count = 20;
        particle.kind = EFFECT_FURAU_ICE;
        effect_furau_ice_emit_circle(&particle);
        effect_sound(EFFECT_FURAU_ICE, EFFECT_FURAU_ICE_STAND_END_SOUND,
                     &effect->position, effect->unit - units, 0);
        effect->furau_ice_words.last_move = 3;
        effect->age = 0;
    }
    // @bug logic: one guard serves all carriers. if two models update in
    // this variant in one step, the second misses its animated textures
    if (!effect_furau_ice_stand_animated) {
        for (int i = 0; i < 6; i++) {
            ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
            // @bug memory: a missing mesh leaves node null. the update reads
            // animations through it
            if (node->animations) {
                texture_animations_tick(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        effect_furau_ice_stand_animated = 1;
    }
    effect->furau_ice.mesh_turns.x += TURN_RADIANS / 128;
    effect->furau_ice.mesh_turns.y += TURN_RADIANS / 128;
    effect->furau_ice.mesh_turns.z += TURN_RADIANS / 128;
    effect->furau_ice.mesh_turns.w += TURN_RADIANS / 128;
    switch (effect->furau_ice_words.last_move) {
    case 2:
        effect->fade = 1.0F;
        break;
    case 3:
        effect->fade = 1.0F - effect->age * 0.1F;
        break;
    case 6:
        if (effect->age < 10) {
            effect->fade = effect->age * 0.1F;
        }
        break;
    }
    if (effect->age % 4 == 0) {
        particle_reset(&particle);
        particle.position.x = effect->position.x;
        particle.position.y = effect->position.y;
        particle.position.z = effect->position.z;
        particle.unit = effect->unit;
        particle.tied_to_unit = 0;
        particle.model = effect->model;
        particle.trail_count = 2;
        particle.kind = EFFECT_FURAU_ICE;
        effect_furau_ice_emit_scatter(&particle);
    }
    if (effect->furau_ice_words.last_move == 2 ||
        effect->furau_ice_words.last_move == 3) {
        float alpha = 1.0F;
        switch (effect->furau_ice_words.last_move) {
        case 3:
            alpha = (1.0F - effect->age * 0.2F) * 0.6F;
            break;
        case 2:
            if (effect->age < 3) {
                float rate = (random_fraction() * 0.3F + 0.6F) * (1.0F / 3.0F);
                float base = effect->furau_ice.mesh_scale.w;
                float size = rate * effect->age + base;
                vector_set(&effect->furau_ice.mesh_scale, size, size * 1.8F,
                           size, base);
            }
            alpha = 0.6F;
            break;
        }
        LEVEL_CLAMP(alpha);
        effect->furau_ice.grown_mesh_alpha = alpha;
    }
}

void effect_furau_ice_piece_update(Effect *effect)
{
    // @bug logic: one guard serves all carriers. a second model in the same
    // step misses the texture animation of mesh 0x50
    if (!effect_furau_ice_piece_animated) {
        ModelNode *node = model_node_find_inline(effect->model, 0x50);
        // @bug memory: without mesh 0x50 this reads animations through null
        if (node->animations) {
            texture_animations_tick(node->animations);
        }
        texture_animations_queue(&node->states, node->animations);
        effect_furau_ice_piece_animated = 1;
    }
    float alpha = 1.0F;
    if (effect->age > 10) {
        alpha = 1.0F - (1.0F / (effect->life - 10)) * (effect->age - 10);
    }
    effect->fade = alpha;
    if (effect->age == 4) {
        Particle particle;
        particle_reset(&particle);
        particle.position.x = effect->position.x;
        particle.position.y = effect->position.y;
        particle.position.z = effect->position.z;
        particle.unit = effect->unit;
        particle.tied_to_unit = 0;
        particle.model = effect->model;
        particle.trail_count = 5;
        particle.kind = EFFECT_FURAU_ICE;
        effect_furau_ice_emit_raised(&particle);
    }
}

#define EFFECT_FURAU_ICE_TRAIL_END_SOUND                                       \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_FURAU, 0xb)

void effect_furau_ice_trail_update(Effect *effect)
{
    if (effect->age % 3 == 0) {
        int data = EFFECT_FURAU_ICE_PIECE;
        effect_start(EFFECT_FURAU_ICE, effect->unit, &data, 1);
    }
    if (effect->age == 1) {
        effect_sound(EFFECT_FURAU_ICE, EFFECT_FURAU_ICE_TRAIL_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
    }
    if (unit_begins_move(effect->unit, 3)) {
        channels_stop(EFFECT_FURAU_ICE_TRAIL_SOUND);
        effect_sound(EFFECT_FURAU_ICE, EFFECT_FURAU_ICE_TRAIL_END_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
    }
}

// the age from which the tail and the first of late_scales grow, and the age
// from which the second does
#define EFFECT_BONE_TAIL_GROWN_FROM 60
#define EFFECT_BONE_TAIL_SECOND_GROWN_FROM 65
#define EFFECT_BONE_TAIL_GROW_SOUND                                            \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_KASEK, 0x10)

void effect_bone_tail_update(Effect *effect)
{
    // @hack spelling: the code rereads effect->age before the second and third
    // blocks and for steps inside each. one read into age could serve them all
    int age = effect->age;
    if (age > EFFECT_BONE_TAIL_GROWN_FROM) {
        vector_set(&effect->bone_tail.tail_scale, 1.0F, 1.0F,
                   (age - EFFECT_BONE_TAIL_GROWN_FROM) * 0.05F, 1.0F);
    }
    age = effect->age;
    if (age >= EFFECT_BONE_TAIL_GROWN_FROM &&
        age <= EFFECT_BONE_TAIL_GROWN_FROM + 10) {
        if (age == EFFECT_BONE_TAIL_GROWN_FROM) {
            vector_copy3(&effect->bone_tail.late_points[0],
                         &effect->unit->positions[0]);
        }
        float steps = effect->age - EFFECT_BONE_TAIL_GROWN_FROM;
        effect->bone_tail.late_scales[0].x =
            effect->bone_tail.late_scales[0].y = steps * 0.25F;
        effect->bone_tail.late_scales[0].w = 1.0F - steps * 0.1F;
    }
    age = effect->age;
    if (age >= EFFECT_BONE_TAIL_SECOND_GROWN_FROM &&
        age <= EFFECT_BONE_TAIL_SECOND_GROWN_FROM + 10) {
        if (age == EFFECT_BONE_TAIL_SECOND_GROWN_FROM) {
            vector_copy3(&effect->bone_tail.late_points[1],
                         &effect->unit->positions[0]);
        }
        float steps = effect->age - EFFECT_BONE_TAIL_SECOND_GROWN_FROM;
        effect->bone_tail.late_scales[1].x =
            effect->bone_tail.late_scales[1].y = steps * 0.25F;
        effect->bone_tail.late_scales[1].w = 1.0F - steps * 0.1F;
    }
    if (effect->unit->move == 5) {
        effect_request(EFFECT_BONE_TAIL, effect->unit, 0, 0);
    }
    if (effect->age == EFFECT_BONE_TAIL_GROWN_FROM) {
        effect_sound(EFFECT_BONE_TAIL, EFFECT_BONE_TAIL_GROW_SOUND,
                     &effect->unit->positions[0], effect->unit - units, 0);
    }
}

void effect_bone_burst_update(Effect *effect)
{
    short meshes[2] = {0x4b, 0x4c};
    // @bug logic: one guard serves all units. only the first model in a step
    // gets its textures stepped and queued
    if (effect_bone_burst_stepped_at != play_steps) {
        for (unsigned int i = 0; i < 2; i++) {
            ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
            // @bug memory: a missing mesh leaves node null. the update reads
            // animations through it
            if (node->animations) {
                texture_animations_tick_inline(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        effect_bone_burst_stepped_at = play_steps;
    }

    // @hack spelling: all three growth calculations reuse past. the second
    // subtracts GROWTH_STEPS through the reference later
    int past;
    if (effect->age > GROWTH_STEPS) {
        past = effect->age - GROWTH_STEPS;
        float grown = past * 0.2F;
        effect->bone_burst.first_scale.x = effect->bone_burst.first_scale.y =
            effect->bone_burst.first_scale.z = grown + 3.0F;
        effect->bone_burst.first_scale.w = 1.0F - grown;
        LEVEL_CLAMP(effect->bone_burst.first_scale.w);
    } else {
        effect->bone_burst.first_scale.x = effect->bone_burst.first_scale.y =
            effect->bone_burst.first_scale.z =
                growth_lerp(0.74F, 3.0F, effect->age);
        effect->bone_burst.first_scale.w = 1.0F;
    }
    if (effect->age > effect_growth_delay) {
        past = effect->age - effect_growth_delay;
        if (past > GROWTH_STEPS) {
            int &later = past;
            later -= GROWTH_STEPS;
            float grown = later * 0.2F;
            effect->bone_burst.second_scale.x =
                effect->bone_burst.second_scale.z = grown + 4.0F;
            effect->bone_burst.second_scale.w = 1.0F - grown;
            LEVEL_CLAMP(effect->bone_burst.second_scale.w);
        } else {
            effect->bone_burst.second_scale.x =
                effect->bone_burst.second_scale.z =
                    growth_lerp(0.1F, 4.0F, past);
            effect->bone_burst.second_scale.w = 1.0F;
        }
    } else {
        effect->bone_burst.second_scale.w = 0.0F;
    }
    if (effect->age > GROWTH_STEPS) {
        past = effect->age - GROWTH_STEPS;
        float grown = past * 0.1F;
        effect->bone_burst.tall_scale.x = effect->bone_burst.tall_scale.z =
            grown + 4.0F;
        effect->bone_burst.tall_scale.y = grown + 5.0F;
        effect->bone_burst.tall_scale.w = 1.0F - grown;
        LEVEL_CLAMP(effect->bone_burst.tall_scale.w);
    } else {
        effect->bone_burst.tall_scale.x = effect->bone_burst.tall_scale.z =
            growth_lerp(0.1F, 4.0F, effect->age);
        effect->bone_burst.tall_scale.y = growth_lerp(0.25F, 5.0F, effect->age);
        effect->bone_burst.unk_50.y = growth_lerp(0.1F, -1.0F, effect->age);
        effect->bone_burst.tall_scale.w = 1.0F;
    }
}

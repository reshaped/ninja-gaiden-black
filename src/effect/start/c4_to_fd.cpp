// the starts of EFFECT_ENMY_BL, EFFECT_ITEM_GLOW, EFFECT_BULLET_BURST,
// EFFECT_SM_SY, EFFECT_DRAGN, EFFECT_ARW01_HIT, EFFECT_RAY_FLARE,
// EFFECT_ROD_HIT, EFFECT_DROP_COLLECT, EFFECT_ROD_RISE, EFFECT_ROD_SPREAD,
// EFFECT_OVERHEAD_OVERLAY, EFFECT_PLAYER_BLOOD_BURST, EFFECT_TOGGLE_OFF_FLASH
// and EFFECT_TOGGLE_FLASH

#include <stdlib.h>
#include "camera/view.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "item/level.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "stage/ids.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// EFFECT_TOGGLE_OFF_FLASH and EFFECT_TOGGLE_FLASH share these
#define EFFECT_TOGGLE_FLASH_SOUND 0xa0 // in the common bank
#define EFFECT_TOGGLE_FLASH_FADE_STEPS 5
#define EFFECT_TOGGLE_FLASH_ALPHA 0x3f // in 255ths

// the most that each of EFFECT_ENMY_BL's two turning meshes turns a step
#define EFFECT_ENMY_BL_TURN_STEP_MOST (TURN_RADIANS / 240)

void effect_enmy_bl_start(Effect *effect, Unit *unit,
                          const unsigned short *variant)
{
    unsigned short state = *variant;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
    } else {
        effect->animates = 0;
        effect->life = -1;
        // @hack redundant: this kind ignores state
        effect->words[0] = state;
        // @hack redundant: the position, as effect_start copied it
        floats3_copy(&effect->position.x, unit->position);
        vector_set(&effect->enmy_bl.first_facing_scale, 1.5F, 1.5F, 1.5F, 1.0F);
        effect->enmy_bl.first_turn = random_fraction() * TURN_RADIANS;
        effect->enmy_bl.first_turn_step =
            random_fraction() * EFFECT_ENMY_BL_TURN_STEP_MOST;
        vector_set(&effect->enmy_bl.second_facing_scale, 1.5F, 1.5F, 1.5F,
                   1.0F);
        effect->enmy_bl.second_turn = random_fraction() * TURN_RADIANS;
        effect->enmy_bl.second_turn_step =
            -(random_fraction() * EFFECT_ENMY_BL_TURN_STEP_MOST);
        vector_set(&effect->enmy_bl.animated_scale, 1.5F, 1.5F, 1.5F, 1.0F);
        vector_set(&effect->enmy_bl.still_scale, 1.5F, 1.5F, 1.5F, 1.0F);
    }
}

void effect_item_glow_start(Effect *effect, Unit *unit, const short *variant)
{
    short state = *variant;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (!unit->model) {
        effect_release(effect);
        return;
    }
    effect->item_glow_words.state = state;
    effect->animates = 0;
    effect->life = -1;
    // @hack redundant: unit, as effect_start stored it
    effect->unit = unit;
    effect->bound = 1;
    effect->model = unit->model;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->item_glow_words.state) {
    case EFFECT_ITEM_GLOW_HAMMER:
        switch (effect->unit->kind) {
        case ITEM_HAM:
            vector_set(&effect->item_glow_glint.scale, 0.4F, 0.4F, 1.0F, 1.0F);
            // @hack redundant: here and for a CHAR_REI, hammer_level cleared,
            // as effect_reset left it
            effect->item_glow_glint_words.hammer_level = 0;
            effect->frame = 2;
            break;
        case ITEM_HAMMER:
        case ITEM_E_HAMMER:
        case ITEM_E_HAMMER2:
            effect->other = item_unit_carrier_or_owner(unit);
            if (!effect->other) {
                effect_release(effect);
                return;
            }
            if (effect->other->family != UNIT_CHARACTER) {
                effect_release(effect);
                return;
            }
            vector_set(&effect->item_glow_glint.scale, 0.4F, 0.4F, 1.0F, 1.0F);
            switch (effect->other->kind) {
            case CHAR_RYU:
            case CHAR_E_RYU: {
                unsigned short level = item_level(effect->unit->kind);
                effect->item_glow_glint_words.hammer_level =
                    level > 0 ? level : level;
                effect->frame = 0x18;
                break;
            }
            case CHAR_REI:
                effect->item_glow_glint_words.hammer_level = 0;
                effect->frame = 2;
                break;
            default:
                effect_release(effect);
                return;
            }
            break;
        }
        break;
    case EFFECT_ITEM_GLOW_ZANBA:
        effect->frame = 0xe;
        vector_set(&effect->item_glow_glint.scale, 0.4F, 0.4F, 1.0F, 1.0F);
        break;
    case EFFECT_ITEM_GLOW_SKATA:
        effect->item_glow_words.meshes_shown = 0;
        break;
    case EFFECT_ITEM_GLOW_SSABE:
        effect->item_glow_words.mesh_steps = 1;
        effect->item_glow_words.meshes_shown = 0;
        break;
    // @hack redundant: a default that only returns, at the function's end
    default:
        return;
    }
}

void effect_bullet_burst_start(Effect *effect, Unit *unit, const float *at)
{
    int sound = SOUND_NONE;
    effect->animates = 0;
    effect->life = 40;
    Unit *carrier = item_unit_carrier_or_owner(unit);
    effect->other = carrier;
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family == UNIT_NO_FAMILY) {
        effect_release(effect);
    } else if (!carrier->model) {
        effect_release(effect);
    } else {
        effect->model = carrier->model;
        switch (effect->unit->kind) {
        case ITEM_BULLT_08:
            effect->bullet_burst_words.first_mesh = 20;
            if (rand() % 2 == 0) {
                sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_08_SOUND;
            }
            break;
        case ITEM_BULLT_02:
            effect->bullet_burst_words.first_mesh = 52;
            if (rand() % 2 == 0) {
                sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_02_SOUND;
            }
            break;
        case ITEM_BULLT_10:
        case ITEM_M_BLT_10: {
            Unit *fort = item_carried_by(carrier, ITEM_FORT, ITEM_M_FORT);
            if (!fort) {
                effect_release(effect);
                return;
            }
            effect->model = fort->model;
            effect->bullet_burst_words.first_mesh = 13;
            if (rand() % 2 == 0) {
                sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_10_SOUND;
            }
            break;
        }
        case ITEM_BULLT_11:
            effect->bullet_burst_words.first_mesh = 32;
            if (rand() % 2 == 0) {
                sound = rand() % 3 + EFFECT_BULLET_HIT_BULLT_11_SOUND;
            }
            break;
        default:
            effect_release(effect);
            return;
        }
        if (at) {
            floats3_copy(&effect->position.x, at);
        }
        vector_set(&effect->bullet_burst.mesh_scale, 0.0F, 0.0F, 0.0F, 1.0F);
        effect->angles[2] = (random_fraction() - 0.5F) * (TURN_RADIANS / 12);
        if (sound != SOUND_NONE) {
            effect_sound(EFFECT_BULLET_HIT, sound, &effect->unit->positions[0],
                         effect->unit - units, 0);
        }
    }
}

void effect_sm_sy_start(Effect *effect, Unit *unit)
{
    effect->animates = 0;
    effect->life = -1;
    Unit *carrier = item_unit_carrier_or_owner(unit);
    effect->other = carrier;
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family != UNIT_CHARACTER) {
        effect_release(effect);
        return;
    }
    if (carrier->kind != CHAR_S_MUR) {
        effect_release(effect);
        return;
    }
    if (!carrier->model) {
        effect_release(effect);
        return;
    }
    effect->model = carrier->model;
    effect->bound = 0;
    // @hack redundant: two vectors nothing reads, as the kind has no draw
    vector_set(&effect->vectors[0], 0.4F, 0.4F, 0.4F, 1.0F);
    vector_set(&effect->vectors[1], 0.4F, 0.4F, 0.4F, 1.0F);
    effect->sm_sy_words.last_move = effect->unit->move;
}

#define EFFECT_DRAGN_BURST_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_S_MUR, 0x2e)

void effect_dragn_start(Effect *effect, const int *variant)
{
    effect->dragn_variant = *variant;
    effect->animates = 0;
    // @hack redundant: other, as effect_reset cleared it
    effect->other = 0;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_S_MUR) {
            effect->other = &units[i];
            break;
        }
    }
    if (!effect->other) {
        effect_release(effect);
        return;
    }
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
    switch (effect->dragn_variant) {
    case EFFECT_DRAGN_PLUME: {
        Vector from;
        Vector to;
        Vector point;
        Unit *unit = effect->unit;
        effect->life = 150;
        vector_copy3(&from, &unit->points[EFFECT_DRAGN_PART]);
        vector_copy3(&to, &unit->points[EFFECT_DRAGN_PART]);
        if (unit->stage == STG_BOFF_05) {
            from.y = 28.0F;
            to.y = 23.0F;
        } else {
            from.y += 5.0F;
            to.y -= 5.0F;
        }
        if (probe_segment(0, &from.x, &to.x, &point, 0, 0, 0)) {
            vector_copy3(&effect->dragn.ground_point, &point);
            return;
        }
        vector_copy3(&effect->dragn.ground_point, &effect->unit->positions[0]);
        return;
    }
    case EFFECT_DRAGN_BODY:
        effect->life = -1;
        return;
    case EFFECT_DRAGN_BURST: {
        Vector from;
        Vector to;
        Vector point;
        Unit *unit = effect->unit;
        effect->life = 120;
        vector_copy3(&from, &unit->points[EFFECT_DRAGN_PART]);
        vector_copy3(&to, &unit->points[EFFECT_DRAGN_PART]);
        if (unit->stage == STG_BOFF_05) {
            from.y = 20.0F;
            to.y = 19.0F;
        } else {
            from.y += 0.15F;
            to.y -= 0.15F;
        }
        if (!probe_segment(0, &from.x, &to.x, &point, 0, 0, 0)) {
            effect_release(effect);
            return;
        }
        vector_copy3(&effect->dragn.ground_point, &point);
        effect_sound(EFFECT_DRAGN, EFFECT_DRAGN_BURST_SOUND,
                     &effect->dragn.ground_point, effect->unit - units, 0);
        return;
    }
    case 0:
        effect_release(effect);
        return;
    }
}

void effect_arw01_hit_start(Effect *effect, Unit *other)
{
    for (int i = 0; i < CONTACT_STRIKES; i++) {
        if (other->contacts[0].strikes[i].used &&
            other->family == UNIT_CHARACTER &&
            &units[other->contacts[0].strikes[i].striker] == effect->unit) {
            // @hack spelling: both branches fill the effect separately after
            // setting hit_point and direction
            //
            // @hack redundant: neither branch uses the value written to unk_14c
            effect->life = 30;
            effect->animates = 0;
            effect->unk_14c = 0;
            effect->other = other;
            effect->arw01_hit_words.struck_variant =
                effect_blood_variant_find(other->kind)->variant;
            floats3_copy(&effect->arw01_hit.hit_point.x,
                         &other->contacts[0].strikes[i].point.x);
            vector_normalize(&effect->arw01_hit.direction,
                             &effect->unit->velocities[0]);
            // the unit's z axis replaces a velocity too short to normalize
            if (vector_length_squared(&effect->arw01_hit.direction) <= 0.1F) {
                Vector forward;
                vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
                matrix_copy_inline(&matrix_current, &effect->unit->matrices[0]);
                matrix_transform_direction_from_to(
                    &matrix_current, &forward.x,
                    &effect->arw01_hit.direction.x);
            }
            matrix_angle_radians_xyz(&effect->angles[0],
                                     &effect->unit->matrices[0]);
            vector_subtract(&effect->arw01_hit.local_hit_point,
                            &effect->arw01_hit.hit_point,
                            &effect->other->positions[0]);
            Matrix inverse;
            matrix_inverse_rigid(&inverse, &effect->other->matrices[0]);
            matrix_transform_point(&inverse,
                                   &effect->arw01_hit.local_hit_point.x,
                                   &effect->arw01_hit.local_hit_point.x);
            vector_set(&effect->arw01_hit.mesh_scale, 0.15F, 0.15F, 0.15F,
                       1.0F);
            return;
        }
    }
    if (scene_is_playing() && scene_current == EFFECT_ARW01_TRAIL_SCENE) {
        Vector forward;
        vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
        effect->life = 30;
        effect->animates = 0;
        effect->unk_14c = 0;
        effect->other = other;
        effect->arw01_hit_words.struck_variant =
            effect_blood_variant_find(other->kind)->variant;
        floats3_copy(&effect->arw01_hit.hit_point.x, &other->points[0].x);
        matrix_copy_inline(&matrix_current, &effect->unit->matrices[0]);
        matrix_transform_direction_from_to(&matrix_current, &forward.x,
                                           &effect->arw01_hit.direction.x);
        matrix_angle_radians_xyz(&effect->angles[0],
                                 &effect->unit->matrices[0]);
        vector_subtract(&effect->arw01_hit.local_hit_point,
                        &effect->arw01_hit.hit_point,
                        &effect->other->positions[0]);
        Matrix inverse;
        matrix_inverse_rigid(&inverse, &effect->other->matrices[0]);
        matrix_transform_point(&inverse, &effect->arw01_hit.local_hit_point.x,
                               &effect->arw01_hit.local_hit_point.x);
        vector_set(&effect->arw01_hit.mesh_scale, 0.15F, 0.15F, 0.15F, 1.0F);
        return;
    }
    effect_release(effect);
}

#define EFFECT_RAY_FLARE_LIFE 180

void effect_ray_flare_start(Effect *effect, Unit *unit, const short *life)
{
    if (!life) {
        effect->life = EFFECT_RAY_FLARE_LIFE;
    } else {
        effect->life = *life;
    }
    effect->animates = 0;
    // @hack redundant: unk_14c, which nothing reads, and the position, as
    // effect_start copied it
    effect->unk_14c = 0;
    floats3_copy(&effect->position.x, unit->position);
    // the four glows run a quarter cycle apart, and the five rays a fifth
    floats4_set(&effect->ray_flare.glows[0].scale, 1.0F, 0.0F,
                EFFECT_RAY_FLARE_CYCLE, 0.0F);
    floats4_set(&effect->ray_flare.glows[1].scale, 1.0F, -15.0F,
                EFFECT_RAY_FLARE_CYCLE, 0.0F);
    floats4_set(&effect->ray_flare.glows[2].scale, 1.0F, -30.0F,
                EFFECT_RAY_FLARE_CYCLE, 0.0F);
    floats4_set(&effect->ray_flare.glows[3].scale, 1.0F, -45.0F,
                EFFECT_RAY_FLARE_CYCLE, 0.0F);
    floats4_set(&effect->ray_flare.rays[0].scale, 1.1F, 0.0F,
                EFFECT_RAY_FLARE_CYCLE,
                (random_fraction() - 0.5F) * TURN_RADIANS);
    floats4_set(&effect->ray_flare.rays[1].scale, 1.1F, -12.0F,
                EFFECT_RAY_FLARE_CYCLE,
                (random_fraction() - 0.5F) * TURN_RADIANS);
    floats4_set(&effect->ray_flare.rays[2].scale, 1.1F, -24.0F,
                EFFECT_RAY_FLARE_CYCLE,
                (random_fraction() - 0.5F) * TURN_RADIANS);
    floats4_set(&effect->ray_flare.rays[3].scale, 1.1F, -36.0F,
                EFFECT_RAY_FLARE_CYCLE,
                (random_fraction() - 0.5F) * TURN_RADIANS);
    floats4_set(&effect->ray_flare.rays[4].scale, 1.1F, -48.0F,
                EFFECT_RAY_FLARE_CYCLE,
                (random_fraction() - 0.5F) * TURN_RADIANS);
}

// the effect's angles point its z axis along at's direction
void effect_rod_hit_start(Effect *effect, Unit *unit,
                          const EffectImpactStart *at)
{
    Vector offset;
    vector_set_length(&offset, &at->direction, 0.01F);
    vector_add(&effect->position, &at->position, &offset);
    vector_copy3(&effect->rod_hit.direction, &at->direction);
    // @hack redundant: matrix_angle_radians_xyz overwrites both angles before
    // either is read
    vector_turn_and_tilt(&::axis_x, &effect->rod_hit.direction,
                         &effect->angles[0], &effect->angles[1]);
    Vector axis_z;
    Vector axis_x;
    Vector axis_y;
    vector_normalize(&axis_z, &effect->rod_hit.direction);
    vector_cross_inline(&axis_x, &::axis_y, &axis_z);
    vector_normalize(&axis_x, &axis_x);
    vector_cross_inline(&axis_y, &axis_z, &axis_x);
    vector_normalize(&axis_y, &axis_y);
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &matrix_base);
    matrix_set_axes(&matrix, &axis_x, &axis_y, &axis_z);
    matrix_angle_radians_xyz(&effect->angles[0], &matrix);
    vector_scale(&effect->rod_hit.direction, &effect->rod_hit.direction, 0.1F);
    vector_add(&effect->position, &effect->position,
               &effect->rod_hit.direction);
    effect->life = 24;
    // @hack redundant: turn and offset cleared, as effect_reset left them
    effect->rod_hit.turn = 0.0F;
    vector_copy3(&effect->rod_hit.offset, &vector_zero);
    effect->model = unit->model;
}

void effect_drop_collect_start(Effect *effect, Unit *unit,
                               const unsigned char *kind)
{
    unsigned char drop_kind = *kind;
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
    effect->life = 17;
    effect->animates = 0;
    // @hack redundant: point_index cleared, as effect_reset left it
    effect->drop_collect_words.point_index = 0;
    effect->drop_collect_words.drop_kind = drop_kind;
    // @hack redundant: the vectors cleared, as effect_reset left them
    for (int i = 0; i < EFFECT_DROP_COLLECT_MESHES; i++) {
        vector_copy3(&effect->vectors[i], &vector_zero);
    }
    // @hack redundant: the position, 0.1 from point 0 toward the camera, which
    // EFFECT_DROP_COLLECT's update and draw don't read
    vector_copy3(&effect->position, &unit->points[0]);
    Vector toward;
    vector_subtract(&toward, &camera.position, &effect->position);
    vector_set_length(&toward, &toward, 0.1F);
    vector_add(&effect->position, &effect->position, &toward);
}

// @hack link: adding __forceinline to this static function keeps its body
// inside effect_rod_rise_start and effect_rod_spread_start
static __forceinline void effect_rod_start(Effect *effect, Unit *unit,
                                           short life)
{
    Unit *rod = 0;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_ITEM &&
            (units[i].kind == ITEM_ROD || units[i].kind == ITEM_ROD2 ||
             units[i].kind == ITEM_ROD3 || units[i].kind == ITEM_E_ROD ||
             units[i].kind == ITEM_E_ROD2 || units[i].kind == ITEM_E_ROD3)) {
            rod = &units[i];
            break;
        }
    }
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!unit || unit->family != UNIT_CHARACTER || unit->kind != CHAR_RYU ||
        !rod) {
        effect_release(effect);
        return;
    }
    effect->model = rod->model;
    effect->unit = rod;
    effect->other = unit;
    effect->animates = 0;
    effect->life = life;
    // @hack redundant: the position, as effect_start copied it, and
    // vectors[0], as effect_reset cleared it
    floats3_copy(&effect->position.x, unit->position);
    vector_copy3(&effect->vectors[0], &vector_zero);
}

void effect_rod_rise_start(Effect *effect, Unit *unit)
{
    effect_rod_start(effect, unit, 48);
}

void effect_rod_spread_start(Effect *effect, Unit *unit)
{
    effect_rod_start(effect, unit, 95);
}

void effect_overhead_overlay_start(Effect *effect)
{
    effect->model = effect->unit->model;
    effect->animates = 0;
    effect->life = 60;
}

#define EFFECT_PLAYER_BLOOD_BURST_PARTICLES 10

// emit 0.1 along the z axis of player part 0. launch backward within a sixth of
// a turn of that axis before particle_emit adds its random offset. rotate about
// the velocity to face the camera
void effect_player_blood_burst_start(Effect *effect, Unit *unit)
{
    Vector ahead = {0.0F, 0.0F, 0.1F, 0.0F};
    Vector behind = {0.0F, 0.0F, -0.3F, 0.0F};
    Vector from;
    Vector to;
    Vector direction;
    __declspec(align(16)) Matrix axes;
    Particle particle;
    matrix_stack_push();
    matrix_load_at(&units[0].matrices[0], units[0].position);
    matrix_multiply(&units[0].matrices[UNIT_OWN_MATRICES]);
    matrix_current_transform_point(&from.x, &ahead.x);
    matrix_current_transform_point(&to.x, &behind.x);
    matrix_pop(1);
    vector_subtract(&direction, &to, &from);
    vector_normalize(&direction, &direction);
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    // @bug logic: a missing blood record or particle list leaves the effect
    // active. the first update reads a zero period past the end of
    // effect_meshes and ends the effect
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    for (int i = 0; i < EFFECT_PLAYER_BLOOD_BURST_PARTICLES; i++) {
        Vector spread;
        particle_reset(&particle);
        vector_random_cone(&particle.velocity, &direction, i * 0.02F + 0.05F,
                           TURN_RADIANS / 12);
        vector_scale(&spread, &particle.velocity, 1.0F);
        {
            Vector up;
            Vector side;
            Vector forward;
            vector_normalize(&forward, &particle.velocity);
            vector_subtract(&up, &camera.position, &from);
            vector_cross_inline(&side, &forward, &up);
            vector_normalize(&side, &side);
            vector_cross_inline(&up, &side, &forward);
            vector_normalize(&up, &up);
            matrix_copy_inline(&axes, &matrix_base);
            matrix_set_axes(&axes, &side, &forward, &up);
            vector_copy3(&particle.vars[0], &side);
            vector_copy3(&particle.vars[1], &forward);
            vector_copy3(&particle.vars[2], &up);
        }
        matrix_angles_float_root(&axes, &particle.angles.x);
        vector_copy3(&particle.position, &from);
        particle.buffered = 1;
        particle.unit = record->unit;
        particle.kind = record->kind;
        particle.model = list->model;
        // @hack redundant: color here, and faces_camera and size.w below, as
        // particle_reset leaves them
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.4F;
        particle.faces_camera = 0;
        particle.meshes = list->meshes;
        particle.collides = 1;
        particle.mesh = particle.meshes->first;
        particle.life = fade_particles->meshes->life;
        float size = random_fraction() * 0.5F + 1.5F;
        particle.size.x = size * 2.0F;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = 0.0F;
        particle_emit(list, &particle, &spread.x);
    }
    effect_release(effect);
}

void effect_toggle_off_flash_start(Effect *effect)
{
    effect->animates = 0;
    effect->life = 10;
    // @hack redundant: neither this kind nor effect_toggle_flash_start uses
    // vectors[0].w
    effect->vectors[0].w = 0.25F;
    effect->toggle_flash_words.fade_steps = EFFECT_TOGGLE_FLASH_FADE_STEPS;
    effect->toggle_flash_words.flash_alpha = EFFECT_TOGGLE_FLASH_ALPHA;
    bank_sound_start(EFFECT_TOGGLE_FLASH_SOUND, SOUND_NO_UNIT);
}

// @hack link: this function repeats the code of effect_toggle_off_flash_start,
// and the linker folds it into that one. effect_start could call
// effect_toggle_off_flash_start for both kinds, but this copy keeps the
// EFFECT_TOGGLE_OFF_FLASH and EFFECT_TOGGLE_FLASH cases in effect_start apart
void effect_toggle_flash_start(Effect *effect)
{
    effect->animates = 0;
    effect->life = 10;
    effect->vectors[0].w = 0.25F;
    effect->toggle_flash_words.fade_steps = EFFECT_TOGGLE_FLASH_FADE_STEPS;
    effect->toggle_flash_words.flash_alpha = EFFECT_TOGGLE_FLASH_ALPHA;
    bank_sound_start(EFFECT_TOGGLE_FLASH_SOUND, SOUND_NO_UNIT);
}

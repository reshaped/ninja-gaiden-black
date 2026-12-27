// the starts of kinds EFFECT_REVIVE, EFFECT_GROUND_IMPACT, EFFECT_FIRE_NINPO,
// EFFECT_KAEN_BALL, EFFECT_ONIBI, 0xa0, EFFECT_HYOGA and EFFECT_HYOGA_PIECES

#include <math.h>
#include <stdlib.h>
#include "character/query.h"
#include "collision/mesh.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "item/unit.h"
#include "map/file.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "scene/scene.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_ground_impact_water_start(Effect *effect,
                                      const EffectGroundImpactStart *place);
void effect_ground_impact_dry_start(Effect *effect,
                                    const EffectGroundImpactStart *place,
                                    Unit *unit);
void effect_ground_impact_rise_start(Effect *effect,
                                     const EffectGroundImpactStart *place,
                                     Unit *unit);

static inline bool unit_is_dino(const Unit *unit)
{
    return unit->family == UNIT_CHARACTER && unit->kind == CHAR_DINO;
}

void effect_revive_start(Effect *effect)
{
    effect->bound = 0;
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
    effect->animates = 0;
    effect->life = 180;
}

// EFFECT_GROUND_IMPACT_RISE rises anywhere. the other variants splash if the
// unit's position is in water, and otherwise start the dry impact
void effect_ground_impact_start(Effect *effect, Unit *unit,
                                const EffectGroundImpactStart *place)
{
    if (!place) {
        effect_release(effect);
        return;
    }
    if (!unit) {
        effect_release(effect);
        return;
    }
    if (!(unit_is_dino(unit) || unit->family == UNIT_ITEM)) {
        effect_release(effect);
        return;
    }
    unsigned char kind = volumes_kind_at(&effect->position.x, 0, 0, 0, 0);
    if (kind == VOLUME_WATER || kind == VOLUME_SPLASH) {
        if (place->variant == EFFECT_GROUND_IMPACT_RISE) {
            effect_ground_impact_rise_start(effect, place, unit);
        } else {
            effect_ground_impact_water_start(effect, place);
        }
    } else {
        if (place->variant == EFFECT_GROUND_IMPACT_RISE) {
            effect_ground_impact_rise_start(effect, place, unit);
        } else {
            effect_ground_impact_dry_start(effect, place, unit);
        }
    }
}

// the splash starts 0.4 below the surface. all 24 drops rise from the surface
// itself
void effect_ground_impact_water_start(Effect *effect,
                                      const EffectGroundImpactStart *place)
{
    // @hack redundant: a life of 2, which the life of 60 replaces
    effect->life = 2;
    effect->animates = 0;
    effect->bound = 0;
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
    effect->life = 60;
    vector_copy3(&effect->position, &place->position);
    vector_copy3(&effect->ground_impact.ground_normal, &place->normal);
    effect->ground_impact.ground_normal.w = 0.5F;
    Vector velocity;
    Particle particle;
    particle_reset(&particle);
    vector_copy3(&particle.position, &place->position);
    meshes_splash_particles->wind = 0.0F;
    // the surface is the far side, along its y axis, of the first volume that
    // holds the point
    Vector surface;
    vector_copy3(&surface, &particle.position);
    surface.y -= 0.05F;
    // @hack redundant: nothing reads volume_up. volumes_kind_at_up_y could take
    // null in its place
    Vector volume_up;
    Vector to_far_side;
    // @bug uninitialized: the start tested the unit's position. if no volume
    // holds this lower point, the unchecked call leaves to_far_side unset
#ifdef NGB_ARM64
    // the xbox value is unknown. choose the point itself
    to_far_side = vector_zero;
#endif
    volumes_kind_at_up_y(&surface.x, &volume_up, &to_far_side);
    surface.x += to_far_side.x;
    surface.y += to_far_side.y;
    surface.z = surface.z + to_far_side.z;
    vector_copy3(&particle.position, &surface);
    particle.color = color_pack(effect_colors[SPLASH_COLOR]);
    particle.fall = 0.0F;
    // @hack redundant: particle_reset's velocity and trail_count set again
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    particle.kind = EFFECT_SPLASH;
    particle.life = meshes_splash_particles->meshes->life;
    particle.mesh = meshes_splash_particles->meshes->first;
    particle.model = meshes_splash_particles->model;
    particle.meshes = meshes_splash_particles->meshes;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    vector_set(&particle.size, 2.0F, 2.0F, 2.0F, 0.0F);
    particle.position.y = surface.y - 0.4F;
    particle_emit(meshes_splash_particles, &particle, &spread.x);
    vector_copy3(&particle.position, &surface);
    vector_set(&spread, 0.1F, 0.1F, 0.1F, 1.0F);
    particle.trail_count = 1;
    particle.life = 50;
    particle.color = color_pack(effect_colors[DROPS_COLOR]);
    particle.fall = 0.2F;
    particle.kind = EFFECT_WATER_DROPS;
    particle.model = default_points->model;
    particle.meshes = default_points->meshes;
    for (int i = 0; i < 24; i++) {
        velocity.x = random_fraction() - 0.5F;
        velocity.y = random_fraction();
        velocity.z = random_fraction() - 0.5F;
        vector_normalize(&velocity, &velocity);
        vector_scale(&velocity, &velocity, 0.09F);
        vector_copy3(&particle.velocity, &velocity);
        particle_emit(default_points, &particle, &spread.x);
    }
}

// scatter growing puffs, then emit a second set in a fan at 30-degree
// intervals. some surfaces also shed tumbling pieces
void effect_ground_impact_dry_start(Effect *effect,
                                    const EffectGroundImpactStart *place,
                                    Unit *unit)
{
    Vector spread = {0.0F};
    if (!place) {
        effect_release(effect);
        return;
    }
    unsigned short mesh_kind = SURFACE_MESH_KIND_OF(place->surface);
    effect->animates = 0;
    effect->life = 2;
    Unit *other = unit;
    if (!unit_is_dino(unit)) {
        other = item_unit_carrier_or_owner(unit);
    }
    if (!other) {
        effect_release(effect);
        return;
    }
    if (other->family != UNIT_CHARACTER) {
        effect_release(effect);
        return;
    }
    ParticleList *list = slow_banded_particles;
    if (!list) {
        effect_release(effect);
        return;
    }

    effect->ground_impact_words.variant = place->variant;
    effect->bound = 0;
    effect->unit = unit;
    effect->other = other;
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
    effect->life = 60;
    vector_copy3(&effect->position, &place->position);
    vector_copy3(&effect->ground_impact.ground_normal, &place->normal);
    effect->ground_impact.ground_normal.w = 0.5F;
    unsigned short scattered;
    unsigned short ringed;
    unsigned short dropped;
    float rise;
    switch (effect->ground_impact_words.variant) {
    case EFFECT_GROUND_IMPACT_THROW_LESS:
        scattered = 5;
        ringed = 3;
        dropped = 3;
        rise = 0.15F;
        break;
    case EFFECT_GROUND_IMPACT_PUFFS:
        scattered = 8;
        ringed = 6;
        dropped = 0;
        rise = 0.08F;
        break;
    default:
        scattered = 12;
        ringed = 6;
        dropped = 8;
        rise = 0.15F;
        break;
    }

    Particle particle;
    particle_reset(&particle);
    list->meshes_end = PARTICLE_MESHES_HOLD;
    list->wind = 0.0F;
    particle.life = 80;
    particle.color = color_pack(texture_factor_fade_color) | 0xff000000;
    particle.tinted = 1;
    particle.fall = 0.12F;
    particle.kind = EFFECT_GROUND_IMPACT;
    particle.sets_states = 1;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.model = list->model;
    particle.meshes = list->meshes;
    particle.mesh = list->meshes->first;
    // @hack redundant: here and in the ring's template, bounce gets the value
    // particle_reset already left there
    particle.bounce = 0.0F;
    float radius;
    float speed;
    for (int i = 0; i < scattered; i++) {
        radius = (random_fraction() * 0.2F) + 0.1F;
        float turn = random_fraction() * TURN_RADIANS;
        particle.position.y = effect->position.y + 0.05F;
        particle.position.x = sin(turn) * radius + effect->position.x;
        particle.position.z = cos(turn) * radius + effect->position.z;
        speed = random_fraction() * 0.005F;
        float heading = random_fraction() * TURN_RADIANS;
        // @hack spelling: (float) casts on x and z, here and in the third loop,
        // repeat the conversion that assignment performs
        particle.velocity.x = (float)(sin(heading) * speed);
        particle.velocity.y = random_fraction() * rise + 0.01F;
        particle.velocity.z = (float)(cos(heading) * speed);
        particle.size.x = particle.size.y = particle.size.z = particle.size.w =
            random_fraction() + 2.5F;
        particle_emit(list, &particle, &spread.x);
    }

    particle_reset(&particle);
    // @hack redundant: the list's wind and meshes_end set again, as above
    list->wind = 0.0F;
    list->meshes_end = PARTICLE_MESHES_HOLD;
    particle.life = 80;
    particle.color = color_pack(texture_factor_fade_color) | 0xff000000;
    particle.tinted = 1;
    particle.fall = 0.01F;
    particle.kind = EFFECT_GROUND_IMPACT;
    particle.sets_states = 1;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.model = list->model;
    particle.meshes = list->meshes;
    particle.mesh = list->meshes->first;
    particle.bounce = 0.0F;
    for (int i = 0; i < ringed; i++) {
        radius = random_fraction() * 0.1F + 0.5F;
        float turn = i * (TURN_RADIANS / 12);
        float sine = sin(turn);
        float cosine = cos(turn);
        particle.position.x = sine * radius + effect->position.x;
        particle.position.y = effect->position.y + 0.05F;
        particle.position.z = cosine * radius + effect->position.z;
        speed = random_fraction() * 0.01F;
        particle.velocity.x = sine * speed;
        particle.velocity.y = random_fraction() * 0.0125F;
        particle.velocity.z = cosine * speed;
        particle.size.x = particle.size.y = particle.size.z = particle.size.w =
            random_fraction() + 2.0F;
        particle_emit(list, &particle, &spread.x);
    }

    if (mesh_kind == 0 || mesh_kind == 4 || mesh_kind == 5 ||
        mesh_kind == 0x10 || mesh_kind == 0xe) {
        particle_reset(&particle);
        meshes_08_particles->meshes_end = PARTICLE_MESHES_REMOVE;
        meshes_08_particles->wind = 0.0F;
        particle.life = 80;
        // @hack redundant: the colour, tinted, sets_states, faces_camera and
        // the loop's bounce stored as particle_reset left them
        particle.color = OPAQUE_WHITE;
        particle.tinted = 0;
        particle.fall = 0.3F;
        particle.model = effect->model;
        particle.meshes = 0;
        particle.kind = EFFECT_GROUND_IMPACT;
        particle.sets_states = 0;
        particle.faces_camera = 0;
        particle.alpha = 0.0F;
        particle.mesh = 0x80;
        for (int i = 0; i < dropped; i++) {
            radius = (random_fraction() * 0.1F) + 0.1F;
            float turn = random_fraction() * TURN_RADIANS;
            particle.position.y = effect->position.y + 0.05F;
            particle.position.x = sin(turn) * radius + effect->position.x;
            particle.position.z = cos(turn) * radius + effect->position.z;
            speed = (random_fraction() * 0.01F) + 0.01F;
            float heading = random_fraction() * TURN_RADIANS;
            particle.velocity.x = (float)(sin(heading) * speed);
            particle.velocity.y = random_fraction() * 0.1F + 0.07F;
            particle.velocity.z = (float)(cos(heading) * speed);
            particle.spin.x = (random_fraction() - 0.5F) * (TURN_RADIANS / 20);
            particle.spin.y = (random_fraction() - 0.5F) * (TURN_RADIANS / 20);
            particle.spin.z = (random_fraction() - 0.5F) * (TURN_RADIANS / 20);
            float size = random_fraction() * 0.05F + 0.1F;
            if (unit_is_dino(unit)) {
                size *= 1.5F;
            }
            vector_set(&particle.size, size, size, size, 1.0F);
            particle.bounce = 0.0F;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
}

#define EFFECT_GROUND_IMPACT_FIRST_FRAME 0x19
#define EFFECT_GROUND_IMPACT_FRAME_STEPS 3

void effect_ground_impact_rise_start(Effect *effect,
                                     const EffectGroundImpactStart *place,
                                     Unit *unit)
{
    effect->life = 2;
    effect->animates = 0;
    if (!place) {
        return;
    }
    if (unit_is_dino(unit)) {
        effect->other = unit;
    } else {
        Unit *other = item_unit_carrier_or_owner(unit);
        if (!other) {
            effect_release(effect);
            return;
        }
        effect->other = other;
    }
    effect->unit = unit;
    effect->ground_impact_words.variant = place->variant;
    effect->ground_impact_words.steps_per_mesh =
        EFFECT_GROUND_IMPACT_FRAME_STEPS;
    effect->bound = 1;
    effect->model = unit->model;
    // @hack redundant: at_end is unused while animation is off
    effect->at_end = 0;
    effect->frame = EFFECT_GROUND_IMPACT_FIRST_FRAME;
    effect->life = 54;
    vector_copy3(&effect->position, &place->position);
    vector_copy3(&effect->ground_impact.ground_normal, &place->normal);
    vector_copy3(&effect->ground_impact.mesh_point, &effect->position);
    effect->ground_impact.mesh_point.y -= 0.3F;
    effect->ground_impact.mesh_scale.x = random_fraction() * 0.7F + 0.8F;
    effect->ground_impact.mesh_scale.y = random_fraction() * 0.7F + 0.8F;
    effect->ground_impact.mesh_scale.z = 1.0F;
    effect->ground_impact.mesh_scale.w = 1.0F;
}

// the scene in which EFFECT_FIRE_NINPO adds no track to the screen's shade
#define EFFECT_FIRE_NINPO_UNSHADED_SCENE 0x78

void effect_fire_ninpo_start(Effect *effect, Unit *unit,
                             const unsigned char *level)
{
    if (level) {
        effect->level = *level;
    } else {
        effect->level = 3;
    }
    effect->bound = 1;
    effect->model = unit->model;
    effect->animates = 0;
    effect->life = effect->level < 3 ? 140 : 260;
    effect->fire_ninpo.flash_point.x = 0.0F;
    effect->fire_ninpo.flash_point.y = 0.0F;
    effect->fire_ninpo.flash_point.z = 0.0F;
    effect->fire_ninpo.mesh_scales[0].x = 1.0F;
    effect->fire_ninpo.mesh_scales[0].y = 0.0F;
    effect->fire_ninpo.mesh_scales[0].z = 1.0F;
    effect->fire_ninpo.mesh_scales[0].w = 0.0F;
    effect->fire_ninpo.mesh_scales[1].x = 1.0F;
    effect->fire_ninpo.mesh_scales[1].y = 0.0F;
    effect->fire_ninpo.mesh_scales[1].z = 1.0F;
    effect->fire_ninpo.mesh_scales[1].w = 0.0F;
    effect->fire_ninpo.mesh_scales[2].x = 1.0F;
    effect->fire_ninpo.mesh_scales[2].y = 0.0F;
    effect->fire_ninpo.mesh_scales[2].z = 1.0F;
    effect->fire_ninpo.mesh_scales[2].w = 0.0F;
    effect->fire_ninpo.mesh_scales[3].x = 1.0F;
    effect->fire_ninpo.mesh_scales[3].y = 1.0F;
    effect->fire_ninpo.mesh_scales[3].z = 1.0F;
    effect->fire_ninpo.mesh_scales[3].w = 0.0F;
    effect->fire_ninpo.mesh_scales[4].x = 1.0F;
    effect->fire_ninpo.mesh_scales[4].y = 1.0F;
    effect->fire_ninpo.mesh_scales[4].z = 1.0F;
    effect->fire_ninpo.mesh_scales[4].w = 0.0F;
    effect->fire_ninpo.mesh_scales[5].x = 0.9F;
    effect->fire_ninpo.mesh_scales[5].y = 1.0F;
    effect->fire_ninpo.mesh_scales[5].z = 0.9F;
    effect->fire_ninpo.mesh_scales[5].w = 0.0F;
    effect->fire_ninpo.pad_70[0] = 0.0F;
    effect->fire_ninpo.pad_70[1] = 0.0F;
    effect->fire_ninpo.pad_70[2] = 0.0F;
    effect->fire_ninpo.flash_alpha = 0.0F;
    effect->fire_ninpo.flash_turns[0] = 0.0F;
    effect->fire_ninpo.flash_turns[1] = 0.0F;
    effect->fire_ninpo.flash_turns[2] = 0.0F;
    effect->fire_ninpo.flash_scale = 0.0F;
    effect->fire_ninpo.pad_90[0] = 0.0F;
    effect->fire_ninpo.pad_90[1] = 0.0F;
    effect->fire_ninpo.pad_90[2] = 0.0F;
    effect->fire_ninpo.flash_share = 0.0F;
    unsigned short other_index;
    if (unit->carrier == UNIT_NONE) {
        other_index = item_unit_first_owner(unit - units);
    } else {
        other_index = unit->carrier;
    }
    if (other_index >= UNITS) {
        effect_release(effect);
        return;
    }
    effect->other = &units[other_index];
    // velocity holds the rest normal, along which the draw stands meshes
    unit_ground_normals_get(0, &effect->velocity.x, other_index);
    effect->variant = EFFECT_FIRE_NINPO_NO_ITEM;
    for (int i = 0; i < UNITS; i++) {
        Unit *item = &units[i];
        if (item->family != UNIT_ITEM) {
            continue;
        }
        if ((((unit->kind == ITEM_NINPO_00 || unit->kind == ITEM_KAEN_1 ||
               unit->kind == ITEM_KAEN_2) &&
              (item->kind == ITEM_NINPO_00 || item->kind == ITEM_KAEN_1 ||
               item->kind == ITEM_KAEN_2)) ||
             ((unit->kind == ITEM_E_KAEN_3 || unit->kind == ITEM_E_KAEN_1 ||
               unit->kind == ITEM_E_KAEN_2) &&
              (item->kind == ITEM_E_KAEN_3 || item->kind == ITEM_E_KAEN_1 ||
               item->kind == ITEM_E_KAEN_2))) &&
            item->move == EFFECT_FIRE_NINPO_ITEM_MOVE) {
            effect->variant = i;
        }
    }
    // @bug memory: a failed search leaves variant at EFFECT_FIRE_NINPO_NO_ITEM.
    // effect_start then reads a unit far beyond units
    effect_start(EFFECT_KAEN_BALL, &units[effect->variant], (void *)level, 0);
    effect_sound(EFFECT_FIRE_NINPO, EFFECT_FIRE_NINPO_START_SOUND,
                 &effect->position, unit - units, 0);
    if (scene_current != EFFECT_FIRE_NINPO_UNSHADED_SCENE) {
        if (effect->level >= 3) {
            screen_shade_track_add(3, 2, 170, 10);
        } else {
            screen_shade_track_add(3, 2, 110, 10);
        }
    }
}

void effect_kaen_ball_start(Effect *effect, Unit *unit,
                            const unsigned char *level)
{
    if (level) {
        effect->level = *level;
    } else {
        effect->level = 3;
    }
    Effect *trail = effect_take();
    effect->linked = trail;
    if (trail) {
        // @hack redundant: the vectors cleared, as effect_take left them
        for (int i = 0; i < 10; i++) {
            vector_set(&trail->vectors[i], 0.0F, 0.0F, 0.0F, 0.0F);
        }
        effect->ends_linked = 1;
    }
    effect->bound = 1;
    effect->model = unit->model;
    effect->unit = unit;
    effect->kaen_ball_words.end_steps = 0;
    effect->animates = 0;
    if (effect->level < 3) {
        effect->life = 120;
    } else {
        effect->life = 240;
    }
    if (trail) {
        trail->life = effect->life;
    }
    vector_set(&effect->kaen_ball.ball_point, 0.0F, 0.0F, 0.0F, 0.0F);
    effect->variant = EFFECT_FIRE_NINPO_NO_ITEM;
    // @hack spelling: the four are stored a member at a time and out of order,
    // though vector_set could set them
    effect->kaen_ball.ball_scale = 0.0F;
    effect->kaen_ball.near_mesh_scale = 0.0F;
    effect->kaen_ball.near_mesh_peak_alpha = 1.0F;
    effect->kaen_ball.near_mesh_alpha = 1.0F;
    for (int i = 0; i < 2; i++) {
        effect->kaen_ball.turns[i].x = random_fraction() * TURN_DEGREES;
        effect->kaen_ball.turns[i].y = random_fraction() * TURN_DEGREES;
        effect->kaen_ball.turns[i].z = random_fraction() * TURN_DEGREES;
        effect->kaen_ball.turns[i].w = (random_fraction() + 1.0F) * 0.5F;
    }
    if (effect->level >= 3) {
        // @hack redundant: the five cleared, as effect_reset left them
        effect->kaen_ball.carrier_angles.z = 0.0F;
        effect->kaen_ball.carrier_angles.y = 0.0F;
        effect->kaen_ball.carrier_angles.x = 0.0F;
        effect->kaen_ball.unk_98 = 0.0F;
        effect->kaen_ball.unk_9c = 0.0F;
    }
    effect->other = item_unit_carrier_or_owner(unit);
    if (!effect->other) {
        effect_release(effect);
    }
}

void effect_onibi_start(Effect *effect, Unit *unit)
{
    bool unfit = !unit || !unit->model;
    if (unfit) {
        effect_release(effect);
    } else {
        effect->bound = 1;
        effect->model = unit->model;
        effect->unit = unit;
        effect->animates = 0;
        effect->life = 640;
        effect->frame = 0;
        effect->other = 0;
        floats3_copy(&effect->position.x, unit->position);
        for (int i = 0; i < EFFECT_PAST_POINTS; i++) {
            vector_copy3(&effect->onibi.past_points[i], &effect->position);
        }
        int count = 0;
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_ITEM &&
                (units[i].kind == ITEM_ONIBI ||
                 units[i].kind == ITEM_E_ONIBI)) {
                count++;
            }
        }
        // the steps its sounds wait
        effect->variant = count * 3;
        effect->onibi_words.ending = 0;
    }
}

void effect_a0_start(Effect *effect, Unit *unit)
{
    effect->bound = 1;
    effect->model = unit->model;
    effect->animates = 0;
    effect->life = -1;
    effect->unit = unit;
    effect->other = &units[0];
    floats3_copy(&effect->position.x, units[0].position);
}

void effect_hyoga_start(Effect *effect, Unit *unit, const short *variant)
{
    short value = *variant;
    effect->bound = 1;
    effect->model = unit->model;
    effect->animates = 0;
    effect->life = -1;
    effect->variant = value;
    effect->level = value;

    effect->other = item_unit_carrier_or_owner(unit);
    if (!effect->other) {
        effect_release(effect);
        return;
    }
    float width, depth, height;
    float narrow_width, narrow_depth;
    switch (value) {
    case 2:
    case 3:
        narrow_width = narrow_depth = 1.05F;
        height = width = depth = 1.65F;
        vector_set(&effect->hyoga.orbit, 0.15F, 0.0F, 0.0F, 0.0F);
        break;
    default:
        height = 1.05F;
        narrow_width = narrow_depth = 0.85F;
        width = depth = 1.2F;
        vector_set(&effect->hyoga.orbit, 0.04F, 0.0F, 0.0F, 0.0F);
        break;
    }
    floats3_copy(&effect->position.x, effect->other->position);
    vector_set(&effect->hyoga.facing_scale, width, 0.0F, depth, 0.0F);
    vector_set(&effect->hyoga.full_scale, width, height, depth, 0.0F);
    vector_set(&effect->hyoga.upright_scale, narrow_width, 0.0F, narrow_depth,
               0.0F);
    effect->hyoga.ground_turn = random_fraction() * TURN_RADIANS;
    effect->hyoga.ground_turn_step =
        (random_fraction() * 0.8F + 0.2F) * -(TURN_RADIANS / 160);
    effect->hyoga.unk_48 = 0.0F;
    vector_set(&effect->hyoga.ground_scale, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&effect->hyoga.spin_scale, narrow_width, height, narrow_depth,
               0.0F);
    // @hack redundant: the spins and their steps cleared before each is set
    floats4_set(&effect->hyoga.first_spin, 0.0F, 0.0F, 0.0F, 0.0F);
    effect->hyoga.first_spin = random_fraction() * TURN_RADIANS;
    effect->hyoga.first_spin_step =
        (random_fraction() * 0.6F + 0.4F) * (TURN_RADIANS / 32);
    effect->hyoga.second_spin = random_fraction() * TURN_RADIANS;
    effect->hyoga.second_spin_step =
        (random_fraction() * 0.6F + 0.4F) * (TURN_RADIANS / 32);
    if (effect->variant >= 2) {
        effect->hyoga_words.burst_age = 12;
        effect->hyoga_words.burst_pieces = 30;
        effect->hyoga_words.impact_age = 5;
        effect->hyoga_words.burst_delay = 0;
        effect->hyoga_words.burst_count = 0;
        vector_set(&effect->hyoga.rising_scale, 2.0F, 3.0F, 2.0F, 0.0F);
    }
    unit_ground_normals_get(0, &effect->hyoga.rest_normal.x,
                            effect->other - units);
    int index = unit - units;
    effect_sound(EFFECT_HYOGA, EFFECT_HYOGA_START_FIRST_SOUND,
                 &effect->other->positions[0], index, 0);
    effect_sound(EFFECT_HYOGA, EFFECT_HYOGA_START_SECOND_SOUND,
                 &effect->other->positions[0], index, 0);
    if (effect->level >= 3) {
        screen_shade_track_add(4, 2, 240, 10);
    } else {
        screen_shade_track_add(4, 2, 170, 10);
    }
}

// the level goes in variant, and Effect.level stays 0
void effect_hyoga_pieces_start(Effect *effect, Unit *unit)
{
    short level;
    int count;
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (!unit->contacts[0].pairs[i].used) {
            continue;
        }
        Unit *other = &units[unit->contacts[0].pairs[i].other];
        if (other->family == UNIT_ITEM &&
            (other->kind == ITEM_HYOGA_1 || other->kind == ITEM_HYOGA_2 ||
             other->kind == ITEM_HYOGA_3)) {
            effect->other = other;
            switch (other->kind) {
            case ITEM_HYOGA_1:
                level = 1;
                count = 1;
                break;
            case ITEM_HYOGA_2:
                level = 2;
                count = 3;
                break;
            case ITEM_HYOGA_3:
                level = 3;
                count = 3;
                break;
            }
            break;
        }
    }
    if (!effect->other) {
        effect_release(effect);
        return;
    }
    effect->bound = 1;
    effect->unit = unit;
    effect->model = effect->other->model;
    effect->animates = 0;
    effect->life = 65;
    effect->variant = level;
    short part_count = model_part_count(unit->model);
    floats3_copy(&effect->position.x, &unit->points[0].x);
    effect->hyoga_pieces.placement_count = count;
    effect->hyoga_pieces.pad_4 = 0.0F;
    effect->hyoga_pieces.first_share = random_fraction();
    effect->hyoga_pieces.second_share = random_fraction();
    Vector *placement = effect->hyoga_pieces.placements;
    for (int i = 0; i < count; i++, placement++) {
        placement->z = random_fraction() * HALF_TURN_RADIANS;
        placement->w = random_fraction() * HALF_TURN_RADIANS;
        placement->x = rand() % 4;
        placement->y = rand() % part_count;
    }
    if (level >= 3) {
        short variant = EFFECT_IMPACT_CHARGE_TILTED;
        effect_request(EFFECT_IMPACT, unit, &variant, 0);
    }
}

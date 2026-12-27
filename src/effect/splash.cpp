// the splashes, rings and drops of a unit's water points, and its wake rings

#include <math.h>
#include <stdlib.h>
#include "character/info.h"
#include "character/move.h"
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "effect/splash.h"
#include "file/loaded.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_word.h"
#include "math/random.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "unit/unit.h"

// each list but the empty one has the name of the first kind that uses it
short unit_water_points_none[2] = {
#include "effect/splash/unit_water_points_none.inc"
};

short unit_water_points_ryu[6] = {
#include "effect/splash/unit_water_points_ryu.inc"
};

short unit_water_points_kage[4] = {
#include "effect/splash/unit_water_points_kage.inc"
};

short unit_water_points_fish[8] = {
#include "effect/splash/unit_water_points_fish.inc"
};

short *unit_water_points[WATER_POINT_KINDS] = {
#include "effect/splash/unit_water_points.inc"
};

// the height of the last splash of a point going in or out. nothing reads it
float water_surface_height = 0.0F;

void unit_water_points_sync(Unit *unit)
{
    EffectUnitInWaterRecord *record =
        (EffectUnitInWaterRecord *)unit_effect_record(unit,
                                                      EFFECT_UNIT_IN_WATER);
    if (!record) {
        return;
    }
    if (unit->kind >= WATER_POINT_KINDS) {
        return;
    }
    short *ids = unit_water_points[unit->kind];
    if (*ids == -1) {
        return;
    }
    unsigned char *kinds = record->volume_kinds;
    do {
        Vector point;
        vector_copy3(&point, &unit->points[*ids]);
        *kinds++ = volume_kind(&point.x);
        ids++;
    } while (*ids != -1);
}

// sounds in common_bank
#define ENTRY_SOUND 0x62
// first of three ground splash sounds for each water depth
#define DEEP_RING_SOUND 0x2b
#define SHALLOW_RING_SOUND 0x1a
#define SPLASH_VOLUME_SOUND 0x69 // ground splash sound in VOLUME_SPLASH

// the squares of speeds in units a step
#define LARGE_SPLASH_SPEED_SQUARED 0.011F
#define GROUND_SPLASH_SPEED_SQUARED 0.0006F
#define TEST_DEPTH 0.05F // below a water point, where its volume is tested
// a ground splash needs the tested spot less than this above the ground
#define GROUND_SPLASH_HEIGHT 0.1F
#define GROUND_SPLASH_WAIT 30 // the calls until the point's next one
#define DEEP_WATER 0.5F // larger ground splashes beyond this depth
// ground probe depth, also used if the probe misses
#define DEPTH_PROBE 1.0F

void unit_splashes_step(Unit *unit)
{
    Vector spread;
    int sounded = 0;
    int entered = 0;
    CharacterInfo *info = &character_infos[unit->record];
    // @hack redundant: the test of info, which is never null
    if (!info) {
        return;
    }
    EffectUnitInWaterRecord *record =
        (EffectUnitInWaterRecord *)unit_effect_record(unit,
                                                      EFFECT_UNIT_IN_WATER);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    if (unit->kind >= WATER_POINT_KINDS) {
        return;
    }
    int index = unit - units;
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: the position, model and meshes each splash sets again
    vector_copy3(&particle.position, &unit->positions[0]);
    particle.model = list->model;
    particle.meshes = list->meshes;
    float speed_squared = vector_length_squared(&unit->velocities[0]);
    // @hack redundant: the last step's speed, which nothing reads
    vector_length_squared(&unit->velocities[1]);
    // @hack redundant: a velocity that only an EFFECT_WATER_RING takes, and
    // never uses
    Vector move;
    vector_set(&move, 0.0F, 0.002F, 0.0F, 1.0F);
    particle.velocity.x = move.x;
    particle.velocity.y = move.y;
    particle.velocity.z = move.z;
    short *ids = unit_water_points[unit->kind];
    float ground = info->stage_point.y;
    if (*ids == -1) {
        return;
    }
    unsigned char *kinds = record->volume_kinds;
    short *wait = record->waits;
    Vector up;
    Vector to_top;
    do {
        Vector at;
        vector_copy3(&at, &unit->points[*ids]);
        at.y -= TEST_DEPTH;
        unsigned char volume = volumes_kind_at_up_y(&at.x, &up, &to_top);
        if (volume == VOLUME_WATER || *kinds == VOLUME_WATER ||
            volume == VOLUME_SPLASH || *kinds == VOLUME_SPLASH) {
            Vector below;
            Vector hit;
            Vector normal;
            float distance;
            unsigned short surface;
            float depth;
            vector_copy3(&below, &at);
            below.y -= DEPTH_PROBE;
            if (probe_segment(0, &at.x, &below.x, &hit, &normal, &distance,
                              &surface)) {
                below.x = at.x;
                below.z = at.z;
                // @bug uninitialized: to_top is only set inside a volume. for a
                // point that has left the water it is an earlier point's, or
                // unset. the depth and the ground splash's height take it
                below.y = to_top.y + at.y;
                depth = vector_distance(&below, &hit);
            } else {
                depth = DEPTH_PROBE;
            }
            vector_copy3(&particle.position, &at);
            if ((*kinds == VOLUME_PLAIN && volume == VOLUME_WATER) ||
                (*kinds == VOLUME_WATER && volume == VOLUME_PLAIN)) {
                // @bug logic: entered stays set for the points after this one,
                // so a point that goes out then splashes as if it went in
                //
                // @hack redundant: the code tests for entry twice. a local
                // could keep the first result
                if (*kinds == VOLUME_PLAIN && volume == VOLUME_WATER) {
                    entered = 1;
                }
                float height;
                if (entered) {
                    if (unit->move_class == MOVE_CLASS_KEPT_ON_REST &&
                        sounded != 1) {
                        effect_sound(EFFECT_SPLASH, ENTRY_SOUND,
                                     &unit->points[*ids], index, surface);
                        sounded = 1;
                    }
                    particle.color = color_pack(effect_colors[SPLASH_COLOR]);
                    particle.fall = 0.0F;
                    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
                    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
                    // @hack redundant: volume could replace this second test
                    if (volumes_kind_at_up_y(&at.x, &up, &to_top) ==
                        VOLUME_WATER) {
                        vector_add(&at, &at, &to_top);
                        particle.position.x = at.x;
                        particle.position.z = at.z;
                        water_surface_height = at.y;
                        height = at.y;
                    } else {
                        height = particle.position.y;
                    }
                    if (speed_squared > LARGE_SPLASH_SPEED_SQUARED ||
                        unit->move_class == MOVE_CLASS_KEPT_ON_REST) {
                        ParticleList *splash = meshes_splash_particles;
                        particle.position.y = height - 0.1F;
                        particle.kind = EFFECT_SPLASH;
                        particle.buffered = 1;
                        particle.life = splash->meshes->life;
                        particle.mesh = splash->meshes->first;
                        particle.model = splash->model;
                        particle.meshes = splash->meshes;
                        vector_set(&particle.size, 1.05F, 1.05F, 1.05F, 0.0F);
                        particle.alpha = 0.85F;
                        particle.color &= 0xffffff;
                        particle.color |=
                            (unsigned int)(unsigned char)FLOAT_WORD(
                                (particle.alpha * 255.0F))
                            << 24;
                        particle_emit(splash, &particle, &spread.x);
                        vector_set(&spread, 0.5F, 0.5F, 0.5F, 1.0F);
                        particle.buffered = 0;
                        particle.trail_count = 1;
                        particle.life = 40;
                        particle.color = color_pack(effect_colors[DROPS_COLOR]);
                        particle.fall = 0.45F;
                        particle.kind = EFFECT_WATER_DROPS;
                        particle.model = default_points->model;
                        particle.meshes = default_points->meshes;
                        for (int i = 0; i < 70; i++) {
                            move.x = (random_fraction() - 0.5F) * 0.66F;
                            move.y = random_fraction();
                            move.z = (random_fraction() - 0.5F) * 0.66F;
                            vector_normalize(&move, &move);
                            vector_scale(&move, &move, 0.075F);
                            vector_copy3(&particle.velocity, &move);
                            particle_emit(default_points, &particle, &spread.x);
                        }
                        // EFFECT_WATER_RING takes the water point's index in
                        // position.w
                        //
                        // @hack redundant: the fields set here and for the
                        // ground splash's ring, but for the position. the
                        // effect uses nothing else
                        ParticleList *ring = grow_fade_particles;
                        particle.buffered = 1;
                        particle.kind = EFFECT_WATER_RING;
                        particle.position.w = *ids;
                        particle.life = ring->meshes->life;
                        particle.color =
                            color_pack(effect_colors[SPLASH_COLOR]);
                        particle.mesh = ring->meshes->first;
                        particle.fall = 0.0F;
                        particle.model = ring->model;
                        particle.meshes = ring->meshes;
                        vector_set(&particle.size, 2.0F, 2.0F, 2.0F, 0.0F);
                        ring->wind = 0.0F;
                        effect_start(EFFECT_WATER_RING, unit, &particle, 0);
                        water_surface_height = at.y;
                    } else {
                        ParticleList *splash = meshes_small_splash_particles;
                        particle.position.y = height - 0.05F;
                        particle.buffered = 1;
                        particle.kind = EFFECT_SMALL_SPLASH;
                        particle.life = splash->meshes->life;
                        particle.mesh = splash->meshes->first;
                        particle.model = splash->model;
                        particle.meshes = splash->meshes;
                        vector_set(&particle.size, 0.55F, 0.55F, 0.55F, 0.0F);
                        particle.alpha = 0.75F;
                        particle.color &= 0xffffff;
                        particle.color |=
                            (unsigned int)(unsigned char)FLOAT_WORD(
                                (particle.alpha * 255.0F))
                            << 24;
                        particle_emit(splash, &particle, &spread.x);
                        vector_set(&move, 0.007F, 1.0F, 0.007F, 1.0F);
                        vector_normalize(&move, &move);
                        vector_scale(&move, &move, 0.035F);
                        vector_copy3(&particle.velocity, &move);
                        particle.buffered = 0;
                        particle.trail_count = 1;
                        particle.life = 40;
                        particle.color = color_pack(effect_colors[DROPS_COLOR]);
                        particle.fall = 0.3F;
                        particle.kind = EFFECT_WATER_DROPS;
                        particle.model = default_points->model;
                        particle.meshes = default_points->meshes;
                        vector_set(&spread, 0.75F, 0.75F, 0.75F, 1.0F);
                        for (int i = 0; i < 30; i++) {
                            particle_emit(default_points, &particle, &spread.x);
                        }
                        water_surface_height = at.y;
                    }
                } else {
                    // probe 0.5 below the position from two steps ago. if the
                    // probe misses, keep the splash at the current test point
                    vector_copy3(&at, &unit->point_history[*ids].before_last);
                    at.y -= 0.5F;
                    if (volumes_kind_at_up_y(&at.x, &up, &to_top) ==
                        VOLUME_WATER) {
                        vector_add(&at, &at, &to_top);
                        vector_copy3(&particle.position, &at);
                        water_surface_height = at.y;
                    }
                    ParticleList *splash = meshes_small_splash_particles;
                    particle.buffered = 1;
                    particle.kind = EFFECT_SMALL_SPLASH;
                    particle.life = splash->meshes->life;
                    particle.mesh = splash->meshes->first;
                    particle.color = color_pack(effect_colors[SPLASH_COLOR]);
                    particle.fall = 0.0F;
                    particle.model = splash->model;
                    particle.meshes = splash->meshes;
                    vector_set(&particle.size, 0.55F, 0.55F, 0.55F, 0.0F);
                    particle.alpha = 0.75F;
                    particle.color &= 0xffffff;
                    particle.color |= (unsigned int)(unsigned char)FLOAT_WORD(
                                          (particle.alpha * 255.0F))
                                      << 24;
                    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
                    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
                    particle_emit(splash, &particle, &spread.x);
                }
            }
            if (*wait <= 0 && at.y - ground < GROUND_SPLASH_HEIGHT &&
                at.y - ground > 0.0F) {
                vector_subtract(&move, &unit->positions[0],
                                &unit->positions[1]);
                float moved = vector_length(&move);
                if (speed_squared > GROUND_SPLASH_SPEED_SQUARED) {
                    // @bug logic: when a point enters or leaves water, at
                    // already lies on the surface. applying the offset twice
                    // lifts the ring and splash above the water
                    at.y += to_top.y;
                    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
                    if (volume != VOLUME_SPLASH) {
                        ParticleList *ring = grow_fade_particles;
                        vector_copy3(&particle.position, &at);
                        particle.buffered = 1;
                        particle.kind = EFFECT_WATER_RING;
                        particle.position.w = *ids;
                        particle.life = ring->meshes->life;
                        particle.color =
                            color_pack(effect_colors[SPLASH_COLOR]);
                        // @bug logic: motion increases size, but
                        // EFFECT_WATER_RING never receives it. the ring stays
                        // the same size
                        float size = moved * 20.0F + 2.0F;
                        particle.mesh = ring->meshes->first;
                        particle.fall = 0.0F;
                        particle.model = ring->model;
                        particle.meshes = ring->meshes;
                        vector_set(&particle.size, size, size, size, 0.0F);
                        ring->wind = 0.0F;
                        effect_start(EFFECT_WATER_RING, unit, &particle, 0);
                        if (sounded != 1) {
                            if (depth > DEEP_WATER) {
                                int roll = rand();
                                effect_sound(
                                    EFFECT_SPLASH, roll % 3 + DEEP_RING_SOUND,
                                    &unit->points[*ids], index, surface);
                            } else {
                                int roll = rand();
                                effect_sound(EFFECT_SPLASH,
                                             roll % 3 + SHALLOW_RING_SOUND,
                                             &unit->points[*ids], index,
                                             surface);
                            }
                            sounded = 1;
                        }
                    } else {
                        if (sounded != 1) {
                            effect_sound(EFFECT_SPLASH, SPLASH_VOLUME_SOUND,
                                         &unit->points[*ids], index, surface);
                            sounded = 1;
                        }
                    }
                    *wait = GROUND_SPLASH_WAIT;
                    particle.buffered = 1;
                    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
                    particle.fall = 0.0F;
                    particle.color = color_pack(effect_colors[DROPS_COLOR]);
                    if (depth > DEEP_WATER) {
                        vector_set(&particle.size, 2.05F, 2.05F, 2.05F, 0.0F);
                        particle.alpha = 0.85F;
                    } else {
                        vector_set(&particle.size, 0.55F, 0.55F, 0.55F, 0.0F);
                        particle.alpha = 0.75F;
                    }
                    particle.color &= 0xffffff;
                    particle.color |= (unsigned int)(unsigned char)FLOAT_WORD(
                                          (particle.alpha * 255.0F))
                                      << 24;
                    particle.kind = EFFECT_SMALL_SPLASH;
                    ParticleList *splash = meshes_small_splash_particles;
                    particle.mesh = splash->meshes->first;
                    particle.life = splash->meshes->life;
                    particle.model = splash->model;
                    particle.meshes = splash->meshes;
                    splash->wind = 0.0F;
                    particle_emit(splash, &particle, &spread.x);
                }
            }
        }
        *kinds = volume;
        if (*wait > 0) {
            (*wait)--;
        }
        wait++;
        kinds++;
        ids++;
    } while (*ids != -1);
}

// a volume this far above the unit stops its wake
#define WAKE_CLEAR_HEIGHT 1.0F
// probe WAKE_TEST_DEPTH below the water point. compare the squared distance
// from that probe position to the surface with WAKE_DEEPEST_SQUARED
#define WAKE_TEST_DEPTH 0.3F
#define WAKE_DEEPEST_SQUARED 0.5F
// wait 20 to 29 calls between rings, minus 10 for each 1.0 of size above
// WAKE_SIZE_LEAST
#define WAKE_WAIT 20
#define WAKE_WAIT_SPREAD 10
#define WAKE_SIZE_LEAST 2.0F

void unit_wake_ripples(Unit *unit)
{
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    EffectUnitInWaterRecord *record =
        (EffectUnitInWaterRecord *)unit_effect_record(unit,
                                                      EFFECT_UNIT_IN_WATER);
    if (!record) {
        return;
    }
    if (unit->kind >= WATER_POINT_KINDS) {
        return;
    }
    Particle particle;
    // @hack redundant: the unit's position, which particle_reset clears
    floats3_copy(particle.motion_floats[0], unit->position);
    grow_fade_particles->wind = 0.0F;
    particle_reset(&particle);
    particle.buffered = 1;
    particle.kind = EFFECT_WATER_RING;
    particle.color = color_pack(effect_colors[SPLASH_COLOR]);
    particle.meshes = grow_fade_particles->meshes;
    particle.mesh = particle.meshes->first;
    particle.life = particle.meshes->life;
    particle.model = model;
    particle.fall = 0.0F;
    // @hack redundant: particle_reset already cleared velocity
    Vector move;
    vector_set(&move, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.velocity.x = move.x;
    particle.velocity.y = move.y;
    particle.velocity.z = move.z;
    short *ids = unit_water_points[unit->kind];
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    Vector at;
    vector_copy3(&at, &unit->positions[0]);
    at.y += WAKE_CLEAR_HEIGHT;
    if (volume_kind(&at.x)) {
        return;
    }
    for (int i = 0; *ids != -1; i++, ids++) {
        vector_copy3(&at, &unit->points[*ids]);
        at.y -= WAKE_TEST_DEPTH;
        Vector up;
        Vector to_top;
        unsigned char volume = volumes_kind_at_up_y(&at.x, &up, &to_top);
        float depth_squared = vector_dot_inline(&to_top, &to_top);
        if (volume == VOLUME_WATER && record->waits[i] <= 0 &&
            depth_squared <= WAKE_DEEPEST_SQUARED) {
            vector_subtract(&move, &unit->positions[0], &unit->positions[1]);
            float moved_squared = vector_dot_inline(&move, &move);
            at.y += to_top.y;
            at.y -= random_fraction() * 0.05F;
            vector_copy3(&particle.position, &at);
            particle.position.w = *ids;
            particle.size_floats[3] = 0.0F;
            particle.angles.y = QUARTER_TURN_RADIANS;
            float size = sqrt(moved_squared) * 40.0F + WAKE_SIZE_LEAST;
            particle.size_floats[0] = size;
            particle.size_floats[1] = size;
            particle.size_floats[2] = size;
            particle_emit(grow_fade_particles, &particle, &spread.x);
            record->waits[i] = rand() % WAKE_WAIT_SPREAD -
                               float_to_int((size - WAKE_SIZE_LEAST) * 10.0F) +
                               WAKE_WAIT;
        }
        short wait = record->waits[i];
        if (wait > 0) {
            record->waits[i] = wait - 1;
        }
    }
}

void unit_water_entry_emit(Unit *unit)
{
    if (point_in_water(unit->position) &&
        !point_in_water(unit->position_before)) {
        effect_water_entry_emit(unit);
    }
}

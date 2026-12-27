// scene effects for scenes 3 and 15, lighting for scene 43 and
// effect_light_colors

#include <d3d8types.h>
#include <stdlib.h>
#include "effect/effect.h"
#include "effect/scene.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "scene/scene.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "effect/scene/values.inc"

void scene_3_effects_step(void);
void scene_15_effects_step(void);
void scene_43_effects_step(void);
// @hack link: give scene 59 an empty step and a case instead of omitting both.
// they keep scene_effects_step out of line in effect_systems_step
static void scene_59_effects_step(void)
{
}

float scene_43_light_level = SCENE_43_LIGHT_LEVEL_INITIAL;

D3DVECTOR effect_light_colors[6] = {
#include "effect/scene/effect_light_colors.inc"
};

void scene_effects_step(void)
{
    if (scene_is_playing()) {
        switch (scene_current) {
        case 3:
            scene_3_effects_step();
            break;
        case 15:
            scene_15_effects_step();
            break;
        case 43:
            scene_43_effects_step();
            break;
        case 59:
            scene_59_effects_step();
            break;
        }
    }
}

#define SCENE_3_START 4
#define SCENE_3_PARTICLES 10

// an impact, a light and a spray of sparks above and ahead of unit 3, whose
// kind sets the sparks' colour
void scene_3_effects_step(void)
{
    if (scene_clock != SCENE_3_START) {
        return;
    }
    Vector point;
    Vector along;
    Vector spread;
    EffectImpactStart start;
    Particle params;
    // in unit 3's space
    vector_set(&point, 0.0F, 1.35F, 0.4F, 1.0F);
    vector_set(&along, 0.0F, 0.45F, 0.8F, 1.0F);
    particle_reset(&params);
    vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
    params.life = 15;
    params.color = color_pack(effect_colors[1]);
    params.fall = 1.2F;
    params.kind = EFFECT_PARRY;
    params.trail_count = 5;
    params.effect_unit = &units[3];
    matrix_load_at(&units[3].matrices[0], units[3].position);
    matrix_transform_point(&matrix_current, &start.position.x, &point.x);
    matrix_transform_direction(&matrix_current, &start.direction.x, &along.x);
    vector_set_length(&start.direction, &start.direction, 0.1F);
    start.variant = EFFECT_IMPACT_DIRECTED_FLASH;
    effect_start(EFFECT_IMPACT, &units[4], &start, 0);
    floats3_copy(&params.position.x, &start.position.x);
    floats3_copy(&params.velocity.x, &start.direction.x);
    for (int i = 0; i < params.trail_count; i++) {
        floats3_copy(&params.trail[i].x, &params.position.x);
    }
    for (int i = 0; i < SCENE_3_PARTICLES; i++) {
        particle_emit(trail_particles, &params, &spread.x);
    }
    PointLight light;
    light.color_vector = effect_light_colors[0];
    floats3_copy(light.position, &params.position.x);
    light.attenuation[0] = 0.0F;
    light.attenuation[1] = 0.3F;
    light.attenuation[2] = 0.1F;
    light.range = 2.0F;
    light.priority = 0;
    light.group = 1;
    effect_light_take(&light, 9);
}

#define SCENE_15_FIRST_BURST 3569
#define SCENE_15_SECOND_BURST 4308
#define SCENE_15_BURST_STEPS 5
#define SCENE_15_FIRST_STRIP_PARTICLES 5
#define SCENE_15_SECOND_STRIP_PARTICLES 3
#define SCENE_15_FADE_PARTICLES 2
#define SCENE_15_CLIMB_LEAST (TURN_RADIANS / 8)

// two bursts of sparks off the ITEM_HAM, each with a light as it starts
void scene_15_effects_step(void)
{
    // in the part's space
    Vector ahead = {0.0F, 0.0F, 0.7F, 1.0F};
    Vector side = {-1.0F, 0.0F, 0.7F, 1.0F};
    Unit *unit;
    int i;
    // @hack spelling: advance unit alongside i and test i >= UNITS in the loop
    // body instead of using units[i] and testing i after a bounded loop
    for (i = 0, unit = units;; i++, unit++) {
        if (i >= UNITS) {
            return;
        }
        if (unit->family == UNIT_ITEM && unit->kind == ITEM_HAM) {
            break;
        }
    }
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    Vector point;
    matrix_transform_point(&matrix_current, &point.x, &ahead.x);
    matrix_transform_point(&matrix_current, &side.x, &side.x);
    vector_subtract(&side, &side, &point);
    vector_normalize(&side, &side);
    if (scene_clock == SCENE_15_FIRST_BURST) {
        // @hack spelling: set the EffectLightStart members out of declaration
        // order here and below
        EffectLightStart start;
        start.preset = EFFECT_LIGHT_PRESET_YELLOW;
        start.group = 0;
        start.priority = 0;
        start.unk_0 = 0;
        start.steps = 9;
        // @bug logic: ahead gives the position in part space. using it here and
        // below puts the light near the world origin. point gives the same
        // position in world space, near the ITEM_HAM
        effect_start_at(EFFECT_POINT_LIGHT, &ahead.x, &start, 0, 0);
    }
    if (scene_clock >= SCENE_15_FIRST_BURST &&
        scene_clock < SCENE_15_FIRST_BURST + SCENE_15_BURST_STEPS) {
        Particle params;
        Vector spread;
        Vector direction;
        particle_reset(&params);
        params.fall = 1.2F;
        params.kind = EFFECT_WEAPON_SPARKS;
        vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
        params.fades_near = 0;
        // @hack redundant: particle_reset's color set again, here and below
        params.color = 0xffffffff;
        params.trail_count = 3;
        params.model = effect_tracer_strips->model;
        params.meshes = effect_tracer_strips->meshes;
        floats3_copy(&params.position.x, &point.x);
        params.position.x += (RANDOM_FRACTION() - 0.5F) * 0.1F;
        params.position.z += (RANDOM_FRACTION() - 0.5F) * 0.1F;
        for (int k = 0; k < params.trail_count; k++) {
            floats3_copy(&params.trail[k].x, &params.position.x);
        }
        for (int k = 0; k < SCENE_15_FIRST_STRIP_PARTICLES; k++) {
            params.life = rand() % 10 + 15;
            vector_random_cone(&direction, &side, 1.0F, SCENE_15_CLIMB_LEAST);
            vector_scale(&params.velocity, &direction, 0.1F);
            particle_emit(effect_tracer_strips, &params, &spread.x);
        }
        // these leave with the last strip's velocity, and scatter by it
        fade_particles->model = (Model *)loaded_files[LOADED_MODEL].data;
        params.fall = 0.8F;
        params.kind = EFFECT_BLADE_SPARKS;
        params.color = 0xffffffff;
        params.model = fade_particles->model;
        params.meshes = fade_particles->meshes;
        params.mesh = params.meshes->first;
        params.life = params.meshes->life;
        vector_scale(&spread, &params.velocity, 10.0F);
        for (int k = 0; k < SCENE_15_FADE_PARTICLES; k++) {
            float size = random_fraction() * 0.4F;
            size += 0.4F;
            params.size_floats[0] = size;
            params.size_floats[1] = size;
            params.size_floats[2] = size;
            params.size_floats[3] = 0.0F;
            particle_emit(fade_particles, &params, &spread.x);
        }
    }
    if (scene_clock == SCENE_15_SECOND_BURST) {
        EffectLightStart start;
        start.preset = EFFECT_LIGHT_PRESET_YELLOW;
        start.group = 0;
        start.priority = 0;
        start.unk_0 = 0;
        start.steps = 9;
        effect_start_at(EFFECT_POINT_LIGHT, &ahead.x, &start, 0, 0);
    }
    if (scene_clock >= SCENE_15_SECOND_BURST &&
        scene_clock < SCENE_15_SECOND_BURST + SCENE_15_BURST_STEPS) {
        // @hack link: repeat the code for the first burst instead of using one
        // function for both bursts. one more function renumbers the globals,
        // which changes trail_haze_queue
        Particle params;
        Vector spread;
        Vector direction;
        particle_reset(&params);
        params.fall = 1.2F;
        params.kind = EFFECT_WEAPON_SPARKS;
        vector_set(&spread, 1.0F, 1.0F, 1.0F, 1.0F);
        params.fades_near = 0;
        params.color = 0xffffffff;
        params.trail_count = 3;
        params.model = effect_tracer_strips->model;
        params.meshes = effect_tracer_strips->meshes;
        floats3_copy(&params.position.x, &point.x);
        params.position.x += (RANDOM_FRACTION() - 0.5F) * 0.1F;
        params.position.z += (RANDOM_FRACTION() - 0.5F) * 0.1F;
        for (int k = 0; k < params.trail_count; k++) {
            floats3_copy(&params.trail[k].x, &params.position.x);
        }
        for (int k = 0; k < SCENE_15_SECOND_STRIP_PARTICLES; k++) {
            params.life = rand() % 10 + 15;
            vector_random_cone(&direction, &side, 1.0F, SCENE_15_CLIMB_LEAST);
            vector_scale(&params.velocity, &direction, 0.1F);
            particle_emit(effect_tracer_strips, &params, &spread.x);
        }
        fade_particles->model = (Model *)loaded_files[LOADED_MODEL].data;
        params.fall = 0.8F;
        params.kind = EFFECT_BLADE_SPARKS;
        params.color = 0xffffffff;
        params.model = fade_particles->model;
        params.meshes = fade_particles->meshes;
        params.mesh = params.meshes->first;
        params.life = params.meshes->life;
        vector_scale(&spread, &params.velocity, 10.0F);
        for (int k = 0; k < SCENE_15_FADE_PARTICLES; k++) {
            float size = random_fraction() * 0.4F;
            size += 0.4F;
            params.size_floats[0] = size;
            params.size_floats[1] = size;
            params.size_floats[2] = size;
            params.size_floats[3] = 0.0F;
            particle_emit(fade_particles, &params, &spread.x);
        }
    }
}

// the steps between which scene 43's light falls, and the level it falls to
#define SCENE_43_DIM_START 360
#define SCENE_43_DIM_END 540
#define SCENE_43_DIM_LEVEL 0.1F

void scene_43_effects_step(void)
{
    float level;
    if (scene_clock <= SCENE_43_DIM_START) {
        level = 1.0F;
    } else if (scene_clock < SCENE_43_DIM_END) {
        // @hack redundant: the steps past SCENE_43_DIM_START cast to int
        level =
            (1.0F - (float)(int)(scene_clock - SCENE_43_DIM_START) *
                        (1.0F / (SCENE_43_DIM_END - SCENE_43_DIM_START - 1))) *
                (1.0F - SCENE_43_DIM_LEVEL) +
            SCENE_43_DIM_LEVEL;
    } else {
        level = SCENE_43_DIM_LEVEL;
    }
    scene_43_light_level = level;
}

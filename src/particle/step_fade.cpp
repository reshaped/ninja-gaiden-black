// the steps that fade particles over their lives, and grow, slow or bounce
// them. one lays decals

#include <math.h>
#include "camera/view.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "effect/decal.h"
#include "effect/effect.h"
#include "effect/run.h"
#include "file/loaded.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "sound/play.h"
#include "system/compiler.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "particle/step_fade/values.inc"

// what EFFECT_S_DOK and EFFECT_DOKU grow by a step, and the share of their
// velocity they keep a step as they fade
float grow_damped_growth = GROW_DAMPED_GROWTH_INITIAL;
float grow_damped_drag = GROW_DAMPED_DRAG_INITIAL;

// the same two for EFFECT_SUMAU
float grow_damped_sumau_growth = GROW_DAMPED_SUMAU_GROWTH_INITIAL;
float grow_damped_sumau_drag = GROW_DAMPED_SUMAU_DRAG_INITIAL;

void particle_step_fade(ParticleList *list, Particle *particle)
{
    // @hack type: store progress in a double instead of a float
    double progress = particle_progress(particle);
    float fade = 1.0F - (float)progress;
    particle->alpha = level_clamp(particle_color_alpha(particle) * fade);
    switch (particle->kind) {
    case EFFECT_DA_RAIL: {
        float size = particle->size.w * fade;
        vector_set_xyz(&particle->size, size, size, size);
        break;
    }
    case EFFECT_FU_SYURI:
        if (++particle->mesh > 0x32) {
            particle->mesh = 0x29;
        }
        break;
    case EFFECT_BULLET_BURST:
        particle->size.x += 0.01F;
        particle->size.y += 0.05F;
        particle->size.z += 0.01F;
        break;
    }
}

void particle_step_decal_at_hit(ParticleList *list, Particle *particle)
{
    float progress = particle_progress(particle);
    particle->alpha =
        level_clamp((1.0F - progress) * particle_color_alpha(particle));
    vector_scale(&particle->velocity, &particle->velocity, 0.92F);
    switch (particle->kind) {
    case EFFECT_PART_SPURT: {
        Vector forward;
        vector_normalize(&forward, &particle->velocity);
        Vector toward;
        vector_subtract(&toward, &camera.position, &particle->position);
        Vector side;
        vector_cross_inline(&side, &forward, &toward);
        vector_normalize(&side, &side);
        Vector up;
        vector_cross_inline(&up, &side, &forward);
        vector_normalize(&up, &up);
        __declspec(align(16)) Matrix frame;
        matrix_base_get(&frame);
        frame.m[0] = side.x;
        frame.m[1] = side.y;
        frame.m[2] = side.z;
        frame.m[4] = forward.x;
        frame.m[5] = forward.y;
        frame.m[6] = forward.z;
        frame.m[8] = up.x;
        frame.m[9] = up.y;
        frame.m[10] = up.z;
        matrix_angle_radians_xyz(&particle->angles.x, &frame);
        if (particle->mesh < 0x48) {
            particle->mesh++;
        }
        floats3_multiply(particle->motion_floats[2], particle->motion_floats[2],
                         particle->velocity_scale_floats);
        particle->alpha = 1.0F;
        break;
    }
    case EFFECT_DEFEAT: {
        float scale = particle->unit->alpha + 0.2F;
        if (scale > 1.0F) {
            scale = 1.0F;
        } else if (scale < 0.0F) {
            scale = 0.0F;
        }
        particle->alpha *= scale;
        if (!(particle->age & 1) && ++particle->mesh > 0x20) {
            particle_list_remove(list, particle);
        }
        vector_copy3(&particle->last_position, &particle->position);
        particle->last_position.y -= 0.5F;
        break;
    }
    }
    Vector volume_up;
    Vector volume_y;
    Vector point;
    Vector normal;
    float distance;
    unsigned short surface;
    if (particle->collides && (system_state.frame_count & 1)) {
        Unit *met_unit = 0;
        // @bug memory: an EFFECT_DEFEAT particle that left its list above, at
        // its last mesh, is taken off it again here in water.
        // particle_list_remove then writes through its next and previous, now
        // null, and counts the list down twice
        if (volumes_kind_at_up_y(&particle->position.x, &volume_up,
                                 &volume_y) == VOLUME_WATER) {
            particle_list_remove(list, particle);
            return;
        }
        Vector from;
        Vector to;
        if (particle->kind != EFFECT_DEFEAT) {
            from.x = particle->last_position.x;
            from.y = particle->last_position.y;
            from.z = particle->last_position.z;
            to.x = particle->position.x;
            to.y = particle->position.y;
            to.z = particle->position.z;
        } else {
            from.x = particle->position.x;
            from.y = particle->position.y;
            from.z = particle->position.z;
            to.x = particle->last_position.x;
            to.y = particle->last_position.y;
            to.z = particle->last_position.z;
        }
        unsigned char hit = probe_segment(0, &from.x, &to.x, &point, &normal,
                                          &distance, &surface);
        if (!hit) {
            return;
        }
        unsigned short mesh_kind = SURFACE_MESH_KIND_OF(surface);
        if (MESH_KIND_IS_7_TO_12(mesh_kind)) {
            return;
        }
        if (hit != PROBE_STAGE) {
            met_unit = &units[PROBE_OBJECT_INDEX(hit)];
        }
        // @bug memory: the particles hit_effect_start emits from an
        // EFFECT_BLOOD record of plain blood or the CC variant have no unit.
        // decals_step then marks a null unit at each step of the decal's life,
        // and writes before unit_used_by_effects
        decal_add(&normal, &particle->velocity,
                  (Model *)loaded_files[LOADED_MODEL].data, particle->kind,
                  particle->unit, met_unit, &point);
        if (particle->kind != EFFECT_DEFEAT) {
            particle_list_remove(list, particle);
            return;
        }
        particle->collides = 0;
    }
}

#define FADE_STEPS 15
#define SHORT_LIFE 25 // a life below this fades from its start

// @hack link: use __forceinline in place of inline to keep
// particle_fade_damp_grow inline at both calls in particle_step_grow_damped
__forceinline void particle_fade_damp_grow(Particle *particle, float growth,
                                           float damping)
{
    if (particle->life < SHORT_LIFE) {
        // a life below 0 is huge as unsigned, so alpha stays near 1
        particle->alpha =
            1.0F - (1.0F / (unsigned int)particle->life) * (float)particle->age;
        vector_scale(&particle->velocity, &particle->velocity, damping);
    } else if (particle->age > (unsigned int)(particle->life - FADE_STEPS)) {
        particle->alpha = 1.0F - (particle->age - particle->life + FADE_STEPS) *
                                     (1.0F / FADE_STEPS);
        vector_scale(&particle->velocity, &particle->velocity, damping);
    }
    particle->alpha = particle->alpha > 1.0F ? 1.0F : particle->alpha;
    particle->alpha = particle->alpha < 0.0F ? 0.0F : particle->alpha;
    particle->size.x += growth;
    particle->size.y += growth;
    particle->size.z += growth;
}

void particle_step_grow_damped(ParticleList *list, Particle *particle)
{
    // @hack spelling: write out the progress calculation instead of calling
    // particle_progress. an extra pair of parentheses encloses
    // (float)particle->age
    float t = (1.0F / particle->life) * ((float)particle->age);
    particle->color &= 0x00ffffff;
    particle->color |=
        (unsigned int)(unsigned char)FLOAT_WORD(((1.0F - t) * 255.0F)) << 24;
    switch (particle->kind) {
    case EFFECT_S_DOK:
    case EFFECT_DOKU:
        if (particle->kind == EFFECT_S_DOK && !particle->signed_variant) {
            particle->mesh = 9;
        } else if (particle->kind == EFFECT_DOKU && !particle->signed_variant) {
            particle->mesh = 0x3f;
        } else {
            particle_list_remove(list, particle);
            return;
        }
        particle_fade_damp_grow(particle, grow_damped_growth, grow_damped_drag);
        break;
    case EFFECT_SUMAU:
        particle_fade_damp_grow(particle, grow_damped_sumau_growth,
                                grow_damped_sumau_drag);
        break;
    default: {
        float size = t + 0.5F;
        vector_set(&particle->size, size, size, size, 0.0F);
        particle->velocity.x *= particle->velocity_scale.x;
        particle->velocity.y *= particle->velocity_scale.y;
        particle->velocity.z *= particle->velocity_scale.z;
        break;
    }
    }
}

#define RISE_STEPS 40 // EFFECT_TANK_FRONT_JETS rises, then falls
#define EDGE_STEPS 5 // EFFECT_TANK_CHAIN_JETS fades in, then out
// the alphas of EFFECT_GROUND_BURST and EFFECT_GROUND_IMPACT fall by
// OPENING_FADE a step until FADE_AGE, then to 0 over the steps left
#define FADE_AGE 50
#define OPENING_FADE 0.017F

void particle_step_slow_banded(ParticleList *list, Particle *particle)
{
    // a factor for each tenth of the life. the last two go back up from 0.1
    float slowing[10] = {1.0F, 1.0F, 1.0F, 0.8F, 0.5F,
                         0.3F, 0.2F, 0.1F, 0.8F, 0.5F};
    float t = particle_progress(particle);
    float fade = 1.0F - t;
    particle_set_color_alpha(particle, fade);
    particle->alpha = fade;
    Vector scale;
    // @bug memory: EFFECT_TANK's emitters give lives that are not multiples of
    // 10. over the last steps of one, the index passes 9, and velocity is
    // scaled by what lies past slowing on the stack
#ifdef NGB_ARM64
    // slowing ends the frame, so index 10 is particle_list_step's saved ebp.
    // the kernel puts a fiber's stack at 0xd0000000 or above, which as a float
    // is -0x1p33 or beyond. the particle is drawn once more where it is, and
    // the next step takes it out of sight for good
    unsigned int band = particle->life / 10;
    unsigned int tenth = particle->age / band;
    if (tenth >= 10) {
        particle->visible = particle->age == band * 10;
    }
    vector_scale(&scale, &particle->velocity_scale,
                 tenth < 10 ? slowing[tenth] : 0.0F);
#else
    vector_scale(&scale, &particle->velocity_scale,
                 slowing[particle->age / (particle->life / 10)]);
#endif
    floats3_multiply(&particle->velocity.x, &particle->velocity.x, &scale.x);
    float opening_loss = FADE_AGE * OPENING_FADE;
    float fade_from = 1.0F - opening_loss;
    // @hack spelling: group elapsed and length in an Interval instead of two
    // separate ints. both count steps from FADE_AGE
    struct Interval {
        int elapsed;
        int length;
    };
    switch (particle->kind) {
    case EFFECT_TANK:
        switch (particle->signed_variant) {
        case EFFECT_TANK_FRONT_JETS:
            if (particle->age < RISE_STEPS) {
                float gone = particle->signed_age * (1.0F / RISE_STEPS);
                // @hack redundant: _WriteBarrier preserves the first alpha
                // store even though the next store overwrites it
                const struct {
                    float held;
                    float next;
                } alpha = {particle->alpha > 1.0F ? 1.0F : particle->alpha,
                           (1.0F - gone) * 0.35F + 0.4F};
                particle->alpha = alpha.held;
                _WriteBarrier();
                particle->alpha = alpha.next;
                floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                                 &particle->velocity_scale.x);
                particle->fall = -0.01F;
            } else {
                float per_step = 1.0F / (particle->life - RISE_STEPS);
                float gone =
                    level_clamp(per_step * (particle->signed_age - RISE_STEPS));
                particle->alpha = (1.0F - gone) * 0.4F;
                float size = gone * 0.6F + particle->size.w;
                vector_set_xyz(&particle->size, size, size, size);
                particle->fall = 0.32F;
            }
            return;
        case EFFECT_TANK_CHAIN_JETS: {
            if (particle->age < EDGE_STEPS) {
                particle->alpha = particle->signed_age * (1.0F / EDGE_STEPS);
            } else if (particle->age >
                       (unsigned int)(particle->life - EDGE_STEPS)) {
                particle->alpha = 1.0F - (particle->signed_age -
                                          particle->life + EDGE_STEPS) *
                                             (1.0F / EDGE_STEPS);
            } else {
                particle->alpha = 1.0F;
            }
            particle->alpha = particle->unit->alpha * particle->alpha * 0.25F;
            particle->alpha = particle->alpha > 1.0F ? 1.0F : particle->alpha;
            particle->alpha = particle->alpha < 0.0F ? 0.0F : particle->alpha;
            float size = (t * 0.7F + particle->size.w) * 0.25F;
            vector_set_xyz(&particle->size, size, size, size);
            break;
        }
        default: {
            float size = t * 1.2F + particle->size.w;
            vector_set_xyz(&particle->size, size, size, size);
            break;
        }
        }
        break;
    case EFFECT_GROUND_BURST: {
        float size;
        if (particle->age > FADE_AGE) {
            const Interval phase = {particle->signed_age - FADE_AGE,
                                    particle->life - FADE_AGE};
            float per_step = 1.0F / phase.length;
            float growth = per_step * 0.3F;
            float alpha_loss = per_step * fade_from;
            particle->size.w += growth * phase.elapsed;
            size = particle->size.w;
            particle->alpha = fade_from - alpha_loss * phase.elapsed;
            particle->alpha = particle->alpha > 1.0F ? 1.0F : particle->alpha;
            particle->alpha = particle->alpha < 0.0F ? 0.0F : particle->alpha;
        } else {
            t = (float)particle->age;
            particle->size.w += t * 0.004F;
            size = particle->size.w;
            particle->alpha = 1.0F - t * OPENING_FADE;
        }
        vector_set_xyz(&particle->size, size, size, size);
        break;
    }
    case EFFECT_GROUND_IMPACT: {
        float size;
        if (particle->age > FADE_AGE) {
            const Interval phase = {particle->signed_age - FADE_AGE,
                                    particle->life - FADE_AGE};
            float per_step = 1.0F / phase.length;
            float growth = per_step * 0.3F;
            float alpha_loss = per_step * fade_from;
            particle->size.w += growth * phase.elapsed;
            size = particle->size.w;
            particle->alpha = fade_from - alpha_loss * phase.elapsed;
            particle->alpha = particle->alpha > 1.0F ? 1.0F : particle->alpha;
            particle->alpha = particle->alpha < 0.0F ? 0.0F : particle->alpha;
        } else {
            t = (float)particle->age;
            particle->size.w += t * 0.004F;
            size = particle->size.w;
            particle->alpha = 1.0F - t * OPENING_FADE;
        }
        vector_set_xyz(&particle->size, size, size, size);
        break;
    }
    default: {
        float size = t * 0.7F + particle->size.w;
        vector_set_xyz(&particle->size, size, size, size);
        break;
    }
    }
}

void particle_step_grow_loop(ParticleList *list, Particle *particle)
{
    float t = particle_progress(particle);
    float fade = 1.0F - t;
    particle_set_color_alpha(particle, fade);
    particle->alpha = fade;
    float growth = t * 1.5F;
    float size = growth + 0.5F;
    vector_set(&particle->size, size, size, size, 0.0F);
    if (particle->age % 3 == 0 && ++particle->mesh > list->meshes->last) {
        particle->mesh = list->meshes->first;
    }
    if (particle->kind == EFFECT_BREATH) {
        unsigned short unit_kind = particle->unit->kind;
        // @hack spelling: call vector_set for size in each arm instead of once
        // after the conditional
        //
        // @hack spelling: the arm for the other kinds, tested by unit_kind !=
        // CHAR_FURAU, comes before CHAR_FURAU's instead of after it
        if (unit_kind == CHAR_DINO) {
            particle->alpha *= 0.3F;
            size = growth + 1.0F;
            vector_set(&particle->size, size, size, size, 0.0F);
        } else if (unit_kind != CHAR_FURAU) {
            particle->alpha *= 0.2F;
            size = growth + 0.5F;
            vector_set(&particle->size, size, size, size, 0.0F);
        } else {
            particle->alpha *= 0.1F;
            size = growth + 2.0F;
            vector_set(&particle->size, size, size, size, 0.0F);
        }
        floats3_multiply(&particle->velocity.x, &particle->velocity_scale.x,
                         &particle->velocity.x);
    }
}

void particle_step_grow_slowing_meshes(ParticleList *list, Particle *particle)
{
    float t = particle_progress(particle);
    float fade = 1.0F - t;
    particle_set_color_alpha(particle, fade);
    particle->alpha = fade;
    float size = t * 4.3F + 2.3F;
    vector_set(&particle->size, size, size, size, 0.0F);
    floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                     &particle->velocity_scale.x);
    int quarter = (list->meshes->last - list->meshes->first) / 4;
    int period =
        (particle->mesh - list->meshes->first) / quarter + list->meshes->period;
    if (particle->age % period == 0 && ++particle->mesh > list->meshes->last) {
        particle->mesh = list->meshes->first;
    }
}

void particle_step_grow_falling(ParticleList *list, Particle *particle)
{
    float t = particle_progress(particle);
    float fade = (1.0F - t) * 0.7F;
    particle_set_color_alpha(particle, fade);
    particle->alpha = fade;
    floats3_multiply(&particle->velocity.x, &particle->velocity_scale.x,
                     &particle->velocity.x);
    particle->fall += 0.0026F;
    float size = (t * 5.0F + 3.5F) * particle->size.w;
    vector_set(&particle->size, size, size, size, particle->size.w);
    particle->mesh = list->meshes->first + 7;
}

void particle_step_pulse_grow(ParticleList *list, Particle *particle)
{
    float t = particle_progress(particle);
    float alpha;
    if (t < 0.25F) {
        alpha = 0.25F - t;
    } else if (t < 0.5F) {
        // @bug logic: t is reused for the progress through this quarter, and
        // the size below reads it. the size so drops from 8.25 to 7 times the
        // base as the quarter starts, and from 12 to 9.5 as it ends
        t = (t - 0.25F) * 4.0F;
        alpha = sqrt(t) * 0.5F;
    } else {
        alpha = sin(t * HALF_TURN_RADIANS) * 0.5F;
    }
    particle_set_color_alpha(particle, alpha);
    particle->alpha = alpha;
    particle->fall += 0.0026F;
    float size = (t * 5.0F + 7.0F) * particle->size.w;
    vector_set(&particle->size, size, size, size, particle->size.w);
}

void particle_step_grow_to_base(ParticleList *list, Particle *particle)
{
    float t = particle_progress(particle);
    particle->alpha = (((1.0F - t))) * 0.6F;
    floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                     &particle->velocity_scale.x);
    float size = lerp(1.5F, particle->size.w, t);
    vector_set(&particle->size, size, size, size, particle->size.w);
}

void particle_step_grow_fade(ParticleList *list, Particle *particle)
{
    float t = particle_progress(particle);
    float size = t * 1.5F + 2.0F;
    vector_set(&particle->size, size, size, size, 0.0F);
    float fade = 1.0F - t;
    particle_set_color_alpha(particle, fade);
    particle->alpha = fade;
}

#define BOUNCE_SOUND BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_AMY_GUN, 0)

void particle_step_bounce_sound(ParticleList *list, Particle *particle)
{
    int past_life = particle->age - particle->life; // below 0
    particle->alpha = (float)past_life / ((float)past_life - 1.0F);
    if (effects_frame_slow || !(particle->bounce > 0.0F) ||
        !(system_state.frame_count & 1)) {
        return;
    }
    Vector point;
    Vector normal;
    float distance;
    unsigned short surface;
    if (!probe_segment(0, &particle->last_position.x, &particle->position.x,
                       &point, &normal, &distance, &surface)) {
        return;
    }
    Vector back;
    vector_scale(&back, &particle->velocity, -1.0F);
    Vector push;
    vector_scale(&push, &normal, vector_dot(&back, &normal) * 2.0F);
    vector_add(&particle->velocity, &particle->velocity, &push);
    vector_scale(&particle->velocity, &particle->velocity, particle->bounce);
    if (vector_length_squared(&particle->velocity) > 0.004F) {
        particle->velocity.x =
            ((random_fraction() - 0.5F) * 3.0F) * particle->velocity.x;
        particle->velocity.z =
            ((random_fraction() - 0.5F) * 3.0F) * particle->velocity.z;
        particle->spin.z = random_fraction() * (QUARTER_TURN_RADIANS / 2);
        particle->spin.y = random_fraction() * QUARTER_TURN_RADIANS;
    }
    effect_sound(EFFECT_SHELL_CASING, BOUNCE_SOUND, &particle->position,
                 SOUND_NO_UNIT, surface);
}

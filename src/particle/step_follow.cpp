// the steps that fade, drag and flicker particles, grow them by mesh or by
// phase, hold them to a unit's part, swing them and spray them

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "effect/kinds.h"
#include "camera/view.h"
#include "effect/kind_records.h"
#include "effect/record.h"
#include "game/frame.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "particle/spray.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "unit/unit.h"

#define NEAR_OPAQUE 0.995F

static inline void particle_size_grow(Particle *particle, float x, float y)
{
    particle->size.x += x;
    particle->size.y += y;
}
// @hack link: use static __forceinline instead of static inline to keep
// particle_grow_slow_spin inline at every call in particle_step_mesh_growth
static __forceinline void particle_grow_slow_spin(Particle *particle,
                                                  float growth)
{
    particle->size.x += growth;
    particle->size.y += growth;
    particle->spin.z *= 0.95F;
}
// @hack link: use static __forceinline instead of static inline to keep
// particle_wave inline at every call in particle_step_wave
static __forceinline void particle_wave(Particle *particle)
{
    float angle = particle->vars[1].x * 4.0F;
    // @hack redundant: vars[0]'s z advanced, though nothing reads it
    particle->vars[0].z += particle->vars[0].w;
    particle->vars[1].x += particle->vars[2].x;
    particle->size.x += cos(angle) * particle->vars[0].x;
    particle->size.y += sin(particle->vars[1].z * 4.0F) * particle->vars[0].y;
    particle->vars[1].z += particle->vars[2].z;
    particle->alpha = 1.0F - particle_progress(particle);
}

// the play_steps at which a particle at mesh 6 last ran the model's node
int animated_model_stepped_at = 0;

void particle_step_fade_from_peak(ParticleList *list, Particle *particle)
{
    particle->alpha =
        (1.0F - particle_progress(particle)) * particle->peak_alpha;
    floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                     &particle->velocity_scale.x);
    particle_set_color_alpha(particle, particle->alpha);
}

void particle_step_fade_drag(ParticleList *list, Particle *particle)
{
    particle->alpha = level_clamp((1.0F - particle_progress(particle)) *
                                  particle_color_alpha(particle));
    floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                     &particle->velocity_scale.x);
}

#define FLICKER_DRAG_AGE 30
// the greys the colour swings between, out of 255
#define FLICKER_DARKEST 64.0F
#define FLICKER_LIGHTEST 255.0F

void particle_step_flicker(ParticleList *list, Particle *particle)
{
    float alpha = level_clamp((1.0F - particle_progress(particle)) *
                              ((particle->color >> 24) * (1.0F / 255.0F)));
    particle->alpha = alpha;
    if (particle->age < FLICKER_DRAG_AGE) {
        floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                         &particle->velocity_scale.x);
    }
    int period = steps_per_second / 20;
    float per_step = (FLICKER_LIGHTEST - FLICKER_DARKEST) / period;
    float level = ABS(particle->signed_age % (period * 2) - period) * per_step +
                  FLICKER_DARKEST;
    // @hack type: store grey and opacity as doubles and cast both to float
    // instead of using floats throughout
    double grey = float_round(level);
    Vector color;
    color.x = color.y = color.z = (float)grey;
    // @bug logic: the faded alpha becomes the colour's alpha, which the next
    // step fades again. alpha nears 0 long before the life ends
    double opacity = alpha * 255.0F;
    color.w = (float)opacity;
    particle->color = color_pack(&color.x);
    if (particle->age % 4 == rand() % 4) {
        // @hack spelling: calculate the first offset, x, with rand() /
        // (RAND_MAX + 1.0F) instead of calling random_fraction
        float x = (rand() / (RAND_MAX + 1.0F) - 0.5F) * 0.1F;
        float z = (random_fraction() - 0.5F) * 0.1F;
        particle->position.x += x;
        particle->position.z += z;
    }
}

#define DEFEAT_PARTICLE_FADE_DELAY 12

void particle_step_fade_from_one(ParticleList *list, Particle *particle)
{
    // @hack type: use doubles for fade and t in place of floats
    double fade;
    if (particle->kind == EFFECT_BULLET_BURST) {
        floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                         &particle->velocity_scale.x);
        fade = particle_progress(particle);
    } else {
        unsigned int delay =
            particle->kind == EFFECT_DEFEAT ? DEFEAT_PARTICLE_FADE_DELAY : 0;
        if (particle->age < delay) {
            particle->alpha = 1.0F;
            return;
        }
        double t = (particle->age - delay) * (1.0F / (particle->life - delay));
        float color_alpha = particle_color_alpha(particle);
        fade = t * color_alpha;
    }
    float alpha = 1.0F - (float)fade;
    if (alpha > 1.0F) {
        alpha = 1.0F;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
}

void particle_step_mesh_growth(ParticleList *list, Particle *particle)
{
    // @hack spelling: put two extra pairs of parentheses around
    // (float)particle->life. below, write out the progress calculation with
    // (float)(true ? life : 0.0) instead of calling particle_progress
    float life = (((float)particle->life));
    float age = (float)particle->age;
    float alpha =
        level_clamp((1.0F - age * (1.0F / (float)(true ? life : 0.0))) *
                    particle_color_alpha(particle));
    particle->alpha = alpha;
    switch (particle->kind) {
    case EFFECT_ARW03_BLAST:
        switch (particle->mesh) {
        case 20:
        case 21:
            goto grow_even;
        case 23:
        case 24:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 26:
            particle_size_grow(particle, 0.05F, 0.05F);
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 22:
            particle_size_grow(particle, 0.1F, 0.17F);
            break;
        }
        break;
    case EFFECT_DAINA_HIT:
        switch (particle->mesh) {
        case 76:
        case 77:
            particle->alpha = random_fraction();
            floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                             &particle->velocity_scale.x);
            break;
        case EFFECT_DAINA_PINNED_MESH: {
            float life_left = 1.0F - age / life;
            float left;
            memcpy(&left, &life_left, sizeof left);
            particle->alpha = (random_fraction() * 0.75F + 0.25F) * left * 0.1F;
            matrix_push(0);
            matrix_load_at(&particle->unit->matrices[0],
                           particle->unit->position);
            matrix_multiply(
                &particle->unit->matrices[UNIT_OWN_MATRICES +
                                          (int)particle->pinned_part]);
            matrix_current_transform_point(&particle->position.x,
                                           &particle->velocity_scale.x);
            matrix_pop(1);
            break;
        }
        case 81:
            particle_size_grow(particle, 0.1F, 0.1F);
            break;
        case 73:
        case 74:
        case 75:
            goto grow_even;
        }
        break;
    case EFFECT_DAINA_PLAYER:
        if (particle->mesh == EFFECT_DAINA_PINNED_MESH) {
            float life_left = 1.0F - age / life;
            float left;
            memcpy(&left, &life_left, sizeof left);
            particle->alpha = (random_fraction() * 0.75F + 0.25F) * left * 0.1F;
            matrix_push(0);
            matrix_load_at(&particle->unit->matrices[0],
                           particle->unit->position);
            matrix_multiply(
                &particle->unit->matrices[UNIT_OWN_MATRICES +
                                          (int)particle->pinned_part]);
            matrix_current_transform_point(&particle->position.x,
                                           &particle->velocity_scale.x);
            matrix_pop(1);
        }
        break;
    case EFFECT_UFO:
        switch (particle->mesh) {
        case UFO_SCATTER_MESH_A:
        case UFO_SCATTER_MESH_B:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case UFO_SINGLE_MESH:
            particle_size_grow(particle, 0.025F, 0.04F);
            break;
        }
        break;
    case EFFECT_SWAT:
        switch (particle->mesh) {
        case 23:
        case 24:
            particle_size_grow(particle, 0.04F, 0.04F);
            break;
        case 31:
            particle_size_grow(particle, 0.025F, 0.025F);
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 25:
            particle_size_grow(particle, 0.05F, 0.05F);
            break;
        case 26:
            particle_size_grow(particle, 0.05F, 0.085F);
            break;
        case 27:
        case 28:
        case 29:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        }
        break;
    case EFFECT_ARMY:
        switch (particle->mesh) {
        case 34:
            particle_grow_slow_spin(particle, 0.06F);
            break;
        case 35:
            particle_grow_slow_spin(particle, 0.06F);
            break;
        case 38:
            particle_size_grow(particle, 0.024F, 0.024F);
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 33:
            particle_grow_slow_spin(particle, 0.048F);
            particle->alpha = alpha * 0.75F;
            break;
        case 42:
            particle_grow_slow_spin(particle, 0.048F);
            particle->alpha = alpha * 0.75F;
            break;
        case 36:
            particle_size_grow(particle, 0.17F, 0.17F);
            break;
        case 30:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 31:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 32:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 37:
            particle_size_grow(particle, 0.1F, 0.17F);
            break;
        }
        break;
    case EFFECT_TRUCK_SHOT:
        switch (particle->mesh) {
        case 16:
            particle_grow_slow_spin(particle, 0.05F);
            break;
        case 17:
            particle_grow_slow_spin(particle, 0.05F);
            break;
        case 20:
            particle_size_grow(particle, 0.02F, 0.02F);
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 15:
            particle_grow_slow_spin(particle, 0.048F);
            particle->alpha = alpha * 0.8F;
            break;
        case 24:
            particle_grow_slow_spin(particle, 0.048F);
            particle->alpha = alpha * 0.8F;
            break;
        case 12:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 13:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 14:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        case 18:
            particle_size_grow(particle, 0.17F, 0.17F);
            break;
        case 19:
            particle_size_grow(particle, 0.1F, 0.17F);
            break;
        }
        break;
    case EFFECT_ARUMA: {
        float growth = 2.0F;
        unsigned int later_run;
        switch (particle->variant) {
        case EFFECT_ARUMA_BALL_BURST:
            later_run = 0;
            break;
        case EFFECT_ARUMA_LASER_BURST:
            growth = 1.2F;
            later_run = 0;
            break;
        case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL_BURST:
            later_run = 1;
            break;
        case EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER_BURST:
            growth = 1.2F;
            later_run = 1;
            break;
        default:
            // @bug uninitialized: no other variant sets later_run. in the game
            // it then holds the bits of age, which are never 0, so such a
            // particle goes as an EFFECT_ARUMA_BALL_BURST of a CHAR_S_ARU
            // does
#ifdef NGB_ARM64
            later_run = 1;
#endif
            break;
        }
        if (!later_run) {
            switch (particle->mesh) {
            case 112:
            case 113:
                particle_size_grow(particle, growth * 0.04F, growth * 0.04F);
                break;
            case 114:
                particle_size_grow(particle, growth * 0.05F, growth * 0.05F);
                break;
            case 115:
                particle_size_grow(particle, growth * 0.05F, growth * 0.085F);
                break;
            case 116:
            case 117:
            case 118:
                particle->alpha = random_fraction() * particle->alpha;
                break;
            case 120:
                particle_size_grow(particle, growth * 0.025F, growth * 0.025F);
                particle->alpha = random_fraction() * particle->alpha;
                break;
            }
        } else {
            switch (particle->mesh) {
            case 116:
            case 117:
                particle_size_grow(particle, growth * 0.04F, growth * 0.04F);
                break;
            case 118:
                particle_size_grow(particle, growth * 0.05F, growth * 0.05F);
                break;
            case 119:
                particle_size_grow(particle, growth * 0.05F, growth * 0.085F);
                break;
            case 120:
            case 121:
            case 122:
                particle->alpha = random_fraction() * particle->alpha;
                break;
            case 124:
                particle_size_grow(particle, growth * 0.025F, growth * 0.025F);
                particle->alpha = random_fraction() * particle->alpha;
                break;
            }
        }
        break;
    }
    case EFFECT_BEAM_BURST:
        switch (particle->mesh) {
        case BEAM_BURST_SPIN_MESH:
            particle_grow_slow_spin(particle, 0.04F);
            break;
        case BEAM_BURST_PAIR_MESH:
            particle_size_grow(particle, 0.04F, 0.068F);
            break;
        }
        break;
    case EFFECT_OK_LASER_BURST:
        switch (particle->mesh) {
        case 28:
        case 29:
            particle_grow_slow_spin(particle, 0.01F);
            break;
        case 31:
            particle_size_grow(particle, 0.02F, 0.034F);
            break;
        case 22:
            particle_size_grow(particle, 0.12F, 0.204F);
            break;
        case 19:
        case 20:
            particle_grow_slow_spin(particle, 0.06F);
            break;
        }
        break;
    case EFFECT_BODY_PUFFS:
        switch (particle->mesh) {
        case 19:
        grow_even:
            particle_size_grow(particle, 0.08F, 0.08F);
            break;
        case 22:
            particle_size_grow(particle, 0.1F, 0.17F);
            break;
        case 20:
        case 21:
            particle_size_grow(particle, 0.08F, 0.08F);
            break;
        case 23:
            particle->alpha = random_fraction() * particle->alpha;
            break;
        }
        break;
    }
    const float *scale = &particle->velocity_scale.x;
    floats3_multiply(&particle->velocity.x, &particle->velocity.x, scale);
}

void particle_step_follow_part(ParticleList *list, Particle *particle)
{
    int *part = particle->part != -1 ? &particle->part : 0;
    unsigned int fade_out_from = particle->life - particle->follow_fade_out;
    if (particle->age < particle->follow_fade_in) {
        particle->alpha = (float)particle->age / particle->follow_fade_in;
    } else if (particle->age >= fade_out_from) {
        particle->alpha = 1.0F - (float)(particle->age - fade_out_from) /
                                     particle->follow_fade_out;
        particle->alpha = particle->alpha > 1.0F ? 1.0F : particle->alpha;
        particle->alpha = particle->alpha < 0.0F ? 0.0F : particle->alpha;
    } else {
        particle->alpha = 1.0F;
    }
    particle->spin.z *= 0.96F;
    if (particle->unit == &units[0]) {
        particle->alpha *= 0.5F;
    }
    const float *from = particle->vars_floats[0];
    Vector along;
    vector_set_xyz(&along, particle->vars[1].x - from[0],
                   particle->vars[1].y - from[1],
                   particle->vars[1].z - from[2]);
    vector_scale(&along, &along, (float)particle->age / particle->life);
    floats3_add(particle->size_floats, from, &along.x);
    if (part) {
        Unit *unit = particle->unit;
        if (!unit) {
            *part = -1;
            return;
        }
        if (unit->fresh) {
            *part = -1;
            return;
        }
        const float *velocity = particle->motion_floats[2];
        particle->vars[4].x += velocity[0];
        particle->vars[4].y += velocity[1];
        particle->vars[4].z += velocity[2];
        matrix_stack_push();
        matrix_load_at(&particle->unit->matrices[0], particle->unit->position);
        matrix_product(&matrix_current,
                       &particle->unit->matrices[UNIT_OWN_MATRICES + *part],
                       &matrix_current);
        point_transform_inline(&particle->position.x,
                               &particle->velocity_scale.x, &matrix_current);
        floats3_add(&particle->position.x, &particle->vars[4].x,
                    &particle->position.x);
        matrix_pop(1);
    }
}

void particle_step_facing_view(ParticleList *list, Particle *particle)
{
    particle_step(list, particle);
    particle->angles.x =
        QUARTER_TURN_RADIANS - (short)camera.angle_x * ANGLE_TO_RADIANS;
    particle->angles.y = (short)camera.angle_y * ANGLE_TO_RADIANS;
}

#define MESH_6_DELAY 12

void particle_step_animated_model(ParticleList *list, Particle *particle)
{
    Model *model = particle->model;
    int remove = 0;
    if (!model) {
        remove = 1;
    } else if (!model->nodes.first) {
        remove = 1;
    }
    if (particle->unit) {
        if (particle->unit->family == UNIT_NO_FAMILY) {
            remove = 1;
        }
        if (particle->unit->fresh) {
            remove = 1;
        }
    }
    if (remove) {
        particle_list_remove(list, particle);
        return;
    }
    float alpha;
    if (particle->mesh == 6) {
        if (particle->age <= MESH_6_DELAY) {
            alpha = NEAR_OPAQUE;
        } else {
            alpha = (1.0F - (1.0F / (particle->life - MESH_6_DELAY)) *
                                (particle->age - MESH_6_DELAY)) *
                    particle_color_alpha(particle);
            if (alpha > NEAR_OPAQUE) {
                alpha = NEAR_OPAQUE;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
        }
        float *size = &particle->size.x;
        for (int i = 0; i < 3; i++) {
            size[i] += 0.025F;
        }
        // @bug logic: resetting play_steps preserves animated_model_stepped_at.
        // if the two match before another mesh 6 update, the step skips the
        // texture animation and subtractive draw
        if (animated_model_stepped_at != play_steps) {
            ModelNode *node = model_node_find_inline(model, 6);
            if (node) {
                if (node->animations && node->animations->set) {
                    TextureAnimationSet *animations = node->animations->set;
                    TextureAnimation *animation = animations->first;
                    for (unsigned int i = 0; i < animations->count && animation;
                         i++) {
                        texture_animation_tick(animation, animations, i);
                        animation = animation->next;
                    }
                }
                texture_animations_queue(&node->states, node->animations);
            }
            model_node_subtractive_queue(particle->model, 6);
            animated_model_stepped_at = play_steps;
        }
    } else {
        alpha = (1.0F - (1.0F / particle->life) * particle->age) *
                particle_color_alpha(particle);
        if (alpha > NEAR_OPAQUE) {
            alpha = NEAR_OPAQUE;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        if (particle->mesh == 5) {
            particle->size.x -= 0.00625F;
            particle->size.y -= 0.00625F;
            particle->size.z -= 0.00625F;
        }
    }
    particle->alpha = alpha;
}

void particle_step_fade_in_out(ParticleList *list, Particle *particle)
{
    int rise_steps = particle->life / 10;
    float alpha;
    // @hack type: compare rise_steps with (short)particle->age instead of
    // signed_age
    if (rise_steps > (short)particle->age) {
        float steps = (float)rise_steps;
        alpha = particle->age / steps;
    } else {
        alpha = (1.0F - (particle->age - rise_steps) *
                            (1.0F / (particle->life - rise_steps))) *
                particle_color_alpha(particle);
    }
    if (alpha > NEAR_OPAQUE) {
        alpha = NEAR_OPAQUE;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
    particle->size.x += 0.02F;
    particle->size.y += 0.02F;
    particle->size.z += 0.02F;
}

void particle_step_wave(ParticleList *list, Particle *particle)
{
    switch (particle->wave_way) {
    case PARTICLE_WAVE_DRAGGED:
        particle_wave(particle);
        floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                         &particle->velocity_scale.x);
        break;
    case PARTICLE_WAVE_UNDRAGGED:
        particle_wave(particle);
        break;
    }
}

#define SPRAY_LIFE_MOST 256
#define SPRAY_PERIOD_MOST 16
#define SPRAY_COUNT_MOST 16

void particle_step_spray(ParticleList *list, Particle *particle)
{
    // a factor for each tenth of the life. the last two go back up from 0.1
    float slowing[10] = {1.0F, 1.0F, 1.0F, 0.8F, 0.5F,
                         0.3F, 0.2F, 0.1F, 0.8F, 0.5F};
    // @hack spelling: write out the progress instead of calling
    // particle_progress, with its factors swapped and the product cast to
    // float again
    float t = (float)((1.0F / particle->life) * particle->age);
    // @bug memory: spray_particle_start gives lives that are seldom multiples
    // of 10. over the last steps of one, tenth passes 9, and velocity is scaled
    // by what lies past slowing on the stack
    unsigned int tenth = particle->age / (particle->life / 10);
    Vector scale;
#ifdef NGB_ARM64
    // the xbox finds copy below there before anything sets it, so no value is
    // right. 0 is a choice. it stops the drift, where chance bits can overflow
    vector_scale(&scale, &particle->velocity_scale,
                 tenth < 10 ? slowing[tenth] : 0.0F);
#else
    vector_scale(&scale, &particle->velocity_scale, slowing[tenth]);
#endif
    floats3_multiply(&particle->velocity.x, &particle->velocity.x, &scale.x);
    particle->alpha =
        level_clamp(lerp_weighted(particle->vars[4].x, particle->vars[4].y, t));
    float size = lerp_weighted(particle->vars[3].y, particle->vars[3].z, t);
    vector_set_xyz(&particle->size, size, size, size);
    if (particle->spray_life <= SPRAY_LIFE_MOST &&
        particle->spray_period <= SPRAY_PERIOD_MOST &&
        particle->spray_count <= SPRAY_COUNT_MOST && !particle->spray_number) {
        for (unsigned int i = 1; i < particle->spray_count; i++) {
            if (particle->age == particle->spray_period * i + 1) {
                Particle copy = *particle;
                copy.age = 0;
                copy.spray_number = i + 1;
                spray_particle_start(&copy);
                Vector spread;
                vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
                particle_emit(list, &copy, &spread.x);
            }
        }
    }
}

void particle_step_grow_phased(ParticleList *list, Particle *particle)
{
    // @hack spelling: recompute the fraction of life left at each use here and
    // in EFFECT_HELI. each calculation casts the product to float. one local
    // could hold 1 - particle_progress
    particle->alpha =
        level_clamp(particle_color_alpha(particle) *
                    (1.0F - (float)(particle->age * (1.0F / particle->life))));
    switch (particle->kind) {
    case EFFECT_HELI:
        switch (particle->variant) {
        case EFFECT_HELI_ROCKET_FLIGHT:
            if (particle->source_mesh_age == particle->age) {
                particle->mesh = particle->source->grown_mesh;
            }
            if (particle->age < particle->fast_growth_age) {
                particle->size.x += 0.1F;
                particle->size.y += 0.1F;
            } else {
                particle->size.x += 0.2F;
                particle->size.y += 0.2F;
                particle->velocity.x *= 0.98F;
                particle->velocity.y *= 0.98F;
                particle->velocity.z *= 0.98F;
                particle->spin.z *= 0.98F;
            }
            particle->alpha =
                (1.0F - (float)(particle->age * (1.0F / particle->life))) *
                (1.0F - (float)(particle->age * (1.0F / particle->life))) *
                0.8F;
            break;
        }
        break;
    case EFFECT_ARMY:
        switch (particle->variant) {
        case EFFECT_ARMY_ROCKET_FLIGHT:
            if (particle->source_mesh_age == particle->age) {
                particle->mesh = particle->source->grown_mesh;
            }
            if (particle->age < particle->fast_growth_age) {
                particle->size.x += 0.15F;
                particle->size.y += 0.15F;
            } else {
                particle->size.x += 0.2F;
                particle->size.y += 0.2F;
                particle->velocity.x *= 0.98F;
                particle->velocity.y *= 0.98F;
                particle->velocity.z *= 0.98F;
                particle->spin.z *= 0.98F;
            }
            break;
        }
        break;
    }
}

void particle_step_fade_partial(ParticleList *list, Particle *particle)
{
    float t = particle_progress(particle);
    float left = 1.0F - t;
    switch (particle->kind) {
    case EFFECT_PART_PUFF:
    case EFFECT_SHORT_PART_PUFF:
        particle->alpha = left * 0.6F;
        particle->size.x = t;
        particle->size.y = t;
        particle->size.z = t;
        particle->size.w = 1.0F;
        break;
    case EFFECT_PART_UPDRAFT: {
        particle->alpha = left * 0.6F;
        float *velocity = particle->motion_floats[2];
        const float *scale = particle->velocity_scale_floats;
        velocity[0] *= scale[0];
        velocity[1] *= scale[1];
        velocity[2] *= scale[2];
        break;
    }
    case EFFECT_BREATH:
        particle->alpha = left * 0.6F;
        floats3_multiply(&particle->velocity.x, &particle->velocity.x,
                         &particle->velocity_scale.x);
        break;
    }
}

#define FADE_IN_STEPS 30

void particle_follow_part_fading(Particle *particle)
{
    int *part = particle->part != -1 ? &particle->part : 0;
    float fade_in;
    if (particle->age <= FADE_IN_STEPS) {
        fade_in = particle->age * (1.0F / FADE_IN_STEPS);
        if (fade_in > 1.0F) {
            fade_in = 1.0F;
        } else if (fade_in < 0.0F) {
            fade_in = 0.0F;
        }
        particle->alpha = fade_in;
    } else {
        fade_in = 1.0F;
        // @hack type: cast the difference particle->age - FADE_IN_STEPS to
        // short instead of subtracting FADE_IN_STEPS from signed_age
        float fade_out = (float)(short)(particle->age - FADE_IN_STEPS) /
                         (particle->life - FADE_IN_STEPS);
        if (fade_out > 1.0F) {
            fade_out = 1.0F;
        } else if (fade_out < 0.0F) {
            fade_out = 0.0F;
        }
        float left = 1.0F - fade_out;
        particle->alpha = left * left;
    }
    Vector at;
    Vector target;
    if (part) {
        Unit *unit = particle->unit;
        if (unit && !unit->fresh) {
            Vector offset;
            vector_scale(&offset, &particle->vars[4], 1.0F - fade_in);
            matrix_stack_push();
            matrix_load_at(&particle->unit->matrices[0],
                           particle->unit->position);
            matrix_product(&matrix_current,
                           &particle->unit->matrices[UNIT_OWN_MATRICES + *part],
                           &matrix_current);
            point_transform_inline(&at.x, &particle->velocity_scale.x,
                                   &matrix_current);
            floats3_add(&particle->position.x, &offset.x, &at.x);
            floats3_add(&target.x, &particle->vars[4].x, &at.x);
            matrix_pop(1);
        } else {
            *part = -1;
        }
    }
    if (particle->mesh == 0x9a) {
        // @bug uninitialized: part -1 skips both target and at. the angles then
        // use stale stack values
#ifdef NGB_ARM64
        // the xbox values are unknown. choose the angles it has
        if (particle->part == -1) {
            return;
        }
#endif
        Vector forward;
        forward.x = target.x - at.x;
        forward.y = target.y - at.y;
        forward.z = target.z - at.z;
        vector_normalize(&forward, &forward);
        Vector toward_camera;
        vector_subtract(&toward_camera, &camera.position, &particle->position);
        Vector side;
        vector_cross_inline(&side, &forward, &toward_camera);
        vector_normalize(&side, &side);
        Vector up;
        vector_cross_inline(&up, &side, &forward);
        vector_normalize(&up, &up);
        __declspec(align(16)) Matrix axes;
        matrix_base_get(&axes);
        vector_copy((Vector *)&axes.m[MATRIX_ROW_X], &side);
        vector_copy((Vector *)&axes.m[MATRIX_ROW_Y], &forward);
        vector_copy((Vector *)&axes.m[MATRIX_ROW_Z], &up);
        matrix_angle_radians_xyz(&particle->angles.x, &axes);
    }
}

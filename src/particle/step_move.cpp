// motion for trails, streak patterns, orbits, attached particles and debris

#include <math.h>
#include <stdlib.h>
#include "collision/mesh.h"
#include "collision/probe.h"
#include "effect/decal.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "file/loaded.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/color.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

float effect_colors[EFFECT_COLORS][4] = {
#include "particle/step_move/effect_colors.inc"
};

#define BLADE_SPARKS_TOP_SPEED 0.2F
// fire ninpo sits at this offset on part 11. kaen ball streaks converge on the
// same point
#define PART_11_POINT {-0.125F, -0.05F, 0.0F}

// velocity_scale stores the origin. outward streaks die at reach. inward
// streaks and the cone die within START_RADIUS of the origin. kaen ball dies
// within a quarter of its reach
#define PATTERN_SPEEDUP 1.01F // by which velocity is scaled at each step
#define START_RADIUS 0.05F
// velocity_scale tracks the spiral centre. size stores its starting point.
// remove the particle once the centre travels RING_REACH from that point
#define RING_REACH 2.0F
#define TRACER_BURST_MOVE 5 // the item's move at which its burst starts
// the steps an EFFECT_TRACER lives on an item whose kind starts no burst
#define TRACER_PLAIN_STEPS 15

void particle_step_trail(ParticleList *list, Particle *particle)
{
    float fade = (1.0F - particle->age * (1.0F / particle->life)) *
                 ((particle->color >> 24) * (1.0F / 255.0F));
    particle->alpha = level_clamp(fade);
    for (int i = particle->trail_count; i > 0; i--) {
        vector_copy3(&particle->trail[i], &particle->trail[i - 1]);
    }
    vector_copy3(&particle->trail[0], &particle->position);
    switch (particle->kind) {
    case EFFECT_FIRE_NINPO: {
        Vector point = PART_11_POINT;
        matrix_load_at(units[0].matrices, units[0].position);
        matrix_product(&matrix_current,
                       &units[0].matrices[UNIT_OWN_MATRICES + 11],
                       &matrix_current);
        matrix_current_transform_point(&particle->position.x, &point.x);
        vector_copy3(&particle->trail[0], &particle->position);
        return;
    }
    case EFFECT_BLADE_SPARKS: {
        float speed = vector_length(&particle->velocity);
        if (speed > BLADE_SPARKS_TOP_SPEED) {
            vector_scale(&particle->velocity, &particle->velocity,
                         BLADE_SPARKS_TOP_SPEED / speed);
        }
        return;
    }
    case EFFECT_STREAKS: {
        Unit *effect_unit = particle->effect_unit;
        if (!effect_unit) {
            Vector color;
            float reach = particle->reach;
            float distance;
            float share;
            float spent;
            switch (particle->mesh) {
            case EFFECT_STREAKS_OUTWARD:
            case EFFECT_STREAKS_CHARGE_RISING:
            case EFFECT_STREAKS_PARRY:
            case EFFECT_STREAKS_HIT:
            case EFFECT_STREAKS_SMALL_PARRY:
            case EFFECT_STREAKS_ROD_HIT:
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance >= reach) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                share = distance / reach;
                if (particle->mesh == EFFECT_STREAKS_CHARGE_RISING) {
                    share *= 1.5F;
                    if (share > 1.0F) {
                        share = 1.0F;
                    }
                }
                if (particle->mesh == EFFECT_STREAKS_ROD_HIT) {
                    color.x = 200.0F;
                    color.z = color.y = 200.0F - share * 175.0F;
                } else {
                    color.x = color.y = 200.0F - share * 175.0F;
                    color.z = 200.0F;
                }
                color.w = 255.0F - share * 205.0F;
                particle->color = color_pack(&color.x);
                break;
            case EFFECT_STREAKS_CHARGE_FULL:
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance >= reach) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                // @hack redundant: the switch already selected full charge
                if (particle->mesh == EFFECT_STREAKS_CHARGE_FULL) {
                    share = distance / reach * 1.5F;
                    if (share > 1.0F) {
                        share = 1.0F;
                    }
                } else {
                    share = distance / reach;
                }
                color.x = 200.0F;
                color.z = color.y = 200.0F - share * 175.0F;
                color.w = 255.0F - share * 205.0F;
                particle->color = color_pack(&color.x);
                break;
            case EFFECT_STREAKS_BLUE_BURST:
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance >= reach) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                share = distance / reach;
                color.x = 200.0F - share * 175.0F;
                color.y = 200.0F - share * 90.0F;
                color.z = 200.0F;
                color.w = 255.0F - share * 205.0F;
                particle->color = color_pack(&color.x);
                break;
            case EFFECT_STREAKS_RED_BURST:
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance >= reach) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                spent = sqrt(particle->age * (1.0F / particle->life));
                share = distance / reach;
                if (share > spent) {
                    spent = share;
                }
                color.x = 200.0F;
                color.z = color.y = 200.0F - spent * 200.0F;
                color.w = 255.0F - spent * 205.0F;
                particle->color = color_pack(&color.x);
                break;
            case EFFECT_STREAKS_YELLOW_BURST:
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance >= reach) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                share = distance / reach;
                color.x = 255.0F;
                color.y = 255.0F;
                color.z = 150.0F - share * 50.0F;
                color.w = 255.0F - share * 205.0F;
                particle->color = color_pack(&color.x);
                break;
            case EFFECT_STREAKS_LONG_RED_BURST:
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance >= reach) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                spent = sqrt(particle->age * (1.0F / particle->life));
                share = distance / reach;
                if (share > spent) {
                    spent = share;
                }
                color.x = 200.0F;
                color.z = color.y = 200.0F - spent * 200.0F;
                color.w = 255.0F - spent * 205.0F;
                particle->color = color_pack(&color.x);
                break;
            case EFFECT_STREAKS_INWARD:
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance <= START_RADIUS) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                share = 1.0F - distance / reach;
                color.x = color.y = share * 175.0F + 25.0F;
                color.z = 200.0F;
                color.w = share * 205.0F + 50.0F;
                particle->color = color_pack(&color.x);
                break;
            case EFFECT_STREAKS_INWARD_CONE:
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance <= START_RADIUS) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                share = 1.0F - (distance / reach);
                color.x = color.y = share * 205.0F + 50.0F;
                color.z = 0.0F;
                color.w = share * 205.0F + 50.0F;
                particle->color = color_pack(&color.x);
                break;
            case EFFECT_STREAKS_SPIRAL: {
                Vector forward;
                Vector side;
                float radius = particle->reach;
                distance =
                    vector_distance(&particle->velocity_scale, &particle->size);
                if (distance >= RING_REACH) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                float ring_share = distance / RING_REACH;
                color.x = color.y = 200.0F - ring_share * 175.0F;
                color.z = 200.0F;
                color.w = 255.0F - ring_share * 205.0F;
                particle->color = color_pack(&color.x);
                vector_normalize(&forward, &particle->velocity);
                vector_cross(&side, &axis_y, &forward);
                vector_normalize(&side, &side);
                matrix_push_base();
                floats3_copy(&matrix_current._41, &particle->velocity_scale.x);
                matrix_scale(radius, radius, radius);
                matrix_rotate_axis(&side.x,
                                   vector_angle_units(&axis_y, &forward));
                matrix_rotate_y_radians(particle->angles.x);
                matrix_current_transform_point(&particle->position.x,
                                               &axis_x.x);
                matrix_pop(1);
                vector_add(&particle->velocity_scale, &particle->velocity_scale,
                           &particle->velocity);
                break;
            }
            case EFFECT_STREAKS_KAEN_BALL: {
                Vector toward;
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance <= START_RADIUS) {
                    particle_list_remove(list, particle);
                } else {
                    Vector point = PART_11_POINT;
                    matrix_load_at(particle->unit->matrices,
                                   particle->unit->position);
                    matrix_multiply(
                        &particle->unit->matrices[UNIT_OWN_MATRICES + 11]);
                    matrix_current_transform_point(&toward.x, &point.x);
                    vector_subtract(&toward, &toward, &particle->position);
                    vector_set_length(&particle->velocity, &toward,
                                      vector_length(&particle->velocity) *
                                          PATTERN_SPEEDUP);
                }
                share = 1.0F - distance / reach;
                color.x = 200.0F;
                color.y = color.z = share * 175.0F + 25.0F;
                if (share < 0.25F) {
                    color.w = share * 568.0F + 50.0F;
                } else if (share < 0.75F) {
                    color.w = 192.0F - (share - 0.25F) * 384.0F;
                } else {
                    // @bug uninitialized: color's w is not set, though color
                    // and alpha are made from it. nothing draws them, since
                    // the particle has left its list
                    particle_list_remove(list, particle);
                }
                particle->color = color_pack(&color.x);
                particle->alpha = color.w * (1.0F / 255.0F);
                break;
            }
            case EFFECT_STREAKS_COLOUR_SPRAY: {
                Vector tint;
                distance = vector_distance(&particle->velocity_scale,
                                           &particle->position);
                if (distance >= reach) {
                    particle_list_remove(list, particle);
                } else {
                    vector_scale(&particle->velocity, &particle->velocity,
                                 PATTERN_SPEEDUP);
                }
                share = distance / reach;
                // angles stores the original RGB for the spray
                tint.x = particle->angles.x - particle->angles.x * share * 0.9F;
                tint.y = particle->angles.y - particle->angles.y * share * 0.9F;
                tint.z = particle->angles.z - particle->angles.z * share * 0.9F;
                tint.w = 255.0F - share * 255.0F;
                particle->color = color_pack(&tint.x);
                break;
            }
            }
        } else {
            // @bug logic: particle_list_step already incremented age. the
            // second increment halves positive lifetimes and limits the
            // period test to odd ages
            if (particle->age++ % particle->effect_period == 0) {
                switch (particle->mesh) {
                case EFFECT_STREAKS_PARRY:
                case EFFECT_STREAKS_HIT:
                case EFFECT_STREAKS_BLUE_BURST:
                case EFFECT_STREAKS_RED_BURST:
                case EFFECT_STREAKS_YELLOW_BURST:
                case EFFECT_STREAKS_LONG_RED_BURST:
                case EFFECT_STREAKS_SMALL_PARRY:
                case EFFECT_STREAKS_ROD_HIT:
                    effect_streaks_emit(
                        effect_unit, particle->mesh, 0, &particle->size,
                        &particle->trail[EFFECT_STREAKS_DIRECTION_POINT]);
                    return;
                default:
                    effect_streaks_emit(effect_unit, particle->mesh, 0, 0, 0);
                    return;
                }
            }
        }
        return;
    }
    case EFFECT_TRACER: {
        {
            Vector shift;
            vector_subtract(&shift, &particle->trail[0], &particle->trail[1]);
            vector_scale(&shift, &shift, 0.5F);
            float near_x = particle->trail[1].x;
            float near_y = particle->trail[1].y;
            float near_z = particle->trail[1].z;
            near_x += shift.x;
            near_y += shift.y;
            near_z += shift.z;
            particle->trail[1].x = near_x;
            particle->trail[1].y = near_y;
            particle->trail[1].z = near_z;
            float &far_x = particle->trail[3].x;
            float &far_y = particle->trail[3].y;
            float &far_z = particle->trail[3].z;
            float sum_x = far_x + shift.x;
            float sum_y = far_y + shift.y;
            float sum_z = far_z + shift.z;
            far_x = sum_x;
            far_y = sum_y;
            far_z = sum_z;
        }
        Unit *unit = particle->unit;
        const unsigned short &kind = unit->kind;
        if (kind == ITEM_BULLT_02 || kind == ITEM_BULLT_08) {
            vector_copy3(&particle->position, &unit->positions[0]);
            if (particle->unit->move == TRACER_BURST_MOVE) {
                particle_list_remove(list, particle);
                effect_start(EFFECT_BULLET_BURST, particle->unit,
                             particle->unit->position, 0);
            }
            return;
        }
        Vector point;
        Vector normal;
        float distance;
        unsigned short surface;
        int spark = 0;
        {
            Vector to;
            Vector from;
            vector_copy3(&to, &particle->trail[0]);
            vector_copy3(&from, &particle->trail[2]);
            if (!particle->burst_move_seen && unit->move == TRACER_BURST_MOVE) {
                // @bug logic: the four kinds in the bullet hit branch never set
                // spark. neither the hit effect nor its puffs can start
                if (unit->kind != ITEM_BULLT_00 &&
                    unit->kind != ITEM_M_BLT_00 &&
                    unit->kind != ITEM_M_BLT_04 &&
                    unit->kind != ITEM_BULLT_04) {
                    spark = 1;
                }
                vector_copy3(&point, &unit->positions[0]);
                vector_set(&normal, 0.0F, 0.0F, 0.0F, 0.0F);
                particle->burst_move_seen = 1;
            }
            if (unit->kind == ITEM_BULLT_00 || unit->kind == ITEM_M_BLT_00 ||
                unit->kind == ITEM_M_BLT_04 || unit->kind == ITEM_BULLT_04) {
                if (particle->age > TRACER_PLAIN_STEPS) {
                    particle_list_remove(list, particle);
                    return;
                }
            } else if (probe_segment(0, &from.x, &to.x, &point, &normal,
                                     &distance, &surface)) {
                unsigned short mesh_kind = SURFACE_MESH_KIND_OF(surface);
                // @hack spelling: compare mesh_kind with seven values out of
                // sequence instead of testing the range mesh_kind >= 7 &&
                // mesh_kind <= 13
                if (mesh_kind == 10 || mesh_kind == 9 || mesh_kind == 7 ||
                    mesh_kind == 11 || mesh_kind == 8 || mesh_kind == 12 ||
                    mesh_kind == 13) {
                    return;
                }
                particle_list_remove(list, particle);
            }
        }
        if (!spark) {
            return;
        }
        Particle spawn;
        particle_reset(&spawn);
        vector_set_length(&normal, &normal, 0.2F);
        vector_add(&point, &normal, &point);
        // @hack redundant: unit set again to particle->unit, which it holds
        unit = particle->unit;
        switch (unit->kind) {
        case ITEM_BULLT_00:
        case ITEM_BULLT_04:
        case ITEM_M_BLT_04:
        case ITEM_M_BLT_00:
            effect_start(EFFECT_BULLET_HIT, unit, &point, 0);
            vector_copy3(&spawn.position, &point);
            effect_rising_puffs_emit(&spawn);
            return;
        case ITEM_BULLT_10:
        case ITEM_BULLT_11:
        case ITEM_M_BLT_10:
            effect_start(EFFECT_BULLET_BURST, unit, &point, 0);
            return;
        }
        return;
    }
    }
}

void particle_step_orbit_lit(ParticleList *list, Particle *particle)
{
    float progress = particle_progress(particle);
    particle->alpha =
        level_clamp((1.0F - progress) * particle_color_alpha(particle));
    float radius = particle->velocity_scale.w;
    Vector slowing;
    Vector forward;
    Vector axis;
    vector_normalize(&forward, &particle->velocity);
    vector_cross_inline(&axis, &axis_y, &forward);
    vector_normalize(&axis, &axis);
    matrix_push_base();
    Matrix *current = &matrix_current;
    current->_41 = particle->velocity_scale.x;
    current->_42 = particle->velocity_scale.y;
    current->_43 = particle->velocity_scale.z;
    matrix_scale_inline(radius, radius, radius);
    matrix_rotate_axis_inline(&axis.x, vector_angle_units(&axis_y, &forward));
    matrix_rotate_y_radians(particle->orbit_angle);
    matrix_transform_point(&matrix_current, &particle->position.x, &axis_x.x);
    matrix_pop(1);
    particle->velocity_scale.w += random_fraction() * 0.01F;
    vector_add(&particle->velocity_scale, &particle->velocity_scale,
               &particle->velocity);
    if (particle->age < 20) {
        particle->orbit_angle += random_fraction() * (TURN_RADIANS / 16);
    } else {
        particle->orbit_angle += random_fraction() * (TURN_RADIANS / 64);
    }
    if (vector_length(&particle->velocity) > 0.25F) {
        vector_scale(&slowing, &particle->velocity, 0.05F);
        vector_subtract(&particle->velocity, &particle->velocity, &slowing);
    }
    Vector growth;
    float *size = particle->size_floats;
    vector_scale(&growth, &particle->size, 0.06F);
    size[0] += growth.x;
    size[1] += growth.y;
    size[2] += growth.z;
    if (particle->lease != -1) {
        PointLight light;
        int past_life = particle->age - particle->life; // below 0
        float fade = past_life / (past_life - 1.0F);
        Unit *unit = particle->unit;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.15F;
        light.attenuation[2] = 0.05F;
        light.range = 4.0F;
        light.position[0] = unit->position[0];
        light.position[1] = unit->position[1];
        light.position[2] = unit->position[2];
        light.priority = 0;
        light.color[0] = fade * 1.4F;
        light.color[1] = fade * 0.9F;
        light.color[2] = fade * 0.6F;
        light.group = 1;
        effect_light_set(particle->lease, &light);
    }
}

void particle_step_pinned(ParticleList *list, Particle *particle)
{
    float progress = particle_progress(particle);
    particle->alpha =
        level_clamp((1.0F - progress) * particle_color_alpha(particle));
    matrix_stack_push();
    matrix_load_at(&particle->unit->matrices[0], particle->unit->position);
    matrix_product(&matrix_current,
                   &particle->unit->matrices[UNIT_OWN_MATRICES +
                                             (int)particle->pinned_part],
                   &matrix_current);
    matrix_current_transform_point(&particle->position.x,
                                   &particle->velocity_scale.x);
    matrix_pop(1);
    switch (particle->kind) {
    case EFFECT_DRAGN:
        if (particle->unit->shown) {
            particle->alpha = RANDOM_FRACTION() * particle->unit->alpha;
        } else {
            particle->alpha = 0.0F;
        }
        if (particle->age > 0 && !(particle->age & 1)) {
            if (++particle->mesh > 89) {
                particle->mesh = 87;
            }
        }
        break;
    case EFFECT_DAINA_HIT:
    case EFFECT_DAINA_PLAYER:
        if (particle->unit->shown) {
            particle->alpha = RANDOM_FRACTION() * particle->unit->alpha;
        } else {
            particle->alpha = 0.0F;
        }
        if (particle->age > 0 && !(particle->age & 1)) {
            if (++particle->mesh > 80) {
                particle->mesh = 78;
            }
        }
        break;
    }
}

// the steps a piece lives once it stops bouncing
#define SETTLE_STEPS 30

void particle_step_bounce_decal(ParticleList *list, Particle *particle)
{
    if (particle->collides == 1 && particle->bounce > 0.0F &&
        (system_state.frame_count & 1)) {
        Vector to;
        Vector normal;
        float distance;
        unsigned short surface;
        vector_copy3(&to, &particle->position);
        to.y -= 0.15F;
        {
            Vector point;
            unsigned char hit =
                probe_segment(0, &particle->last_position.x, &to.x, &point,
                              &normal, &distance, &surface);
            if (hit) {
                if (SURFACE_MESH_KIND_OF(surface) == MESH_KIND_NOT_GROUND) {
                    return;
                }
                Unit *unit = particle->unit;
                EffectBloodRecord *record =
                    (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
                if (!record || !record->list) {
                    return;
                }
                if (hit != PROBE_STAGE) {
                    decal_add(&normal, &particle->velocity,
                              (Model *)loaded_files[LOADED_MODEL].data,
                              record->list->last_kind, unit,
                              &units[PROBE_OBJECT_INDEX(hit)], &point);
                }
                if (particle->bounces > 0) {
                    Vector back;
                    vector_scale(&back, &particle->velocity, -1.0F);
                    Vector push;
                    vector_scale(&push, &normal,
                                 vector_dot(&back, &normal) * 2.0F);
                    vector_add(&particle->velocity, &push, &particle->velocity);
                    vector_scale(&particle->velocity, &particle->velocity,
                                 particle->bounce);
                    particle->bounces--;
                } else {
                    vector_set(&particle->velocity, 0.0F, 0.0F, 0.0F, 0.0F);
                    vector_set(&particle->velocity_scale, 0.0F, 0.0F, 0.0F,
                               0.0F);
                    vector_set(&particle->spin, 0.0F, 0.0F, 0.0F, 0.0F);
                    particle->fall = 0.0F;
                    particle->bounce = 0.0F;
                    // @hack redundant: a store the fade below overwrites
                    particle->alpha = 1.0F;
                    particle->age = 0;
                    particle->life = SETTLE_STEPS;
                }
            } else if (particle->unit->position[1] - particle->position.y >
                       5.0F) {
                particle->bounce = 0.0F;
                particle->age = 0;
                particle->life = SETTLE_STEPS;
            }
        }
    }
    if (particle->life >= 0) {
        float t = particle->age * (1.0F / (particle->life - 1));
        float alpha =
            level_clamp((1.0F - t * t) * particle_color_alpha(particle));
        particle->alpha = alpha;
        for (int i = 0; i < particle->node_count; i++) {
            particle->nodes[i]->fade_level = alpha;
        }
    } else {
        particle->alpha = 1.0F;
    }
    // @hack type: cast particle->age to short instead of reading signed_age
    if (particle->collides == 1 &&
        (particle->life < 0 || (short)particle->age < particle->life - 6) &&
        (system_state.frame_count & 1) && rand() % 4 == 0) {
        Particle shed = {0};
        EffectBloodRecord *record = (EffectBloodRecord *)unit_effect_record(
            particle->unit, EFFECT_BLOOD);
        if (!record) {
            return;
        }
        ParticleList *onto = record->list;
        if (!onto) {
            return;
        }
        shed.color = color_pack(effect_colors[0]);
        shed.fall = 0.1F;
        shed.kind = record->kind;
        shed.model = onto->model;
        shed.meshes = onto->meshes;
        shed.mesh = shed.meshes->first;
        shed.life = PARTICLE_LIFE_UNTIL_REMOVED;
        vector_set(&shed.size, 1.2F, 1.2F, 1.2F, 0.0F);
        vector_copy3(&shed.velocity, &particle->velocity);
        shed.position = particle->position;
        shed.alpha = particle->alpha;
        shed.visible = 1;
        // @hack redundant: collides cleared, as shed's initializer has done
        shed.collides = 0;
        Vector spread;
        vector_scale(&spread, &shed.velocity, 10.0F);
        particle_emit(onto, &shed, &spread.x);
    }
}

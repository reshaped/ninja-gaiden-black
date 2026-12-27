// shared particle lists, emission, updates and mesh queuing

#include <math.h>
#include <stdlib.h>
#include "effect/kinds.h"
#include "camera/fade.h"
#include "camera/view.h"
#include "character/defeat.h"
#include "effect/effect.h"
#include "effect/wind.h"
#include "file/loaded.h"
#include "game/play.h"
#include "item/unit.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/alpha_fade.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/draw.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/step.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "screen/spin.h"
#include "system/main.h"
#include "unit/unit.h"
#include "particle/list/values.inc"

static inline D3DTexture *model_mesh_texture(Model *model, int index)
{
    Mesh *mesh = model_file_mesh(model->file, index);
    return material_stage_inline(mesh->parts[0].material, 0)->texture;
}

float particle_fade_near = PARTICLE_FADE_NEAR_INITIAL;

float particle_fade_far = PARTICLE_FADE_FAR_INITIAL;

ParticleList *meshes_31_points;

ParticleList *grow_fade_particles;

ParticleList *burst_strips;

ParticleList *mesh_growth_particles;

ParticleList *pinned_particles;

ParticleList *default_points;

ParticleList *meshes_08_particles;

ParticleList *animated_model_particles;

ParticleList *meshes_splash_particles;

ParticleList *fade_in_out_particles; // nothing emits onto it

ParticleList *trail_particles;

ParticleList *fade_particles;

ParticleList *meshes_0d_particles;

ParticleList *distortion_particles;

ParticleList *meshes_outward_puffs_particles;

ParticleList *bounce_decal_particles;

ParticleList *meshes_sohei_magic_particles;

ParticleList *shape_particles;

ParticleList *weapon_spark_strips;

ParticleList *effect_tracer_strips;

ParticleList *slow_banded_particles;

ParticleList *flicker_points;

ParticleList *wave_particles;

ParticleList *effect_weapon_overlay_particles;

ParticleList *trail_points;

ParticleList *follow_part_particles;

ParticleList *meshes_small_splash_particles;

ParticleList *fade_from_one_particles;

ParticleList *fade_drag_particles;

void particle_list_clear(ParticleList *list)
{
    Particle *particle = list->first;
    while (particle) {
        Particle *next = particle->next;
        if (particle->used == 1) {
            particle_list_remove(list, particle);
        }
        particle = next;
    }
}

#define MESHES_08_PARTICLES_LIMIT 0x100

void effect_lists_take(void)
{
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    meshes_sohei_magic_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED, particle_step,
                           &effect_meshes[EFFECT_SOHEI_MAGIC]);
    meshes_0d_particles = particle_list_take(
        model, PARTICLE_DRAW_ANIMATED, particle_step_grow_damped,
        &effect_meshes[EFFECT_FORWARD_PAIR]);
    meshes_08_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED, particle_step,
                           &effect_meshes[EFFECT_OVERHEAD_DRIFT]);
    meshes_08_particles->last_index_limit = MESHES_08_PARTICLES_LIMIT;
    effect_weapon_overlay_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED, particle_step,
                           &effect_meshes[EFFECT_OVERHEAD_DRIFT]);
    fade_drag_particles = particle_list_take(
        model, PARTICLE_DRAW_ANIMATED, particle_step_fade_drag,
        &effect_meshes[EFFECT_RISING_PUFFS]);
    slow_banded_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED,
                           particle_step_slow_banded, &effect_meshes[0x2e]);
    meshes_outward_puffs_particles = particle_list_take(
        model, PARTICLE_DRAW_ANIMATED, particle_step_grow_falling,
        &effect_meshes[EFFECT_OUTWARD_PUFFS]);
    grow_fade_particles = particle_list_take(model, PARTICLE_DRAW_ANIMATED,
                                             particle_step_grow_fade,
                                             &effect_meshes[EFFECT_WATER_RING]);
    meshes_splash_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED, particle_step,
                           &effect_meshes[EFFECT_SPLASH]);
    meshes_small_splash_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED, particle_step,
                           &effect_meshes[EFFECT_SMALL_SPLASH]);
    fade_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED, particle_step_fade,
                           &effect_meshes[EFFECT_BLADE_SPARKS]);
    fade_from_one_particles = particle_list_take(
        model, PARTICLE_DRAW_MESHES, particle_step_fade_from_one,
        &effect_meshes[EFFECT_OUTWARD_PUFFS]);
    follow_part_particles = particle_list_take(model, PARTICLE_DRAW_MESHES,
                                               particle_step_follow_part,
                                               &effect_meshes[EFFECT_DEFEAT]);
    animated_model_particles = particle_list_take(
        model, PARTICLE_DRAW_MESHES, particle_step_animated_model, 0);
    fade_in_out_particles = particle_list_take(model, PARTICLE_DRAW_MESHES,
                                               particle_step_fade_in_out, 0);
    wave_particles =
        particle_list_take(model, PARTICLE_DRAW_MESHES, particle_step_wave, 0);
    bounce_decal_particles = particle_list_take(model, PARTICLE_DRAW_MESHES,
                                                particle_step_bounce_decal, 0);
    shape_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED, particle_step,
                           &effect_meshes[EFFECT_OVERHEAD_DRIFT]);
    pinned_particles =
        particle_list_take(model, PARTICLE_DRAW_ANIMATED, particle_step_pinned,
                           &effect_meshes[EFFECT_BODY_PUFFS]);
    // @hack redundant: wind set to 0, as particle_list_take leaves it
    pinned_particles->wind = 0.0F;
    pinned_particles->meshes_end = PARTICLE_MESHES_REMOVE;
    mesh_growth_particles = particle_list_take(model, PARTICLE_DRAW_MESHES,
                                               particle_step_mesh_growth, 0);
    trail_particles =
        particle_list_take(model, PARTICLE_DRAW_TRAILS, particle_step_trail, 0);
    burst_strips =
        particle_list_take(model, PARTICLE_DRAW_STRIPS, particle_step_trail, 0);
    effect_tracer_strips =
        particle_list_take(model, PARTICLE_DRAW_STRIPS, particle_step_trail, 0);
    weapon_spark_strips =
        particle_list_take(model, PARTICLE_DRAW_STRIPS, particle_step_trail, 0);
    flicker_points = particle_list_take(model, PARTICLE_DRAW_POINTS,
                                        particle_step_flicker, 0);
    trail_points =
        particle_list_take(model, PARTICLE_DRAW_POINTS, particle_step_trail, 0);
    default_points =
        particle_list_take(model, PARTICLE_DRAW_POINTS, particle_step, 0);
    meshes_31_points = particle_list_take(model, PARTICLE_DRAW_POINTS,
                                          particle_step, &effect_meshes[0x31]);
    flicker_points->texture = model_mesh_texture(model, 98);
    trail_points->texture = model_mesh_texture(model, 127);
    default_points->texture = model_mesh_texture(model, 182);
    meshes_31_points->texture = model_mesh_texture(model, 182);
    distortion_particles = particle_list_take(model, PARTICLE_DRAW_DISTORTION,
                                              particle_step_fade_partial, 0);
    distortion_particles->texture = model_mesh_texture(model, 98);
}

#define PARTICLE_LIST_LIMIT 0x80
#define PARTICLE_LIST_KEY_DEPTH 5.0F

void particle_list_release(ParticleList *list)
{
    Particle *particle = list->first;
    while (particle) {
        Particle *next = particle->next;
        particle_reset(particle);
        particle = next;
    }
    // @hack spelling: clear the fields in this order instead of their
    // declaration order in ParticleList
    list->wind = 0.0F;
    list->last_kind = 0;
    list->texture = 0;
    list->used = 0;
    list->meshes = 0;
    list->first = 0;
    list->last = 0;
    list->key_is_order = 0;
    list->last_index = -1;
    list->meshes_end = PARTICLE_MESHES_HOLD;
    list->last_index_limit = PARTICLE_LIST_LIMIT;
    list->key.depth = PARTICLE_LIST_KEY_DEPTH;
    list->bucket = DRAW_FAR_FIRST;
}

int particle_emit(ParticleList *list, Particle *particle, const float *spread)
{
    Particle *copy = particle_list_add(list);
    if (!copy) {
        for (int i = 0; i < PARTICLE_NODES; i++) {
            if (particle->nodes[i] && particle->model &&
                particle->holds_nodes) {
                node_remove(&particle->model->nodes, particle->nodes[i]);
            }
            particle->nodes[i] = 0;
        }
        return 0;
    }
    short number = copy->number;
    particle->previous = copy->previous;
    particle->next = copy->next;
    *copy = *particle;
    copy->number = number;
    copy->used = 1;
    copy->age = 0;
    list->last_kind = particle->kind;
    // @hack redundant: velocity's length taken a first time, and not read
    float length = vector_length(&particle->velocity);
    float speed =
        (RANDOM_FRACTION() + 0.4F) * vector_length(&particle->velocity);
    // @hack redundant: position and velocity copied again, as the copy of
    // particle holds them
    vector_copy3(&copy->position, &particle->position);
    vector_copy3(&copy->last_position, &particle->position);
    vector_copy3(&copy->velocity, &particle->velocity);
    // ANGLE_RADIANS(RAND_MAX) falls just short of a half turn, so sinf(climb)
    // stays nonnegative
    float climb = ANGLE_RADIANS(rand());
    float width = cosf(climb);
    float turn = ANGLE_RADIANS(rand());
    copy->velocity.x += ((sinf(turn) * width) * speed) * spread[0];
    copy->velocity.y += (sinf(climb) * speed) * spread[1];
    copy->velocity.z += ((cosf(turn) * width) * speed) * spread[2];
    return 1;
}

void particle_lists_remove_unit(Unit *unit)
{
    ParticleList *list = particle_lists;
    for (int i = 0; i < PARTICLE_LISTS; i++, list++) {
        Particle *particle = list->first;
        while (particle) {
            Particle *next = particle->next;
            if (particle->used == 1 && particle->unit &&
                ((particle->tied_to_unit && particle->unit == unit) ||
                 particle->effect_unit == unit ||
                 (particle->model && particle->model == unit->model))) {
                particle_list_remove(list, particle);
            }
            particle = next;
        }
    }
}

void particle_lists_clear(void)
{
    ParticleList *list = particle_lists;
    for (int i = 0; i < PARTICLE_LISTS; i++, list++) {
        particle_list_clear(list);
    }
}

int particle_list_step(ParticleList *list)
{
    Particle *particle = list->first;
    if (!particle) {
        return 0;
    }
    Particle *next;
    for (; particle; particle = next) {
        next = particle->next;
        if (particle->used != 1) {
            continue;
        }
        if (list->draw != PARTICLE_DRAW_TRAILS &&
            list->draw != PARTICLE_DRAW_STRIPS && !particle->model) {
            particle_list_remove(list, particle);
            continue;
        }
        Unit *unit = particle->unit;
        if (unit) {
            // @hack spelling: mark unit in each arm instead of once
            // after the test
            if (particle->kind != EFFECT_DEFEAT) {
                Unit *bearer = particle->unit;
                if (bearer->family == UNIT_ITEM) {
                    Unit *holder = item_unit_carrier_or_owner(bearer);
                    if (holder) {
                        bearer = holder;
                    }
                }
                if (!unit_is_camera_faded(bearer) &&
                    bearer->alpha < FADED_ALPHA && !unit_undefeated(bearer)) {
                    particle_list_remove(list, particle);
                    continue;
                }
                unit_used_by_effects[unit - units] = 1;
            } else {
                unit_used_by_effects[unit - units] = 1;
            }
        }
        if (!(system_state.frame_count & 1)) {
            vector_copy3(&particle->last_position, &particle->position);
        }
        if (list->wind > 0.0F) {
            Vector wind;
            wind_read(&wind, 0);
            vector_scale(&wind, &wind, list->wind);
            vector_add(&particle->position, &particle->position, &wind);
        }
        vector_add(&particle->position, &particle->position,
                   &particle->velocity);
        vector_add(&particle->angles, &particle->angles, &particle->spin);
        unsigned int age = ++particle->age;
        // @hack type: cast a positive signed short lifetime to unsigned short
        // for the age comparison
        if (particle->life > 0 && age >= (unsigned short)particle->life) {
            particle_list_remove(list, particle);
            continue;
        }
        if (list->draw == PARTICLE_DRAW_ANIMATED ||
            list->draw == PARTICLE_DRAW_QUEUED) {
            EffectMeshes *meshes = particle->meshes;
            if (meshes && age % meshes->period == 0) {
                particle->mesh++;
                if (particle->mesh > meshes->last) {
                    switch (list->meshes_end) {
                    case PARTICLE_MESHES_REMOVE:
                        particle_list_remove(list, particle);
                        continue;
                    case PARTICLE_MESHES_HOLD:
                        particle->mesh = meshes->last;
                        break;
                    case PARTICLE_MESHES_LOOP:
                        particle->mesh = meshes->first;
                        break;
                    }
                }
            }
        }
        if (list->step) {
            list->step(list, particle);
        }
        if (particle->used == 1) {
            Unit *effect_unit = particle->effect_unit;
            if (effect_unit && particle->age % particle->effect_period == 0) {
                effect_emit(particle->kind, effect_unit, 0);
            }
            float drop = particle->fall * -PARTICLE_FALL_RATE;
            particle->velocity.y += drop;
        }
    }
    return 1;
}

int particle_list_queue_meshes(ParticleList *list)
{
    Particle *particle = list->first;
    if (!particle) {
        return 0;
    }
    for (; particle; particle = particle->next) {
        if (particle->used == 1 && particle->visible == 1 &&
            (!particle->tied_to_unit || !particle->unit ||
             particle->unit->shown == 1) &&
            particle->model && particle->model->nodes.first) {
            if (particle->mesh < 0 ||
                model_file_mesh_count(particle->model->file) <=
                    particle->mesh) {
                // @bug logic: particle_list_remove clears next and ends the
                // walk. all remaining particles miss this draw
                particle_list_remove(list, particle);
            } else {
                float alpha = particle->alpha;
                __declspec(align(16)) Matrix placed;
                if (particle->nodes[0]) {
                    matrix_load_base();
                    if (vector_length_squared(&particle->angles) <= 0.0F) {
                        matrix_multiply(&camera_matrices.matrices[2]);
                    } else {
                        if (particle->faces_camera) {
                            matrix_multiply(&camera_matrices.matrices[2]);
                        }
                        matrix_rotate_z_radians(particle->angles.z);
                        matrix_rotate_y_radians(particle->angles.y);
                        matrix_rotate_x_radians(particle->angles.x);
                    }
                    matrix_scale_by(&particle->size.x);
                    matrix_move(&particle->position.x);
                    matrix_current_get(&placed);
                    for (int i = 0; i < particle->node_count; i++) {
                        matrix_load(&placed);
                        matrix_product(&matrix_current,
                                       &particle->node_matrices[i],
                                       &matrix_current);
                        particle->nodes[i]->matrix =
                            matrix_pool_add(&matrix_current);
                        if (particle->fades_near) {
                            float distance_squared = vector_distance_squared(
                                &camera.position, &particle->position);
                            if (distance_squared < particle_fade_near) {
                                continue;
                            }
                            if (distance_squared < particle_fade_far) {
                                // @bug logic: each node scales alpha by the
                                // fade again, so the nodes after the first
                                // fade too much
                                alpha *= particle_fade_level(distance_squared);
                            }
                        }
                        ModelNode *node = particle->nodes[i];
                        node->alpha = alpha_fades_apply(&node->alpha_fades,
                                                        &node->fade_level) *
                                      alpha;
                        // @hack redundant: alpha set again through nodes[i]
                        particle->nodes[i]->alpha = node->alpha;
                        particle->nodes[i]->shown = 1;
                        if (!world_paused) {
                            switch (particle->kind) {
                            case EFFECT_GUNSHOT:
                            case EFFECT_CHARACTER_VARIANT:
                                model_node_light_at_mesh(particle->model,
                                                         particle->nodes[i]);
                                break;
                            }
                        }
                        if (particle->sets_states) {
                            particle->nodes[i]->states =
                                pass_states_calls_queue(
                                    particle->nodes[i]->states,
                                    STATE_OBJECT_CALLBACK(
                                        particle_draw_states_set),
                                    STATE_OBJECT_CALLBACK(
                                        particle_draw_states_restore),
                                    particle);
                        }
                        if (particle->sizes_nodes) {
                            node_mesh_queue_sized(particle->model,
                                                  particle->nodes[i],
                                                  &particle->size.x);
                            if (particle->buffered && screen_spin_ticks < 0) {
                                node_mesh_queue(particle->model,
                                                particle->nodes[i],
                                                DRAW_GROUP_BUFFER);
                            }
                        } else {
                            mesh_queue_unculled(particle->model,
                                                particle->nodes[i]->states,
                                                particle->mesh, &placed, alpha);
                            if (particle->buffered && screen_spin_ticks < 0) {
                                mesh_queue(particle->model,
                                           particle->nodes[i]->states,
                                           particle->mesh, &placed, alpha,
                                           DRAW_GROUP_BUFFER);
                            }
                        }
                    }
                } else {
                    matrix_load_base();
                    if (vector_length_squared(&particle->angles) <= 0.0F) {
                        matrix_multiply(&camera_matrices.matrices[2]);
                    } else {
                        if (particle->faces_camera) {
                            matrix_multiply(&camera_matrices.matrices[2]);
                        }
                        matrix_rotate_z_radians(particle->angles.z);
                        matrix_rotate_y_radians(particle->angles.y);
                        matrix_rotate_x_radians(particle->angles.x);
                    }
                    matrix_scale_by(&particle->size.x);
                    matrix_move(&particle->position.x);
                    matrix_current_get(&placed);
                    // @hack redundant: the mesh tested against the model's
                    // meshes again, which the test at the top of the walk
                    // has made
                    if (model_file_mesh_count(particle->model->file) >
                        particle->mesh) {
                        if (particle->fades_near) {
                            float distance_squared = vector_distance_squared(
                                &camera.position, &particle->position);
                            if (distance_squared < particle_fade_near) {
                                continue;
                            }
                            if (distance_squared < particle_fade_far) {
                                alpha *= particle_fade_level(distance_squared);
                            }
                        }
                        if (particle->sets_states != 1) {
                            mesh_queue_unculled(particle->model, 0,
                                                particle->mesh, &placed, alpha);
                            if (particle->buffered && screen_spin_ticks < 0) {
                                mesh_queue(particle->model, 0, particle->mesh,
                                           &placed, alpha, DRAW_GROUP_BUFFER);
                            }
                        } else {
                            ModelNode *node = model_node_find(particle->model,
                                                              particle->mesh);
                            node->states = pass_states_calls_queue(
                                node->states,
                                STATE_OBJECT_CALLBACK(particle_draw_states_set),
                                STATE_OBJECT_CALLBACK(
                                    particle_draw_states_restore),
                                particle);
                            mesh_queue_unculled(particle->model, node->states,
                                                particle->mesh, &placed, alpha);
                            if (particle->buffered && screen_spin_ticks < 0) {
                                mesh_queue(particle->model, node->states,
                                           particle->mesh, &placed, alpha,
                                           DRAW_GROUP_BUFFER);
                            }
                        }
                    }
                }
            }
        }
    }
    return 1;
}

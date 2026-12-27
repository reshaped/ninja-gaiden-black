// particle pool, list operations and render states

#include "camera/view.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/draw.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/vertex.h"

// the first particle of the pool whose used is 0, or null
Particle *particle_find_free(void);

Particle particles[PARTICLES];

void particle_reset(Particle *particle)
{
    particle->color = OPAQUE_WHITE;
    particle->used = 0;
    particle->age = 0;
    particle->life = 0;
    particle->mesh = 0;
    vector_set(&particle->size, 1.0F, 1.0F, 1.0F, 0.0F);
    vector_set(&particle->position, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle->last_position, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle->velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle->velocity_scale, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_set(&particle->angles, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&particle->spin, 0.0F, 0.0F, 0.0F, 0.0F);
    particle->trail_count = 1;
    particle->bounce = 0.0F;
    particle->alpha = 1.0F;
    particle->unk_1f4 = 0.0F;
    particle->effect_unit = 0;
    particle->visible = 1;
    particle->faces_camera = 0;
    particle->tied_to_unit = 1;
    for (int i = 0; i < PARTICLE_NODES; i++) {
        particle->nodes[i] = 0;
    }
    particle->effect_period = 1;
    particle->lease = -1;
    particle->node_count = 0;
    particle->unit = 0;
    particle->collides = 0;
    particle->blend = PARTICLE_BLEND_KEEP;
    particle->blend_op = PARTICLE_BLEND_OP_KEEP;
    particle->sizes_nodes = 0;
    particle->tinted = 0;
    particle->sets_states = 0;
    particle->holds_nodes = 0;
    particle->fades_near = 1;
    particle->variant = 0xff;
    particle->buffered = 0;
}

Particle *particle_list_add(ParticleList *list)
{
    if (!list) {
        return 0;
    }
    short last_index = list->last_index;
    if (last_index >= list->last_index_limit) {
        return 0;
    }
    Particle *particle = particle_find_free();
    if (particle) {
        list->last_index = last_index + 1;
        particle->number = last_index + 1;
        particle->used = 1;
        for (int i = 0; i < PARTICLE_NODES; i++) {
            particle->nodes[i] = 0;
        }
        particle->node_count = 0;
        if (list->last) {
            list->last->next = particle;
            particle->previous = list->last;
            particle->next = 0;
            list->last = particle;
        } else {
            particle->next = 0;
            particle->previous = 0;
            list->first = particle;
            list->last = particle;
        }
    }
    return particle;
}

Particle *particle_find_free(void)
{
    Particle *particle = particles;
    for (int i = PARTICLES; i > 0; i--, particle++) {
        if (!particle->used) {
            return particle;
        }
    }
    return 0;
}

int particle_list_remove(ParticleList *list, Particle *particle)
{
    particle->used = 0;
    for (int i = 0; i < PARTICLE_NODES; i++) {
        if (particle->nodes[i] && particle->holds_nodes) {
            node_remove(&particle->model->nodes, particle->nodes[i]);
        }
        particle->nodes[i] = 0;
    }
    particle->node_count = 0;
    if (list->first != particle) {
        if (list->last != particle) {
            particle->previous->next = particle->next;
            particle->next->previous = particle->previous;
        } else {
            list->last = particle->previous;
            list->last->next = 0;
        }
    } else if (particle->next) {
        list->first = particle->next;
        particle->next->previous = 0;
    } else {
        list->first = 0;
        list->last = 0;
    }
    particle->next = 0;
    particle->previous = 0;
    list->last_index--;
    return 1;
}

int particle_list_place(ParticleList *list)
{
    Particle *particle = list->first;
    if (!particle) {
        return 0;
    }
    for (; particle; particle = particle->next) {
        if (particle->used == 1 && particle->visible == 1) {
            matrix_load_base();
            matrix_scale_by(&particle->size.x);
            if (vector_length_squared(&particle->angles) <= 0.0F) {
                matrix_multiply(&camera_matrices.rotation);
            } else {
                matrix_rotate_y_radians(particle->angles.y);
                matrix_rotate_x_radians(particle->angles.x);
            }
            matrix_move(&particle->position.x);
            // @hack redundant: a copy of the current matrix nothing reads
            __declspec(align(16)) Matrix matrix;
            matrix_current_get(&matrix);
        }
    }
    return 1;
}

int particle_list_remove_effect_unit(ParticleList *list, Unit *unit)
{
    Particle *particle = list->first;
    if (!particle) {
        return 0;
    }
    while (particle) {
        Particle *next = particle->next;
        if (particle->effect_unit == unit) {
            particle_list_remove(list, particle);
        }
        particle = next;
    }
    return 1;
}

int particle_list_set_kind_life(ParticleList *list, unsigned char kind,
                                unsigned short life)
{
    Particle *particle = list->first;
    if (!particle) {
        return 0;
    }
    for (; particle; particle = particle->next) {
        if (particle->kind == kind) {
            particle->life = life;
            particle->age = 0;
        }
    }
    return 1;
}

int particle_list_set_unit_kind_life(ParticleList *list, unsigned char kind,
                                     Unit *unit, unsigned short life)
{
    Particle *particle = list->first;
    if (!particle) {
        return 0;
    }
    for (; particle; particle = particle->next) {
        if (particle->kind == kind && particle->unit == unit) {
            particle->life = life;
            particle->age = 0;
        }
    }
    return 1;
}

void particle_draw_states_set(Particle *particle)
{
    if (!particle) {
        return;
    }
    if (particle->blend != PARTICLE_BLEND_KEEP) {
        blend_mode_set(particle->blend);
    }
    if (particle->blend_op != PARTICLE_BLEND_OP_KEEP) {
        blend_op_set(particle->blend_op);
    }
    if (particle->tinted) {
        texture_stage_combiner_set(TINT_STAGE, COMBINER_FACTOR_2X);
        unsigned char red = particle->color_bytes.red;
        unsigned char green = particle->color_bytes.green;
        unsigned char blue = particle->color_bytes.blue;
        unsigned char alpha =
            float_to_int(particle->color_bytes.alpha * particle->alpha);
        render_state_set_cached_inline(D3DRS_TEXTUREFACTOR,
                                       D3DCOLOR_ARGB(alpha, red, green, blue));
    }
}

void particle_draw_states_restore(Particle *particle)
{
    if (!particle) {
        return;
    }
    if (particle->blend_op != PARTICLE_BLEND_OP_KEEP) {
        blend_op_set(BLEND_OP_ADD);
    }
    if (particle->tinted) {
        texture_stage_combiner_set(TINT_STAGE, COMBINER_TEXTURE);
        render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
    }
}

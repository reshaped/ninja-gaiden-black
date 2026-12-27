// the emitter blocks, and the step of the particles they start

#include <stdlib.h>
#include "camera/view.h"
#include "file/loaded.h"
#include "game/play.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/stage.h"

void emitter_particle_step(ParticleList *list, Particle *particle)
{
    float alpha;
    if (particle->emitter_fade_in > particle->age) {
        // @hack redundant: a test for 0, which the test above rules out
        if (particle->emitter_fade_in != 0) {
            alpha = (float)particle->age / (float)particle->emitter_fade_in;
        } else {
            alpha = 1.0F;
        }
    } else {
        unsigned int left = particle->life - particle->age;
        // @hack redundant: a test of emitter_fade_out for 0, which the test
        // before it rules out
        if (particle->emitter_fade_out > left &&
            particle->emitter_fade_out != 0) {
            alpha = (float)left / (float)particle->emitter_fade_out;
        } else {
            alpha = 1.0F;
        }
    }
    if (alpha > particle->vars[EMITTER_VARS_ALPHA_VELOCITY].y) {
        alpha = particle->vars[EMITTER_VARS_ALPHA_VELOCITY].y;
    }
    if (alpha < particle->vars[EMITTER_VARS_ALPHA_VELOCITY].x) {
        alpha = particle->vars[EMITTER_VARS_ALPHA_VELOCITY].x;
    }
    particle->alpha = alpha;
    vector_scale(&particle->velocity, &particle->velocity,
                 particle->vars[EMITTER_VARS_ALPHA_VELOCITY].w);
    particle->size.x += particle->vars[EMITTER_VARS_GROWTH].x;
    particle->size.y += particle->vars[EMITTER_VARS_GROWTH].y;
    particle->size.z += particle->vars[EMITTER_VARS_GROWTH].z;
    particle->spin.x *= particle->vars[EMITTER_VARS_SPIN_SCALE].x;
    particle->spin.y *= particle->vars[EMITTER_VARS_SPIN_SCALE].y;
    particle->spin.z *= particle->vars[EMITTER_VARS_SPIN_SCALE].z;
    if (!(particle->emitter_variant & EMITTER_ALONG)) {
        return;
    }
    Vector rows[4];
    matrix_copy_inline((Matrix *)rows, &matrix_base);
    // @hack spelling: each test here and below starts with 0.0F. velocity.x !=
    // 0.0F puts the field first
    if (0.0F != particle->velocity.x || 0.0F != particle->velocity.y ||
        0.0F != particle->velocity.z) {
        rows[2].x = camera.position.x - particle->position.x;
        rows[2].y = camera.position.y - particle->position.y;
        rows[2].z = camera.position.z - particle->position.z;
        if (0.0F != rows[2].x || 0.0F != rows[2].y || 0.0F != rows[2].z) {
            switch (particle->emitter_variant) {
            case EMITTER_ALONG_X:
                vector_copy3(&rows[0], &particle->velocity);
                vector_cross(&rows[1], &rows[2], &rows[0]);
                break;
            case EMITTER_ALONG_X_BACK:
                vector_scale(&rows[0], &particle->velocity, -1.0F);
                vector_cross(&rows[1], &rows[2], &rows[0]);
                break;
            case EMITTER_ALONG_Y:
                vector_copy3(&rows[1], &particle->velocity);
                vector_cross(&rows[0], &rows[1], &rows[2]);
                break;
            case EMITTER_ALONG_Y_BACK:
                vector_scale(&rows[1], &particle->velocity, -1.0F);
                vector_cross(&rows[0], &rows[1], &rows[2]);
                break;
            }
            vector_cross(&rows[2], &rows[0], &rows[1]);
            vector_normalize(&rows[0], &rows[0]);
            vector_normalize(&rows[1], &rows[1]);
            vector_normalize(&rows[2], &rows[2]);
        }
    }
    matrix_angle_radians_xyz(&particle->angles.x, (Matrix *)rows);
}

int emitter_block_start(Stage *stage, EmitterBlock *emitter)
{
    unsigned char draw =
        emitter->draws_singly ? PARTICLE_DRAW_MESHES : PARTICLE_DRAW_QUEUED;
    emitter->steps = 0;
    Model *model = emitter_model(stage, emitter);
    emitter->list = particle_list_take(model, draw, emitter_particle_step, 0);
    if (emitter->list) {
        emitter->list->wind = emitter->wind;
        emitter->list->key.depth = emitter->depth;
        emitter->list->meshes_end = PARTICLE_MESHES_REMOVE;
        emitter->list->last_index_limit = emitter->last_index_limit;
    }
    return 0;
}

// base moved at random by up to spread either way
#define RANDOM_SPREAD(base, spread)                                            \
    ((random_fraction() - 0.5F) * (spread) * 2.0F + (base))

int emitter_block_step(Stage *stage, EmitterBlock *emitter)
{
    if (!emitter->list) {
        return 1;
    }
    if (world_paused) {
        return 1;
    }
    __declspec(align(16)) Matrix to_world;
    matrix_copy_inline(&to_world, &map_frames[stage->map_frame].to_world);
    int count;
    if (emitter->signal >= 0 &&
        !stage_signal_find(stage->id, emitter->signal)) {
        count = 0;
        // @bug logic: the increment below makes steps 1 again. emitters with
        // period <= 0 only fire at step 0, so they never fire if the signal
        // is off on the first step
        emitter->steps = 0;
    } else {
        count = 0;
        if (emitter->period > 0) {
            if (emitter->steps % emitter->period == 0) {
                count = emitter->count;
            }
        } else if (emitter->steps == 0) {
            count = emitter->count;
        }
    }
    emitter->steps++;
    if (count <= 0) {
        return 0;
    }
    Vector no_throw = {0.0F};
    Particle particle;
    particle_reset(&particle);
    particle.model = emitter_model(stage, emitter);
    particle.mesh = emitter->mesh;
    particle.life = emitter->life;
    particle.fall = emitter->fall;
    particle.trail_count = emitter->trail_count;
    particle.color = emitter->color;
    particle.meshes = 0;
    particle.kind = 0;
    // @hack redundant: particle_reset already set alpha to 1
    particle.alpha = 1.0F;
    particle.vars[EMITTER_VARS_GROWTH].x = emitter->growth.x;
    particle.vars[EMITTER_VARS_GROWTH].y = emitter->growth.y;
    particle.vars[EMITTER_VARS_GROWTH].z = emitter->growth.z;
    particle.vars[EMITTER_VARS_SPIN_SCALE].x = emitter->spin_scale.x;
    particle.vars[EMITTER_VARS_SPIN_SCALE].y = emitter->spin_scale.y;
    particle.vars[EMITTER_VARS_SPIN_SCALE].z = emitter->spin_scale.z;
    particle.faces_camera = emitter->variant == EMITTER_FACES_CAMERA;
    particle.emitter_variant = emitter->variant;
    // @bug arithmetic: the mask clears the low four bits of fade_in. values
    // below 16 skip the fade
    //
    // @bug uninitialized: bits 16 to 19 of emitter_fades survive the mask and
    // get ORed into the low four bits of emitter_fade_out
    particle.emitter_fades =
        (particle.emitter_fades & 0xffff000f | emitter->fade_in) & 0xffff0 |
        emitter->fade_out << 16;
    particle.vars[EMITTER_VARS_ALPHA_VELOCITY].x = emitter->alpha_least;
    particle.vars[EMITTER_VARS_ALPHA_VELOCITY].y = emitter->alpha_most;
    particle.vars[EMITTER_VARS_ALPHA_VELOCITY].z = 0.0F;
    particle.vars[EMITTER_VARS_ALPHA_VELOCITY].w = emitter->velocity_scale;
    matrix_push(&to_world);
    Vector from;
    matrix_current_transform_point(&from.x, &emitter->point.x);
    Vector up;
    matrix_current_transform_direction(&up.x, &emitter->direction.x);
    vector_normalize(&up, &up);
    matrix_pop(1);
    // @hack redundant: angles and spin made 0, as particle_reset has done
    particle.angles.x = 0.0F;
    particle.angles.y = 0.0F;
    particle.angles.z = 0.0F;
    particle.angles.w = 0.0F;
    particle.spin.x = 0.0F;
    particle.spin.y = 0.0F;
    particle.spin.z = 0.0F;
    particle.spin.w = 0.0F;
    matrix_stack_push();
    // align y with up. build the other axes from world z unless up lies
    // within 45 degrees of either z direction, then use world x
    {
        __declspec(align(16)) Matrix axes;
        matrix_copy_inline(&axes, &matrix_base);
        axes.m[4] = up.x;
        axes.m[5] = up.y;
        axes.m[6] = up.z;
        float dot = vector_dot_inline(&up, (Vector *)&axes.m[8]);
        if (float_abs(dot) > EIGHTH_TURN_COSINE) {
            vector_cross((Vector *)&axes.m[8], (Vector *)&axes.m[0],
                         (Vector *)&axes.m[4]);
            vector_cross((Vector *)&axes.m[0], (Vector *)&axes.m[4],
                         (Vector *)&axes.m[8]);
        } else {
            vector_cross((Vector *)&axes.m[0], (Vector *)&axes.m[4],
                         (Vector *)&axes.m[8]);
            vector_cross((Vector *)&axes.m[8], (Vector *)&axes.m[0],
                         (Vector *)&axes.m[4]);
        }
        // @bug arithmetic: only x and y are normalized. the length of z
        // scales the ellipsoid's reach along z to 71 to 100% of away_reach
        vector_normalize((Vector *)&axes.m[0], (Vector *)&axes.m[0]);
        vector_normalize((Vector *)&axes.m[4], (Vector *)&axes.m[4]);
        matrix_copy_inline(&matrix_current, &axes);
    }
    for (int remaining = count; remaining > 0; --remaining) {
        vector_copy3(&particle.position, &from);
        if (emitter->away_reach > 0.0F || emitter->away_rise > 0.0F) {
            // a point of the ellipsoid, at a random tilt and turn. w is its
            // distance from the y axis
            Vector away;
            float tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                 &away.y, &away.w);
            angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),
                                 &away.z, &away.x);
            away.w = emitter->away_reach * away.w;
            away.x *= away.w;
            away.z *= away.w;
            away.y = emitter->away_rise * away.y;
            matrix_transform_point(&matrix_current, &away.x, &away.x);
            particle.position.x += away.x;
            particle.position.y += away.y;
            particle.position.z += away.z;
        }
        vector_scale(&particle.velocity, &up,
                     RANDOM_SPREAD(emitter->speed, emitter->speed_spread));
        Vector push;
        float push_tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
        angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                             &push.y, &push.w);
        angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)), &push.z,
                             &push.x);
        push.x *= push.w;
        push.z *= push.w;
        vector_scale(&push, &push,
                     RANDOM_SPREAD(emitter->push, emitter->push_spread));
        particle.velocity.x += push.x;
        particle.velocity.y += push.y;
        particle.velocity.z += push.z;
        if (emitter->bounce) {
            float into = vector_dot_inline(&up, &particle.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                particle.velocity.x += push.x;
                particle.velocity.y += push.y;
                particle.velocity.z += push.z;
            }
        }
        particle.size.x = particle.size.y = particle.size.z =
            RANDOM_SPREAD(emitter->size, emitter->size_spread);
        if (!(emitter->variant & EMITTER_ALONG)) {
            particle.angles.x =
                RANDOM_SPREAD(emitter->angles.x, emitter->angles_spread.x);
            particle.angles.y =
                RANDOM_SPREAD(emitter->angles.y, emitter->angles_spread.y);
            particle.angles.z =
                RANDOM_SPREAD(emitter->angles.z, emitter->angles_spread.z);
            particle.spin.x =
                RANDOM_SPREAD(emitter->spin.x, emitter->spin_spread.x);
            particle.spin.y =
                RANDOM_SPREAD(emitter->spin.y, emitter->spin_spread.y);
            particle.spin.z =
                RANDOM_SPREAD(emitter->spin.z, emitter->spin_spread.z);
        }
        particle_emit(emitter->list, &particle, &no_throw.x);
    }
    matrix_pop(1);
    return 0;
}

int emitter_block_stop(EmitterBlock *emitter)
{
    if (emitter->list) {
        particle_list_free(emitter->list);
        emitter->list = 0;
    }
    return 0;
}

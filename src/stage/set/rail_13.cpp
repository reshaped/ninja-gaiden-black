// STG_RAIL_13's particle bursts and fading pieces in scene 0x60

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/draw_queue.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/set/rail.h"
#include "stage/stage.h"
#include "system/compiler.h"

// the bursts start near this segment, in the space of the stage's MapFrame
Vector rail_13_line[2] = {
#include "stage/set/rail_13/rail_13_line.inc"
};

ParticleList *rail_13_particles = 0;

ParticleList *rail_13_sparks = 0;

// set by chance, a step at a time. every particle of FLASHING_MESH reads it
unsigned char rail_13_flash = 0;

// the particles' meshes, by which rail_13_particle_step steps each
#define SHED_MESH 0x5d
#define SHEDDING_MESH 0x5e // sheds a SHED_MESH halfway through its life
#define FLARE_MESH 0x5f // sized by its alpha, which flickers
#define SPARK_MESH 0x60
#define FLASHING_MESH 0x6a
#define FIRST_FALLING_MESH 0x70 // base mesh ID for four falling meshes

#define ALPHA_MOST 0.95F
#define VELOCITY_KEPT 0.95F
#define GROWTH 0.06F // size gained a step
#define SHEDDING_GROWTH 0.03F
#define FLASHING_ALPHA_MOST 0.5F
#define FLASH_ALPHA_MOST 0.9F // the same, in a flash
// how far toward the camera a FLARE_MESH stands from vars[0]
#define FLARE_TOWARD_CAMERA 2.0F
// spins are random, up to half their span either way, in radians a step
#define SHED_SPIN_SPAN (TURN_RADIANS / 400)

void rail_13_particle_step(ParticleList *list, Particle *particle)
{
    int age = particle->signed_age;
    float alpha;
    // @hack redundant: the returns for FLASHING_MESH, for SHED_MESH and for a
    // SHEDDING_MESH as it sheds. each skips only the barrier at the end
    if (particle->mesh == FLASHING_MESH) {
        int half = particle->life / 2;
        alpha = half > age
                    ? 1.0F
                    : (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        if (alpha > FLASHING_ALPHA_MOST) {
            alpha = FLASHING_ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        if (!particle->ignores_flash && *particle->flash) {
            alpha *= 2.0F;
        }
        if (alpha > FLASH_ALPHA_MOST) {
            alpha = FLASH_ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        particle->size.x += GROWTH;
        particle->size.y += GROWTH;
        particle->size.z += GROWTH;
        particle->velocity.x *= VELOCITY_KEPT;
        particle->velocity.y *= VELOCITY_KEPT;
        particle->velocity.z *= VELOCITY_KEPT;
        return;
    } else if (particle->mesh == SHEDDING_MESH) {
        int half = particle->life / 2;
        alpha = half > age
                    ? 1.0F
                    : (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        if (alpha > ALPHA_MOST) {
            alpha = ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        particle->size.x += SHEDDING_GROWTH;
        particle->size.y += SHEDDING_GROWTH;
        particle->size.z += SHEDDING_GROWTH;
        particle->velocity.x *= VELOCITY_KEPT;
        particle->velocity.y *= VELOCITY_KEPT;
        particle->velocity.z *= VELOCITY_KEPT;
        if (half == age) {
            Vector no_throw = {0.0F};
            Particle made;
            particle_reset(&made);
            made.trail_count = 0;
            // @hack redundant: particle_reset set alpha to 1. SHED_MESH
            // never reads ignores_flash
            made.alpha = 1.0F;
            vector_copy3(&made.position, &particle->position);
            made.life = 180;
            made.fall = 0.0F;
            made.model = particle->model;
            made.meshes = 0;
            made.kind = 0;
            made.faces_camera = 1;
            made.mesh = SHED_MESH;
            made.ignores_flash = 1;
            vector_copy3(&made.velocity, &particle->velocity);
            made.angles.z = random_fraction() * TURN_RADIANS;
            made.spin.z = (RANDOM_FRACTION() - 0.5F) * SHED_SPIN_SPAN;
            made.size.x = made.size.y = made.size.z = particle->size.x;
            particle_emit(list, &made, &no_throw.x);
            return;
        }
    } else if (particle->mesh == SHED_MESH) {
        if (particle->life / 2 < age) {
            alpha = (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        } else if (particle->life / 4 > age) {
            alpha = particle->age * (1.0F / particle->life) * 4.0F;
        } else {
            alpha = 1.0F;
        }
        if (alpha > ALPHA_MOST) {
            alpha = ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        particle->size.x += GROWTH;
        particle->size.y += GROWTH;
        particle->size.z += GROWTH;
        particle->velocity.x *= VELOCITY_KEPT;
        particle->velocity.y *= VELOCITY_KEPT;
        particle->velocity.z *= VELOCITY_KEPT;
        return;
    } else {
        float limit;
        if (particle->mesh == SPARK_MESH) {
            float fade =
                particle->life / 2 < age
                    ? (1.0F - particle->age * (1.0F / particle->life)) * 2.0F
                    : 1.0F;
            alpha = (random_fraction() + 0.5F) * fade;
            limit = ALPHA_MOST;
        } else if (particle->mesh == FLARE_MESH) {
            float fade =
                particle->life / 2 < age
                    ? (1.0F - particle->age * (1.0F / particle->life)) * 2.0F
                    : 1.0F;
            alpha = (random_fraction() + 0.5F) * fade;
            if (alpha > ALPHA_MOST) {
                alpha = ALPHA_MOST;
            } else if (alpha < 0.0F) {
                alpha = 0.0F;
            }
            particle->alpha = alpha;
            particle->size.x = particle->size.y = particle->size.z =
                alpha * 2.0F + 3.0F;
            Vector toward;
            vector_subtract(&toward, &camera.position, &particle->vars[0]);
            vector_set_length(&toward, &toward, FLARE_TOWARD_CAMERA);
            vector_add(&particle->position, &particle->vars[0], &toward);
            return;
        } else if (particle->life * 4 / 5 < age) {
            alpha = (1.0F - particle->age * (1.0F / particle->life)) * 5.0F;
            limit = 1.0F;
        } else {
            particle->alpha = 1.0F;
            return;
        }
        if (alpha > limit) {
            alpha = limit;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
    }
    // @hack redundant: the barrier orders no stores that need it
    _WriteBarrier();
}

#define SPARKS_DEPTH 50.0F

void rail_13_lists_start(Stage *stage)
{
    ParticleList *list = particle_list_take(
        stage->model, PARTICLE_DRAW_ANIMATED, rail_13_particle_step, 0);
    rail_13_particles = list;
    if (list) {
        // @hack redundant: wind starts at 0. neither list uses meshes_end
        list->wind = 0.0F;
        list->meshes_end = PARTICLE_MESHES_REMOVE;
        list->last_index_limit *= 3;
        list = particle_list_take(stage->model, PARTICLE_DRAW_QUEUED,
                                  rail_13_particle_step, 0);
        rail_13_sparks = list;
        if (list) {
            list->wind = 0.0F;
            list->meshes_end = PARTICLE_MESHES_REMOVE;
            list->key.depth = SPARKS_DEPTH;
        }
    }
}

void rail_13_lists_end(void)
{
    if (rail_13_particles) {
        particle_list_free(rail_13_particles);
        rail_13_particles = 0;
    }
    if (rail_13_sparks) {
        particle_list_free(rail_13_sparks);
        rail_13_sparks = 0;
    }
}

#define PARTICLES_SCENE 0x60
// fade start times by mesh in scene steps
#define FIRST_FADE_CLOCK 270
#define SECOND_FADE_CLOCK 300
#define FIRST_FADE_MESH 0x2b
#define SECOND_FADE_MESH 0x2c
#define FADED_CLOCK 361 // both fades are over

// one chance in each denominator. roll for a flash and burst per step,
// then for falling particles per burst
#define FLASH_CHANCE 16
#define BURST_CHANCE 6
#define FALLING_CHANCE 4
// a burst's particles of each kind. each falling one picks its mesh at random
#define SHEDDING_PARTICLES 16
#define FLASHING_PARTICLES 12
#define FALLING_PARTICLES 4
#define SPARKS 32
#define SPIN_SPAN (TURN_RADIANS / 800)
#define FALLING_SPIN_SPAN (TURN_RADIANS / 40)

// a burst starts 3 to 6 units to a random side of a random point of
// rail_13_line
//
// @hack spelling: each length uses the body of random_fraction() inline
void rail_13_step(Stage *stage)
{
    if (scene_current == SCENE_NONE) {
        if (stage_signal_find(STG_RAIL_13, RAIL_13_FADED_SIGNAL)) {
            for (int i = 0; i < stage->count; i++) {
                StagePiece *piece = &stage->pieces[i];
                if (piece->used && (piece->mesh == FIRST_FADE_MESH ||
                                    piece->mesh == SECOND_FADE_MESH)) {
                    piece->kind = PIECE_STORE_HIDDEN_ONCE;
                }
            }
        }
        return;
    }
    if (scene_current != PARTICLES_SCENE) {
        return;
    }
    if (world_paused) {
        return;
    }
    // @bug logic: a missing particle list also skips the fades and the signal
    // that keeps the faded pieces hidden
    if (!rail_13_particles || !rail_13_sparks) {
        return;
    }
    rail_13_flash = rand() % FLASH_CHANCE == 0;
    if (rand() % BURST_CHANCE == 0) {
        matrix_stack_push();
        Vector place;
        vector_subtract(&place, &rail_13_line[1], &rail_13_line[0]);
        vector_scale(&place, &place, random_fraction());
        vector_add(&place, &rail_13_line[0], &place);
        matrix_load(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&place.x);
        matrix_pop(1);
        float length = (rand() * (1.0F / (RAND_MAX + 1.0F)) + 1.0F) * 3.0F;
        float heading = ANGLE_RADIANS(rand() * (ANGLE_TURN / (RAND_MAX + 1)));
        place.x += cos(heading) * length;
        place.z += sin(heading) * length;
        Vector no_throw = {0.0F};
        Particle particle;
        particle_reset(&particle);
        particle.model = stage->model;
        // @hack spelling: vector_copy3 could replace the separate stores, which
        // write x and z before y
        //
        // @hack redundant: particle_reset already set alpha and angles.y
        particle.position.x = place.x;
        particle.position.z = place.z;
        particle.vars[0].x = place.x;
        particle.vars[0].z = place.z;
        particle.alpha = 1.0F;
        particle.life = 90;
        particle.trail_count = 0;
        particle.fall = 0.0F;
        particle.meshes = 0;
        particle.kind = 0;
        particle.faces_camera = 1;
        particle.ignores_flash = 0;
        particle.flash = &rail_13_flash;
        particle.position.y = place.y;
        particle.vars[0].y = place.y;
        particle.mesh = FLARE_MESH;
        particle_emit(rail_13_particles, &particle, &no_throw.x);
        // shedding and falling particles take random shares of this drift
        length = (rand() * (1.0F / (RAND_MAX + 1.0F))) * 0.25F + 0.5F;
        heading = ANGLE_RADIANS(rand() * (ANGLE_TURN / (RAND_MAX + 1)));
        Vector drift;
        // @hack redundant: nothing reads drift.w
        drift.y = random_fraction() * 0.5F;
        drift.w = 1.0F;
        drift.x = sin(heading) * length;
        drift.z = cos(heading) * length;
        for (int i = 0; i < SHEDDING_PARTICLES; i++) {
            vector_scale(&particle.velocity, &drift,
                         random_fraction() * random_fraction());
            length = (rand() * (1.0F / (RAND_MAX + 1.0F)) + 1.0F) * 0.04F;
            heading = ANGLE_RADIANS(rand() * (ANGLE_TURN / (RAND_MAX + 1)));
            particle.velocity.x += cos(heading) * length;
            particle.velocity.y += (random_fraction() - 0.5F) * 0.02F;
            particle.velocity.z += sin(heading) * length;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.spin.z = (random_fraction() - 0.5F) * SPIN_SPAN;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 3.0F + 5.0F;
            particle.mesh = SHEDDING_MESH;
            particle_emit(rail_13_particles, &particle, &no_throw.x);
        }
        particle.life = 180;
        for (int i = 0; i < FLASHING_PARTICLES; i++) {
            length = (rand() * (1.0F / (RAND_MAX + 1.0F))) * 0.12F + 0.08F;
            heading = ANGLE_RADIANS(rand() * (ANGLE_TURN / (RAND_MAX + 1)));
            particle.velocity.x = cos(heading) * length;
            particle.velocity.y = (random_fraction() - 0.5F) * 0.02F;
            particle.velocity.z = sin(heading) * length;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.spin.z = (random_fraction() - 0.5F) * SPIN_SPAN;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 3.0F + 5.0F;
            particle.mesh = FLASHING_MESH;
            particle_emit(rail_13_particles, &particle, &no_throw.x);
        }
        particle.angles.y = 0.0F;
        particle.spin.z = 0.0F;
        particle.life = 90;
        particle.faces_camera = 0;
        particle.fall = 0.4F;
        if (rand() % FALLING_CHANCE == 0) {
            for (int i = 0; i < FALLING_PARTICLES; i++) {
                switch (rand() % 4) {
                case 0:
                    particle.mesh = FIRST_FALLING_MESH;
                    break;
                case 1:
                    particle.mesh = FIRST_FALLING_MESH + 1;
                    break;
                case 2:
                    particle.mesh = FIRST_FALLING_MESH + 2;
                    break;
                case 3:
                    particle.mesh = FIRST_FALLING_MESH + 3;
                    break;
                }
                vector_scale(&particle.velocity, &drift,
                             random_fraction() * random_fraction());
                length = (rand() * (1.0F / (RAND_MAX + 1.0F))) * 0.025F + 0.05F;
                heading = ANGLE_RADIANS(rand() * (ANGLE_TURN / (RAND_MAX + 1)));
                particle.velocity.x += cos(heading) * length;
                particle.velocity.z += sin(heading) * length;
                particle.velocity.y += random_fraction() * 0.05F;
                particle.angles.x = random_fraction() * TURN_RADIANS;
                particle.angles.y = random_fraction() * TURN_RADIANS;
                particle.spin.x =
                    (random_fraction() - 0.5F) * FALLING_SPIN_SPAN;
                particle.spin.y =
                    (random_fraction() - 0.5F) * FALLING_SPIN_SPAN;
                particle.size.x = particle.size.y = particle.size.z =
                    random_fraction() * 1.5F + 1.0F;
                particle_emit(rail_13_particles, &particle, &no_throw.x);
            }
        }
        particle_reset(&particle);
        particle.fall = 0.1F;
        // @hack redundant: particle_reset already set alpha. model, meshes and
        // kind retain their earlier values
        particle.alpha = 1.0F;
        particle.life = 90;
        particle.trail_count = 0;
        particle.model = stage->model;
        particle.meshes = 0;
        particle.kind = 0;
        particle.faces_camera = 1;
        particle.mesh = SPARK_MESH;
        vector_copy3(&particle.position, &place);
        for (int i = 0; i < SPARKS; i++) {
            length = (rand() * (1.0F / (RAND_MAX + 1.0F))) * 0.15F + 0.1F;
            heading = ANGLE_RADIANS(rand() * (ANGLE_TURN / (RAND_MAX + 1)));
            particle.velocity.x = cos(heading) * length;
            particle.velocity.y = random_fraction() * 0.05F;
            particle.velocity.z = sin(heading) * length;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.size.x = particle.size.y = particle.size.z = 0.3F;
            particle_emit(rail_13_sparks, &particle, &no_throw.x);
        }
    }
    if (scene_clock == FIRST_FADE_CLOCK || scene_clock == SECOND_FADE_CLOCK) {
        // @hack spelling: a sentinel and a switch take the place of a ?:
        // expression
        unsigned short mesh = 0xffff;
        switch (scene_clock) {
        case FIRST_FADE_CLOCK:
            mesh = FIRST_FADE_MESH;
            break;
        case SECOND_FADE_CLOCK:
            mesh = SECOND_FADE_MESH;
            break;
        }
        for (int i = 0; i < stage->count; i++) {
            StagePiece *piece = &stage->pieces[i];
            if (piece->used && mesh == piece->mesh) {
                piece->kind = PIECE_FADE_OUT;
            }
        }
    }
    // @hack redundant: stage_signal_raise checks the signal itself
    if (scene_clock == FADED_CLOCK &&
        !stage_signal_find(STG_RAIL_13, RAIL_13_FADED_SIGNAL)) {
        stage_signal_raise(STG_RAIL_13, RAIL_13_FADED_SIGNAL);
    }
}

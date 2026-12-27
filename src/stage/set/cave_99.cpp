// STG_CAVE_99's sprays. they start by scene_clock in two scenes, by the units
// in play and by the steps of STG_CAVE_02's reveal signal. all go on
// cave_99_spray_list, and the other two lists stay empty

#include <stdlib.h>
#include "game/play.h"
#include "map/frame.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "scene/scene.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/cave.h"
#include "stage/set/particle_spellings.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the meshes of the stage's model that the sprays throw
#define STREAK_MESH 4
#define SPRAY_MESH 5
#define FALLING_SPRAY_MESH 6

// emit count particles from an ellipsoid centered on (at_x, at_y, at_z) in
// map space. rise is the vertical radius and reach the horizontal radius.
// recompute speed for each particle, add a random push and flip downward
// velocities upward. stage comes from the caller.
//
// @hack redundant: each spray repeats the initial color, alpha, angles and
// spin from particle_reset
//
// @bug arithmetic: the z axis keeps its cross product length, about 0.71 to
// 1, so the ellipsoid can shrink along z
#define SPRAY(count, at_x, at_y, at_z, mesh_index, particle_fall, reach, rise, \
              speed, push_base, push_range, size_base, size_range, spin_span)  \
    {                                                                          \
        Vector no_throw = {0.0F};                                              \
        ParticleVectors particle;                                              \
        particle_reset((Particle *)&particle);                                 \
        particle.model = stage->model;                                         \
        particle.trail_count = 0;                                              \
        particle.color = OPAQUE_WHITE;                                         \
        particle.meshes = 0;                                                   \
        particle.kind = 0;                                                     \
        particle.alpha = 1.0F;                                                 \
        particle.growth.x = SPRAY_GROWTH;                                      \
        particle.growth.y = SPRAY_GROWTH;                                      \
        particle.growth.z = SPRAY_GROWTH;                                      \
        particle.growth.w = 0.0F;                                              \
        particle.spin_scale.x = 1.0F;                                          \
        particle.spin_scale.y = 1.0F;                                          \
        particle.spin_scale.z = 1.0F;                                          \
        particle.spin_scale.w = 0.0F;                                          \
        particle.alpha_velocity.x = 0.0F;                                      \
        particle.alpha_velocity.y = 1.0F;                                      \
        particle.alpha_velocity.z = 0.0F;                                      \
        particle.alpha_velocity.w = SPRAY_DRAG;                                \
        Vector point = {at_x, at_y, at_z, 0.0F};                               \
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};                                  \
        matrix_push(&map_frames[stage->map_frame].to_world);                   \
        matrix_current_transform_point_in_place(&point.x);                     \
        matrix_current_transform_direction_in_place(&up.x);                    \
        matrix_pop(1);                                                         \
        particle.angles.x = 0.0F;                                              \
        particle.angles.y = 0.0F;                                              \
        particle.angles.z = 0.0F;                                              \
        particle.angles.w = 0.0F;                                              \
        particle.spin.x = 0.0F;                                                \
        particle.spin.y = 0.0F;                                                \
        particle.spin.z = 0.0F;                                                \
        particle.spin.w = 0.0F;                                                \
        particle.emitter_variant = EMITTER_FACES_CAMERA;                       \
        particle.mesh = mesh_index;                                            \
        particle.fall = particle_fall;                                         \
        particle.faces_camera = 1;                                             \
        particle.emitter_fades = FADES_PACKED(particle.emitter_fades,          \
                                              SPRAY_FADE_IN, SPRAY_FADE_OUT);  \
        matrix_push(0);                                                        \
        {                                                                      \
            Vector axes[4];                                                    \
            matrix_base_get((Matrix *)axes);                                   \
            axes[1].x = up.x;                                                  \
            axes[1].y = up.y;                                                  \
            axes[1].z = up.z;                                                  \
            float dot = vector_dot(&up, &axes[2]);                             \
            if (float_abs(dot) > EIGHTH_TURN_COSINE) {                         \
                vector_cross(&axes[2], &axes[0], &axes[1]);                    \
                vector_cross(&axes[0], &axes[1], &axes[2]);                    \
            } else {                                                           \
                vector_cross(&axes[0], &axes[1], &axes[2]);                    \
                vector_cross(&axes[2], &axes[0], &axes[1]);                    \
            }                                                                  \
            vector_normalize(&axes[0], &axes[0]);                              \
            vector_normalize(&axes[1], &axes[1]);                              \
            matrix_load((Matrix *)axes);                                       \
        }                                                                      \
        for (int i = 0; i < count; i++) {                                      \
            particle.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;       \
            vector_copy3(&particle.position, &point);                          \
            {                                                                  \
                Vector away;                                                   \
                float tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);  \
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),   \
                                     &away.y, &away.w);                        \
                angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),   \
                                     &away.z, &away.x);                        \
                away.w *= reach;                                               \
                away.x *= away.w;                                              \
                away.z *= away.w;                                              \
                away.y *= rise;                                                \
                matrix_current_transform_point_in_place(&away.x);              \
                vector_add(&particle.position, &particle.position, &away);     \
            }                                                                  \
            vector_scale(&particle.velocity, &up, speed);                      \
            Vector push;                                                       \
            float push_tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2); \
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),  \
                                 &push.y, &push.w);                            \
            angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),       \
                                 &push.z, &push.x);                            \
            push.x *= push.w;                                                  \
            push.z *= push.w;                                                  \
            vector_scale(&push, &push, random_around(push_base, push_range));  \
            vector_add(&particle.velocity, &particle.velocity, &push);         \
            float into = vector_dot(&up, &particle.velocity);                  \
            if (into < 0.0F) {                                                 \
                vector_scale(&push, &up, into * -2.0F);                        \
                vector_add(&particle.velocity, &particle.velocity, &push);     \
            }                                                                  \
            particle.size.x = particle.size.y = particle.size.z =              \
                random_around(size_base, size_range);                          \
            particle.spin.z = (random_fraction() - 0.5F) * spin_span;          \
            particle_emit(cave_99_spray_list, (Particle *)&particle,           \
                          &no_throw.x);                                        \
        }                                                                      \
        matrix_pop(1);                                                         \
    }

ParticleList *cave_99_spray_list = 0;

// nothing is emitted on these two
ParticleList *cave_99_large_list = 0;

ParticleList *cave_99_last_list = 0;

int cave_99_sprays_start(Stage *stage)
{
    cave_99_spray_list = particle_list_take(
        stage->model, PARTICLE_DRAW_ANIMATED, emitter_particle_step, 0);
    if (cave_99_spray_list) {
        // @hack redundant: in all three starts, wind stored as
        // particle_list_take leaves it, and meshes_end, which no spray uses
        cave_99_spray_list->wind = 0.0F;
        cave_99_spray_list->meshes_end = PARTICLE_MESHES_REMOVE;
    }
    return 0;
}

#define SPRAYS_4C_SCENE 0x4c
#define ALONG_VELOCITY_FADE_IN 0
#define ALONG_VELOCITY_FADE_OUT 10
// scene_clock at the last spray's start and the time to travel its line.
// the spray stays at the endpoint
#define LINE_SPRAY_CLOCK 350
#define LINE_SPRAY_CLOCKS 160

int cave_99_scene_4c_sprays_emit(Stage *stage)
{
    if (scene_current != SPRAYS_4C_SCENE) {
        return 1;
    }
    if (world_paused) {
        return 1;
    }
    if (scene_clock == 320) {
        Vector no_throw = {0.0F};
        ParticleVectors particle;
        particle_reset((Particle *)&particle);
        particle.model = stage->model;
        particle.trail_count = 0;
        particle.color = OPAQUE_WHITE;
        particle.meshes = 0;
        particle.kind = 0;
        particle.alpha = 1.0F;
        particle.growth.x = SPRAY_GROWTH;
        particle.growth.y = SPRAY_GROWTH;
        particle.growth.z = SPRAY_GROWTH;
        particle.growth.w = 0.0F;
        particle.spin_scale.x = 1.0F;
        particle.spin_scale.y = 1.0F;
        particle.spin_scale.z = 1.0F;
        particle.spin_scale.w = 0.0F;
        particle.alpha_velocity.x = 0.0F;
        particle.alpha_velocity.y = 1.0F;
        particle.alpha_velocity.z = 0.0F;
        particle.alpha_velocity.w = SPRAY_DRAG;
        Vector point = {13.08F, -26.89F, 79.38F, 0.0F};
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&point.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        particle.angles.x = 0.0F;
        particle.angles.y = 0.0F;
        particle.angles.z = 0.0F;
        particle.angles.w = 0.0F;
        particle.spin.x = 0.0F;
        particle.spin.y = 0.0F;
        particle.spin.z = 0.0F;
        particle.spin.w = 0.0F;
        particle.emitter_variant = EMITTER_ALONG_Y;
        particle.mesh = STREAK_MESH;
        particle.life = 20;
        particle.fall = 0.0F;
        // @hack redundant: faces_camera stored as particle_reset leaves it
        particle.faces_camera = 0;
        particle.emitter_fades =
            FADES_PACKED(particle.emitter_fades, ALONG_VELOCITY_FADE_IN,
                         ALONG_VELOCITY_FADE_OUT);
        matrix_push(0);
        {
            Vector axes[4];
            matrix_base_get((Matrix *)axes);
            axes[1].x = up.x;
            axes[1].y = up.y;
            axes[1].z = up.z;
            float dot = vector_dot(&up, &axes[2]);
            if (float_abs(dot) > EIGHTH_TURN_COSINE) {
                vector_cross(&axes[2], &axes[0], &axes[1]);
                vector_cross(&axes[0], &axes[1], &axes[2]);
            } else {
                vector_cross(&axes[0], &axes[1], &axes[2]);
                vector_cross(&axes[2], &axes[0], &axes[1]);
            }
            vector_normalize(&axes[0], &axes[0]);
            vector_normalize(&axes[1], &axes[1]);
            matrix_load((Matrix *)axes);
        }
        for (int i = 0; i < 8; i++) {
            vector_copy3(&particle.position, &point);
            {
                Vector away;
                float tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                     &away.y, &away.w);
                angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),
                                     &away.z, &away.x);
                away.w *= 0.75F;
                away.x *= away.w;
                away.z *= away.w;
                away.y *= 0.25F;
                matrix_current_transform_point_in_place(&away.x);
                vector_add(&particle.position, &particle.position, &away);
            }
            vector_scale(&particle.velocity, &up, 0.0F);
            Vector push;
            float push_tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),
                                 &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.075F, 0.1F));
            vector_add(&particle.velocity, &particle.velocity, &push);
            float into = vector_dot(&up, &particle.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&particle.velocity, &particle.velocity, &push);
            }
            particle.size.x = particle.size.y = particle.size.z =
                random_around(0.75F, 1.0F);
            particle_emit(cave_99_spray_list, (Particle *)&particle,
                          &no_throw.x);
        }
        matrix_pop(1);
    }
    if (scene_clock == 322) {
        SPRAY(12, 13.08F, -26.89F, 79.38F, SPRAY_MESH, 0.0F, 0.75F, 0.25F, 0.0F,
              0.025F, 0.05F, 1.5F, 1.0F, SPRAY_SPIN_SPAN)
    }
    if (scene_clock == 322) {
        SPRAY(12, 13.08F, -26.89F, 79.38F, FALLING_SPRAY_MESH, 0.2F, 1.0F, 0.1F,
              random_around(0.075F, 0.05F), 0.025F, 0.025F, 1.5F, 1.0F,
              SPRAY_FAST_SPIN_SPAN)
    }
    if (scene_clock >= 334 && scene_clock <= 390 && rand() % 12 == 0) {
        SPRAY(4, 8.62F, -26.81F, 85.27F, SPRAY_MESH, 0.0F, 0.75F, 0.25F, 0.0F,
              0.0125F, 0.025F, 0.75F, 1.0F, SPRAY_SPIN_SPAN)
    }
    if (scene_clock >= 360 && scene_clock <= 490 && rand() % 12 == 0) {
        SPRAY(3, 13.17F, -26.79F, 85.71F, SPRAY_MESH, 0.0F, 0.75F, 0.25F, 0.0F,
              0.0125F, 0.025F, 0.75F, 1.0F, SPRAY_SPIN_SPAN)
    }
    if (scene_clock >= LINE_SPRAY_CLOCK && scene_clock <= 590 &&
        rand() % 10 == 0) {
        float share = scene_clock - LINE_SPRAY_CLOCK;
        share *= 1.0F / LINE_SPRAY_CLOCKS;
        share = level_clamp(share);
        Vector no_throw = {0.0F};
        ParticleVectors particle;
        particle_reset((Particle *)&particle);
        particle.model = stage->model;
        particle.trail_count = 0;
        particle.color = OPAQUE_WHITE;
        particle.meshes = 0;
        particle.kind = 0;
        particle.alpha = 1.0F;
        particle.growth.x = SPRAY_GROWTH;
        particle.growth.y = SPRAY_GROWTH;
        particle.growth.z = SPRAY_GROWTH;
        particle.growth.w = 0.0F;
        particle.spin_scale.x = 1.0F;
        particle.spin_scale.y = 1.0F;
        particle.spin_scale.z = 1.0F;
        particle.spin_scale.w = 0.0F;
        particle.alpha_velocity.x = 0.0F;
        particle.alpha_velocity.y = 1.0F;
        particle.alpha_velocity.z = 0.0F;
        particle.alpha_velocity.w = SPRAY_DRAG;
        // @hack spelling: the spray is written out here, with point.x and
        // point.z set after, in place of SPRAY
        Vector point = {0.0F, -26.79F, 0.0F, 0.0F};
        point.x = 14.1F + (11.55F - 14.1F) * share;
        point.z = 79.56F + (79.92F - 79.56F) * share;
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&point.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        particle.angles.x = 0.0F;
        particle.angles.y = 0.0F;
        particle.angles.z = 0.0F;
        particle.angles.w = 0.0F;
        particle.spin.x = 0.0F;
        particle.spin.y = 0.0F;
        particle.spin.z = 0.0F;
        particle.spin.w = 0.0F;
        particle.emitter_variant = EMITTER_FACES_CAMERA;
        particle.mesh = SPRAY_MESH;
        particle.fall = 0.0F;
        particle.faces_camera = 1;
        particle.emitter_fades =
            FADES_PACKED(particle.emitter_fades, SPRAY_FADE_IN, SPRAY_FADE_OUT);
        matrix_push(0);
        {
            Vector axes[4];
            matrix_base_get((Matrix *)axes);
            axes[1].x = up.x;
            axes[1].y = up.y;
            axes[1].z = up.z;
            float dot = vector_dot(&up, &axes[2]);
            if (float_abs(dot) > EIGHTH_TURN_COSINE) {
                vector_cross(&axes[2], &axes[0], &axes[1]);
                vector_cross(&axes[0], &axes[1], &axes[2]);
            } else {
                vector_cross(&axes[0], &axes[1], &axes[2]);
                vector_cross(&axes[2], &axes[0], &axes[1]);
            }
            vector_normalize(&axes[0], &axes[0]);
            vector_normalize(&axes[1], &axes[1]);
            matrix_load((Matrix *)axes);
        }
        for (int i = 0; i < 3; i++) {
            particle.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
            vector_copy3(&particle.position, &point);
            {
                Vector away;
                float tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                     &away.y, &away.w);
                angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),
                                     &away.z, &away.x);
                away.w *= 0.75F;
                away.x *= away.w;
                away.z *= away.w;
                away.y *= 0.25F;
                matrix_current_transform_point_in_place(&away.x);
                vector_add(&particle.position, &particle.position, &away);
            }
            vector_scale(&particle.velocity, &up, 0.0F);
            Vector push;
            float push_tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),
                                 &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.0125F, 0.025F));
            vector_add(&particle.velocity, &particle.velocity, &push);
            float into = vector_dot(&up, &particle.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&particle.velocity, &particle.velocity, &push);
            }
            particle.size.x = particle.size.y = particle.size.z =
                random_around(0.75F, 1.0F);
            particle.spin.z = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
            particle_emit(cave_99_spray_list, (Particle *)&particle,
                          &no_throw.x);
        }
        matrix_pop(1);
    }
    return 0;
}

int cave_99_sprays_end(void)
{
    if (cave_99_spray_list) {
        particle_list_free(cave_99_spray_list);
    }
    cave_99_spray_list = 0;
    return 0;
}

int cave_99_large_list_start(Stage *stage)
{
    cave_99_large_list = particle_list_take(
        stage->model, PARTICLE_DRAW_ANIMATED, emitter_particle_step, 0);
    if (cave_99_large_list) {
        cave_99_large_list->wind = 0.0F;
        cave_99_large_list->meshes_end = PARTICLE_MESHES_REMOVE;
        cave_99_large_list->last_index_limit *= 2;
    }
    return 0;
}

int cave_99_large_list_end(void)
{
    if (cave_99_large_list) {
        particle_list_free(cave_99_large_list);
    }
    cave_99_large_list = 0;
    return 0;
}

#define SPRAYS_4B_SCENE 0x4b

int cave_99_scene_4b_sprays_emit(Stage *stage)
{
    if (scene_current != SPRAYS_4B_SCENE) {
        return 1;
    }
    if (world_paused) {
        return 1;
    }
    if (scene_clock >= 30 && scene_clock <= 450 && rand() % 4 == 0) {
        SPRAY(4, 11.88F, -27.0F, 95.16F, SPRAY_MESH, 0.0F, 5.0F, 0.25F, 0.0F,
              0.0125F, 0.025F, 2.0F, 2.0F, SPRAY_SPIN_SPAN)
    }
    if (scene_clock >= 60 && scene_clock <= 450 && rand() % 4 == 0) {
        SPRAY(4, 11.88F, -27.0F, 95.16F, FALLING_SPRAY_MESH, 0.2F, 4.0F, 0.1F,
              random_around(0.05F, 0.1F), 0.025F, 0.025F, 1.5F, 1.0F,
              SPRAY_FAST_SPIN_SPAN)
    }
    if (scene_clock >= 290 && scene_clock <= 450 && rand() % 4 == 0) {
        SPRAY(4, 12.74F, -27.0F, 88.93F, SPRAY_MESH, 0.0F, 5.0F, 0.25F, 0.0F,
              0.0125F, 0.025F, 2.0F, 2.0F, SPRAY_SPIN_SPAN)
    }
    if (scene_clock >= 290 && scene_clock <= 450 && rand() % 4 == 0) {
        SPRAY(4, 12.74F, -27.0F, 88.93F, FALLING_SPRAY_MESH, 0.2F, 4.0F, 0.1F,
              random_around(0.05F, 0.1F), 0.025F, 0.025F, 1.5F, 1.0F,
              SPRAY_FAST_SPIN_SPAN)
    }
    return 0;
}

int cave_99_last_list_start(Stage *stage)
{
    cave_99_last_list = particle_list_take(stage->model, PARTICLE_DRAW_ANIMATED,
                                           emitter_particle_step, 0);
    if (cave_99_last_list) {
        cave_99_last_list->wind = 0.0F;
        cave_99_last_list->meshes_end = PARTICLE_MESHES_REMOVE;
    }
    return 0;
}

#define GOBU_SPRAY_ROOM 14
#define DOOR_SPRAY_ROOM 20
#define GOBU_SPRAY_LIMIT 2
#define DOOR_SPRAY_MOVE 3
// signal ages for two STG_CAVE_02 sprays. the first travels along a line,
// the second picks random points in a square
#define SIGNAL_LINE_FIRST_STEP 60
#define SIGNAL_LINE_LAST_STEP 240
#define SIGNAL_SQUARE_FIRST_STEP 260
#define SIGNAL_SQUARE_LAST_STEP 340

int cave_99_unit_sprays_emit(Stage *stage)
{
    if (world_paused) {
        return 1;
    }
    int gobus = 0;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_GOBU) {
            gobus++;
        }
    }
    // one particle, from a random point on one of two lines from start
    if (room_is_ready(GOBU_SPRAY_ROOM) && gobus < GOBU_SPRAY_LIMIT &&
        rand() % 4 == 0) {
        Vector no_throw = {0.0F};
        Particle particle;
        particle_reset(&particle);
        particle.model = stage->model;
        particle.trail_count = 0;
        particle.color = OPAQUE_WHITE;
        particle.meshes = 0;
        particle.kind = 0;
        particle.alpha = 1.0F;
        particle.vars[EMITTER_VARS_GROWTH].x = SPRAY_GROWTH;
        particle.vars[EMITTER_VARS_GROWTH].y = SPRAY_GROWTH;
        particle.vars[EMITTER_VARS_GROWTH].z = SPRAY_GROWTH;
        particle.vars[EMITTER_VARS_GROWTH].w = 0.0F;
        particle.vars[EMITTER_VARS_SPIN_SCALE].x = 1.0F;
        particle.vars[EMITTER_VARS_SPIN_SCALE].y = 1.0F;
        particle.vars[EMITTER_VARS_SPIN_SCALE].z = 1.0F;
        particle.vars[EMITTER_VARS_SPIN_SCALE].w = 0.0F;
        particle.vars[EMITTER_VARS_ALPHA_VELOCITY].x = 0.0F;
        particle.vars[EMITTER_VARS_ALPHA_VELOCITY].y = 1.0F;
        particle.vars[EMITTER_VARS_ALPHA_VELOCITY].z = 0.0F;
        particle.vars[EMITTER_VARS_ALPHA_VELOCITY].w = SPRAY_DRAG;
        Vector start;
        vector_set(&start, 1.22F, -29.41F, 59.2F, 0.0F);
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        if (rand() & 1) {
            Vector along = {3.05F - 1.22F, -29.41F - -29.41F, 60.66F - 59.2F};
            vector_scale(&along, &along, random_fraction());
            vector_add(&start, &start, &along);
        } else {
            Vector along = {-1.12F - 1.22F, -29.41F - -29.41F, 58.75F - 59.2F};
            vector_scale(&along, &along, random_fraction());
            vector_add(&start, &start, &along);
        }
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&start.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        particle.angles.x = 0.0F;
        particle.angles.y = 0.0F;
        particle.angles.z = 0.0F;
        particle.angles.w = 0.0F;
        particle.spin.x = 0.0F;
        particle.spin.y = 0.0F;
        particle.spin.z = 0.0F;
        particle.spin.w = 0.0F;
        particle.emitter_variant = EMITTER_FACES_CAMERA;
        particle.mesh = SPRAY_MESH;
        particle.fall = 0.0F;
        particle.faces_camera = 1;
        particle.emitter_fades =
            FADES_PACKED(particle.emitter_fades, SPRAY_FADE_IN, SPRAY_FADE_OUT);
        // @hack redundant: the ellipsoid transform is unused for this straight
        // spray
        matrix_push(0);
        {
            Vector axes[4];
            matrix_base_get((Matrix *)axes);
            axes[1].x = up.x;
            axes[1].y = up.y;
            axes[1].z = up.z;
            float dot = vector_dot(&up, &axes[2]);
            if (float_abs(dot) > EIGHTH_TURN_COSINE) {
                vector_cross(&axes[2], &axes[0], &axes[1]);
                vector_cross(&axes[0], &axes[1], &axes[2]);
            } else {
                vector_cross(&axes[0], &axes[1], &axes[2]);
                vector_cross(&axes[2], &axes[0], &axes[1]);
            }
            vector_normalize(&axes[0], &axes[0]);
            vector_normalize(&axes[1], &axes[1]);
            matrix_load((Matrix *)axes);
        }
        for (int n = 0; n < 1; n++) {
            particle.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
            vector_copy3(&particle.position, &start);
            // @hack redundant: velocity stored as particle_reset leaves it
            vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
            Vector push;
            float push_tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),
                                 &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.0125F, 0.025F));
            vector_add(&particle.velocity, &particle.velocity, &push);
            float into = vector_dot(&up, &particle.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&particle.velocity, &particle.velocity, &push);
            }
            particle.size.x = particle.size.y = particle.size.z =
                random_around(2.0F, 2.0F);
            particle.spin.z = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
            particle_emit(cave_99_spray_list, &particle, &no_throw.x);
        }
        matrix_pop(1);
    }
    if (room_is_ready(DOOR_SPRAY_ROOM)) {
        bool found = false;
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_OBJECT &&
                units[i].kind == SOBJ_CV_DOOR7 &&
                units[i].move == DOOR_SPRAY_MOVE) {
                found = true;
                break;
            }
        }
        if (found && rand() % 6 == 0) {
            SPRAY(2, -28.76F, -31.4F, 55.05F, SPRAY_MESH, 0.0F, 1.0F, 0.25F,
                  0.0F, 0.0125F, 0.025F, 2.0F, 2.0F, SPRAY_SPIN_SPAN)
        }
    }
    StageSignal *signal = stage_signal_find(STG_CAVE_02, CAVE_02_REVEAL_KEY);
    if (signal) {
        // @hack type: each use casts signal->steps to unsigned although its
        // declared type is int
        if ((unsigned int)signal->steps >= SIGNAL_LINE_FIRST_STEP &&
            (unsigned int)signal->steps <= SIGNAL_LINE_LAST_STEP) {
            if ((unsigned int)signal->steps % 8 == 0) {
                Vector no_throw = {0.0F};
                Particle particle;
                particle_reset(&particle);
                float steps = (unsigned int)signal->steps;
                float share =
                    (steps - SIGNAL_LINE_FIRST_STEP) *
                    (1.0F / (SIGNAL_LINE_LAST_STEP - SIGNAL_LINE_FIRST_STEP));
                particle.model = stage->model;
                particle.trail_count = 0;
                particle.color = OPAQUE_WHITE;
                particle.meshes = 0;
                particle.kind = 0;
                particle.alpha = 1.0F;
                particle.vars[EMITTER_VARS_GROWTH].x = SPRAY_GROWTH;
                particle.vars[EMITTER_VARS_GROWTH].y = SPRAY_GROWTH;
                particle.vars[EMITTER_VARS_GROWTH].z = SPRAY_GROWTH;
                particle.vars[EMITTER_VARS_GROWTH].w = 0.0F;
                particle.vars[EMITTER_VARS_SPIN_SCALE].x = 1.0F;
                particle.vars[EMITTER_VARS_SPIN_SCALE].y = 1.0F;
                particle.vars[EMITTER_VARS_SPIN_SCALE].z = 1.0F;
                particle.vars[EMITTER_VARS_SPIN_SCALE].w = 0.0F;
                particle.vars[EMITTER_VARS_ALPHA_VELOCITY].x = 0.0F;
                particle.vars[EMITTER_VARS_ALPHA_VELOCITY].y = 1.0F;
                particle.vars[EMITTER_VARS_ALPHA_VELOCITY].z = 0.0F;
                particle.vars[EMITTER_VARS_ALPHA_VELOCITY].w = SPRAY_DRAG;
                Vector start = {-13.24F, -22.71F, 19.73F, 0.0F};
                {
                    Vector along = {-13.26F, -22.67F, 15.23F, 0.0F};
                    vector_subtract(&along, &along, &start);
                    vector_scale(&along, &along, share);
                    vector_add(&start, &start, &along);
                }
                Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
                matrix_push(&map_frames[stage->map_frame].to_world);
                matrix_current_transform_point_in_place(&start.x);
                matrix_current_transform_direction_in_place(&up.x);
                matrix_pop(1);
                particle.angles.x = 0.0F;
                particle.angles.y = 0.0F;
                particle.angles.z = 0.0F;
                particle.angles.w = 0.0F;
                particle.spin.x = 0.0F;
                particle.spin.y = 0.0F;
                particle.spin.z = 0.0F;
                particle.spin.w = 0.0F;
                particle.emitter_variant = EMITTER_FACES_CAMERA;
                particle.mesh = SPRAY_MESH;
                particle.fall = 0.0F;
                particle.faces_camera = 1;
                particle.emitter_fades = FADES_PACKED(
                    particle.emitter_fades, SPRAY_FADE_IN, SPRAY_FADE_OUT);
                particle.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
                vector_copy3(&particle.position, &start);
                vector_scale(&particle.velocity, &up,
                             random_fraction() * 0.01F);
                particle.size.x = particle.size.y = particle.size.z =
                    random_around(0.75F, 0.5F);
                particle.spin.z = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
                particle_emit(cave_99_spray_list, &particle, &no_throw.x);
            }
        } else if ((unsigned int)signal->steps >= SIGNAL_SQUARE_FIRST_STEP &&
                   (unsigned int)signal->steps <= SIGNAL_SQUARE_LAST_STEP) {
            if ((unsigned int)signal->steps % 4 == 0) {
                Vector no_throw = {0.0F};
                Particle particle;
                particle_reset(&particle);
                particle.model = stage->model;
                particle.trail_count = 0;
                particle.color = OPAQUE_WHITE;
                particle.meshes = 0;
                particle.kind = 0;
                particle.alpha = 1.0F;
                particle.vars[EMITTER_VARS_GROWTH].x = SPRAY_GROWTH;
                particle.vars[EMITTER_VARS_GROWTH].y = SPRAY_GROWTH;
                particle.vars[EMITTER_VARS_GROWTH].z = SPRAY_GROWTH;
                particle.vars[EMITTER_VARS_GROWTH].w = 0.0F;
                particle.vars[EMITTER_VARS_SPIN_SCALE].x = 1.0F;
                particle.vars[EMITTER_VARS_SPIN_SCALE].y = 1.0F;
                particle.vars[EMITTER_VARS_SPIN_SCALE].z = 1.0F;
                particle.vars[EMITTER_VARS_SPIN_SCALE].w = 0.0F;
                particle.vars[EMITTER_VARS_ALPHA_VELOCITY].x = 0.0F;
                particle.vars[EMITTER_VARS_ALPHA_VELOCITY].y = 1.0F;
                particle.vars[EMITTER_VARS_ALPHA_VELOCITY].z = 0.0F;
                particle.vars[EMITTER_VARS_ALPHA_VELOCITY].w = SPRAY_DRAG;
                Vector centre = {-13.24F, -23.2F, 13.44F, 0.0F};
                centre.x += (random_fraction() - 0.5F) * 1.4F;
                centre.z += (random_fraction() - 0.5F) * 1.4F;
                Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
                matrix_push(&map_frames[stage->map_frame].to_world);
                matrix_current_transform_point_in_place(&centre.x);
                matrix_current_transform_direction_in_place(&up.x);
                matrix_pop(1);
                particle.angles.x = 0.0F;
                particle.angles.y = 0.0F;
                particle.angles.z = 0.0F;
                particle.angles.w = 0.0F;
                particle.spin.x = 0.0F;
                particle.spin.y = 0.0F;
                particle.spin.z = 0.0F;
                particle.spin.w = 0.0F;
                particle.emitter_variant = EMITTER_FACES_CAMERA;
                particle.mesh = SPRAY_MESH;
                particle.fall = 0.0F;
                particle.faces_camera = 1;
                particle.emitter_fades = FADES_PACKED(
                    particle.emitter_fades, SPRAY_FADE_IN, SPRAY_FADE_OUT);
                particle.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
                vector_copy3(&particle.position, &centre);
                vector_scale(&particle.velocity, &up,
                             random_fraction() * 0.01F);
                particle.size.x = particle.size.y = particle.size.z =
                    random_around(0.75F, 0.5F);
                particle.spin.z = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
                particle_emit(cave_99_spray_list, &particle, &no_throw.x);
            }
        }
    }
    return 0;
}

int cave_99_last_list_end(void)
{
    if (cave_99_last_list) {
        particle_list_free(cave_99_last_list);
    }
    cave_99_last_list = 0;
    return 0;
}

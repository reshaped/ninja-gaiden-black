// scene particles for STG_MAKAI_21 and _22, and the meshes scene 0x2e moves

#include <math.h>
#include <stdlib.h>
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/receiver.h"
#include "stage/block.h"
#include "stage/set/makai.h"
#include "stage/set/particle_spellings.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/makai_scenes/values.inc"

#define SCENE_MAKAI_22_RING 0x3a
#define SCENE_MAKAI_22_DROPS 0x5d

// a mesh of the stage's model that scene 0x2e moves
struct SceneMesh {
    Vector place; // from the scene's centre
    int mesh;
    // the first draws it lit. the second receives the focus unit's shadow
    ModelNode *nodes[2];
    float scale;
    Vector offset; // how far it has moved from its place
    Vector turn; // about x, y and z, in radians
};

#define SCENE_2E_MESHES 12
#define SCENE_2E_CENTRE_X (-1.16F)
#define SCENE_2E_CENTRE_Y 14.91F
#define SCENE_2E_CENTRE_Z (-23.51F)

SceneMesh makai_22_scene_2e_meshes[SCENE_2E_MESHES] = {
#include "stage/set/makai_scenes/makai_22_scene_2e_meshes.inc"
};

// scene 0x3a's ring and its burst share a centre
float makai_22_ring_burst_radius = MAKAI_22_RING_BURST_RADIUS_INITIAL;

float makai_22_ring_radius = MAKAI_22_RING_RADIUS_INITIAL;

float makai_22_ring_centre_z = MAKAI_22_RING_CENTRE_Z_INITIAL;

float makai_22_ring_centre_x = MAKAI_22_RING_CENTRE_X_INITIAL;

ParticleList *makai_22_scene_2e_dust = 0;

#define SPRAY_RESET(spray, stage)                                              \
    {                                                                          \
        particle_reset((Particle *)&(spray));                                  \
        (spray).model = (stage)->model;                                        \
        (spray).trail_count = 0;                                               \
        (spray).color = OPAQUE_WHITE;                                          \
        (spray).meshes = 0;                                                    \
        (spray).kind = 0;                                                      \
        (spray).alpha = 1.0F;                                                  \
        (spray).growth.x = SPRAY_GROWTH;                                       \
        (spray).growth.y = SPRAY_GROWTH;                                       \
        (spray).growth.z = SPRAY_GROWTH;                                       \
        (spray).growth.w = 0.0F;                                               \
        (spray).spin_scale.x = 1.0F;                                           \
        (spray).spin_scale.y = 1.0F;                                           \
        (spray).spin_scale.z = 1.0F;                                           \
        (spray).spin_scale.w = 0.0F;                                           \
        (spray).alpha_velocity.x = 0.0F;                                       \
        (spray).alpha_velocity.y = 1.0F;                                       \
        (spray).alpha_velocity.z = 0.0F;                                       \
        (spray).alpha_velocity.w = SPRAY_DRAG;                                 \
    }

// align y with up. derive the other axes from world z, switching to world x
// when up lies within 45 degrees of either z direction
//
// @bug arithmetic: z keeps its cross product length, about 0.71 to 1.
// the ellipsoid can shrink along z
#define SPRAY_AXES_LOAD(up)                                                    \
    {                                                                          \
        Vector axes[4];                                                        \
        matrix_base_get((Matrix *)axes);                                       \
        axes[1].x = (up).x;                                                    \
        axes[1].y = (up).y;                                                    \
        axes[1].z = (up).z;                                                    \
        float dot = vector_dot(&(up), &axes[2]);                               \
        if (float_abs(dot) > EIGHTH_TURN_COSINE) {                             \
            vector_cross(&axes[2], &axes[0], &axes[1]);                        \
            vector_cross(&axes[0], &axes[1], &axes[2]);                        \
        } else {                                                               \
            vector_cross(&axes[0], &axes[1], &axes[2]);                        \
            vector_cross(&axes[2], &axes[0], &axes[1]);                        \
        }                                                                      \
        vector_normalize(&axes[0], &axes[0]);                                  \
        vector_normalize(&axes[1], &axes[1]);                                  \
        matrix_load((Matrix *)axes);                                           \
    }

// all but the first spray start on ellipsoids. the places below are in map
// space, and the particles in world space. give each particle a random push and
// flip downward velocities upward
//
// @hack spelling: copy end before subtracting start into along
//
// @hack redundant: particle_reset already set color, alpha, angles and spin
void makai_21_scene_2c_sprays_emit(Stage *stage)
{
    if (scene_current != SCENE_MAKAI_21_SPRAYS || world_paused) {
        return;
    }
    if (scene_clock >= 370 && scene_clock <= 850 && rand() % 6 == 0) {
        Vector no_throw = {0.0F};
        ParticleVectors spray;
        SPRAY_RESET(spray, stage);
        Vector centre = {-6.21F, -19.3F, 20.93F, 0.0F};
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&centre.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        spray.angles.x = 0.0F;
        spray.angles.y = 0.0F;
        spray.angles.z = 0.0F;
        spray.angles.w = 0.0F;
        spray.spin.x = 0.0F;
        spray.spin.y = 0.0F;
        spray.spin.z = 0.0F;
        spray.spin.w = 0.0F;
        spray.emitter_variant = EMITTER_FACES_CAMERA;
        spray.mesh = SPRAY_MESH;
        spray.fall = 0.0F;
        spray.faces_camera = 1;
        // @bug uninitialized: particle_reset leaves bits 16, 17 and 19 unset.
        // preserving those stack values can extend a 20-step fade to 31 steps
        spray.emitter_fades = (spray.emitter_fades & 0xb0000) |
                              (SPRAY_FADE_OUT << 16 | SPRAY_FADE_IN);
        matrix_push(0);
        SPRAY_AXES_LOAD(up);
        for (int n = 0; n < 2; n++) {
            spray.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
            vector_copy3(&spray.position, &centre);
            {
                Vector away;
                float tilt = random_fraction() - 0.5F;
                tilt *= TURN_DEGREES / 2;
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                     &away.y, &away.w);
                int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
                // @bug logic: replacing the tilt cosine with the radius makes
                // the spray start on a cylinder instead of an ellipsoid
                away.w = 2.5F;
                angle_sin_cos_single(turn, &away.z, &away.x);
                away.x *= away.w;
                away.z *= away.w;
                away.y *= 0.25F;
                matrix_current_transform_point_in_place(&away.x);
                vector_add(&spray.position, &spray.position, &away);
            }
            vector_scale(&spray.velocity, &up, 0.0F);
            Vector push;
            float push_tilt = random_fraction() - 0.5F;
            push_tilt *= TURN_DEGREES / 2;
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            angle_sin_cos_single(turn, &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.0125F, 0.025F));
            vector_add(&spray.velocity, &spray.velocity, &push);
            float into = vector_dot(&up, &spray.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&spray.velocity, &spray.velocity, &push);
            }
            spray.size.x = spray.size.y = spray.size.z =
                random_around(0.75F, 1.0F);
            float spin = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
            spray.spin.z = spin;
            particle_emit(makai_21_scene_2c_sprays, (Particle *)&spray,
                          &no_throw.x);
        }
        matrix_pop(1);
    }
    if (scene_clock >= 370 && scene_clock <= 440 && rand() % 4 == 0) {
        Vector no_throw = {0.0F};
        ParticleVectors spray;
        SPRAY_RESET(spray, stage);
        Vector centre = {-3.54F, -19.3F, 28.78F, 0.0F};
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&centre.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        spray.angles.x = 0.0F;
        spray.angles.y = 0.0F;
        spray.angles.z = 0.0F;
        spray.angles.w = 0.0F;
        spray.spin.x = 0.0F;
        spray.spin.y = 0.0F;
        spray.spin.z = 0.0F;
        spray.spin.w = 0.0F;
        spray.emitter_variant = EMITTER_FACES_CAMERA;
        spray.mesh = SPRAY_MESH;
        spray.fall = 0.0F;
        spray.faces_camera = 1;
        spray.emitter_fades = (spray.emitter_fades & 0xb0000) |
                              (SPRAY_FADE_OUT << 16 | SPRAY_FADE_IN);
        matrix_push(0);
        SPRAY_AXES_LOAD(up);
        for (int n = 0; n < 2; n++) {
            spray.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
            vector_copy3(&spray.position, &centre);
            {
                Vector away;
                float tilt = random_fraction() - 0.5F;
                tilt *= TURN_DEGREES / 2;
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                     &away.y, &away.w);
                int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
                away.w *= 4.0F;
                angle_sin_cos_single(turn, &away.z, &away.x);
                away.x *= away.w;
                away.z *= away.w;
                away.y *= 0.25F;
                matrix_current_transform_point_in_place(&away.x);
                vector_add(&spray.position, &spray.position, &away);
            }
            vector_scale(&spray.velocity, &up, 0.0F);
            Vector push;
            float push_tilt = random_fraction() - 0.5F;
            push_tilt *= TURN_DEGREES / 2;
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            angle_sin_cos_single(turn, &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.0125F, 0.025F));
            vector_add(&spray.velocity, &spray.velocity, &push);
            float into = vector_dot(&up, &spray.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&spray.velocity, &spray.velocity, &push);
            }
            spray.size.x = spray.size.y = spray.size.z =
                random_around(0.75F, 1.0F);
            float spin = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
            spray.spin.z = spin;
            particle_emit(makai_21_scene_2c_sprays, (Particle *)&spray,
                          &no_throw.x);
        }
        matrix_pop(1);
    }
    // for each particle in the next two sprays, center the starting ellipsoid
    // on a random point along the segment
    if (scene_clock >= 560 && scene_clock <= 800 && rand() % 4 == 0) {
        Vector no_throw = {0.0F};
        ParticleVectors spray;
        SPRAY_RESET(spray, stage);
        Vector start = {-6.51F, -19.3F, 30.17F, 0.0F};
        Vector end = {-0.34F, -19.3F, 35.08F, 0.0F};
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&start.x);
        matrix_current_transform_point_in_place(&end.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        spray.angles.x = 0.0F;
        spray.angles.y = 0.0F;
        spray.angles.z = 0.0F;
        spray.angles.w = 0.0F;
        spray.spin.x = 0.0F;
        spray.spin.y = 0.0F;
        spray.spin.z = 0.0F;
        spray.spin.w = 0.0F;
        spray.emitter_variant = EMITTER_FACES_CAMERA;
        spray.mesh = SPRAY_MESH;
        spray.fall = 0.0F;
        spray.faces_camera = 1;
        spray.emitter_fades = (spray.emitter_fades & 0xb0000) |
                              (SPRAY_FADE_OUT << 16 | SPRAY_FADE_IN);
        matrix_push(0);
        SPRAY_AXES_LOAD(up);
        for (int n = 0; n < 2; n++) {
            spray.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
            vector_copy3(&spray.position, &start);
            {
                Vector away;
                float tilt = random_fraction() - 0.5F;
                tilt *= TURN_DEGREES / 2;
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                     &away.y, &away.w);
                int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
                away.w *= 1.5F;
                angle_sin_cos_single(turn, &away.z, &away.x);
                away.x *= away.w;
                away.z *= away.w;
                away.y *= 0.25F;
                matrix_current_transform_point_in_place(&away.x);
                vector_add(&spray.position, &spray.position, &away);
                Vector along;
                vector_copy3(&along, &end);
                vector_subtract(&along, &along, &start);
                vector_scale(&along, &along, random_fraction());
                vector_add(&spray.position, &spray.position, &along);
            }
            vector_scale(&spray.velocity, &up, 0.0F);
            Vector push;
            float push_tilt = random_fraction() - 0.5F;
            push_tilt *= TURN_DEGREES / 2;
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            angle_sin_cos_single(turn, &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.0125F, 0.025F));
            vector_add(&spray.velocity, &spray.velocity, &push);
            float into = vector_dot(&up, &spray.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&spray.velocity, &spray.velocity, &push);
            }
            spray.size.x = spray.size.y = spray.size.z =
                random_around(0.75F, 1.0F);
            float spin = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
            spray.spin.z = spin;
            particle_emit(makai_21_scene_2c_sprays, (Particle *)&spray,
                          &no_throw.x);
        }
        matrix_pop(1);
    }
    if (scene_clock >= 500 && scene_clock <= 740 && rand() % 4 == 0) {
        Vector no_throw = {0.0F};
        ParticleVectors spray;
        SPRAY_RESET(spray, stage);
        Vector start = {-9.72F, -19.3F, 31.72F, 0.0F};
        Vector end = {-15.94F, -19.3F, 30.16F, 0.0F};
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&start.x);
        matrix_current_transform_point_in_place(&end.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        spray.angles.x = 0.0F;
        spray.angles.y = 0.0F;
        spray.angles.z = 0.0F;
        spray.angles.w = 0.0F;
        spray.spin.x = 0.0F;
        spray.spin.y = 0.0F;
        spray.spin.z = 0.0F;
        spray.spin.w = 0.0F;
        spray.emitter_variant = EMITTER_FACES_CAMERA;
        spray.mesh = SPRAY_MESH;
        spray.fall = 0.0F;
        spray.faces_camera = 1;
        spray.emitter_fades = (spray.emitter_fades & 0xb0000) |
                              (SPRAY_FADE_OUT << 16 | SPRAY_FADE_IN);
        matrix_push(0);
        SPRAY_AXES_LOAD(up);
        for (int n = 0; n < 2; n++) {
            spray.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
            vector_copy3(&spray.position, &start);
            {
                Vector away;
                float tilt = random_fraction() - 0.5F;
                tilt *= TURN_DEGREES / 2;
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                     &away.y, &away.w);
                int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
                away.w *= 1.5F;
                angle_sin_cos_single(turn, &away.z, &away.x);
                away.x *= away.w;
                away.z *= away.w;
                away.y *= 0.25F;
                matrix_current_transform_point_in_place(&away.x);
                vector_add(&spray.position, &spray.position, &away);
                Vector along;
                vector_copy3(&along, &end);
                vector_subtract(&along, &along, &start);
                vector_scale(&along, &along, random_fraction());
                vector_add(&spray.position, &spray.position, &along);
            }
            vector_scale(&spray.velocity, &up, 0.0F);
            Vector push;
            float push_tilt = random_fraction() - 0.5F;
            push_tilt *= TURN_DEGREES / 2;
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            angle_sin_cos_single(turn, &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.0125F, 0.025F));
            vector_add(&spray.velocity, &spray.velocity, &push);
            float into = vector_dot(&up, &spray.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&spray.velocity, &spray.velocity, &push);
            }
            spray.size.x = spray.size.y = spray.size.z =
                random_around(0.75F, 1.0F);
            float spin = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
            spray.spin.z = spin;
            particle_emit(makai_21_scene_2c_sprays, (Particle *)&spray,
                          &no_throw.x);
        }
        matrix_pop(1);
    }
    if (scene_clock >= 1230 && scene_clock <= 1430 && rand() % 4 == 0) {
        Vector no_throw = {0.0F};
        ParticleVectors spray;
        SPRAY_RESET(spray, stage);
        Vector centre = {-8.07F, -19.3F, 27.88F, 0.0F};
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&centre.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        spray.angles.x = 0.0F;
        spray.angles.y = 0.0F;
        spray.angles.z = 0.0F;
        spray.angles.w = 0.0F;
        spray.spin.x = 0.0F;
        spray.spin.y = 0.0F;
        spray.spin.z = 0.0F;
        spray.spin.w = 0.0F;
        spray.emitter_variant = EMITTER_FACES_CAMERA;
        spray.mesh = SPRAY_MESH;
        spray.fall = 0.0F;
        spray.faces_camera = 1;
        spray.emitter_fades = (spray.emitter_fades & 0xb0000) |
                              (SPRAY_FADE_OUT << 16 | SPRAY_FADE_IN);
        matrix_push(0);
        SPRAY_AXES_LOAD(up);
        for (int n = 0; n < 2; n++) {
            spray.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
            vector_copy3(&spray.position, &centre);
            {
                Vector away;
                float tilt = random_fraction() - 0.5F;
                tilt *= TURN_DEGREES / 2;
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                     &away.y, &away.w);
                int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
                away.w *= 5.0F;
                angle_sin_cos_single(turn, &away.z, &away.x);
                away.x *= away.w;
                away.z *= away.w;
                away.y *= 0.25F;
                matrix_current_transform_point_in_place(&away.x);
                vector_add(&spray.position, &spray.position, &away);
            }
            vector_scale(&spray.velocity, &up, 0.0F);
            Vector push;
            float push_tilt = random_fraction() - 0.5F;
            push_tilt *= TURN_DEGREES / 2;
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            angle_sin_cos_single(turn, &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.0125F, 0.025F));
            vector_add(&spray.velocity, &spray.velocity, &push);
            float into = vector_dot(&up, &spray.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&spray.velocity, &spray.velocity, &push);
            }
            spray.size.x = spray.size.y = spray.size.z =
                random_around(1.5F, 1.0F);
            float spin = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
            spray.spin.z = spin;
            particle_emit(makai_21_scene_2c_sprays, (Particle *)&spray,
                          &no_throw.x);
        }
        matrix_pop(1);
    }
    // this centre's second spray falls after its initial upward push
    if (scene_clock >= 1230 && scene_clock <= 1430 && rand() % 4 == 0) {
        Vector no_throw = {0.0F};
        ParticleVectors spray;
        SPRAY_RESET(spray, stage);
        Vector centre = {-8.07F, -19.3F, 27.88F, 0.0F};
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_push(&map_frames[stage->map_frame].to_world);
        matrix_current_transform_point_in_place(&centre.x);
        matrix_current_transform_direction_in_place(&up.x);
        matrix_pop(1);
        spray.angles.x = 0.0F;
        spray.angles.y = 0.0F;
        spray.angles.z = 0.0F;
        spray.angles.w = 0.0F;
        spray.spin.x = 0.0F;
        spray.spin.y = 0.0F;
        spray.spin.z = 0.0F;
        spray.spin.w = 0.0F;
        spray.emitter_variant = EMITTER_FACES_CAMERA;
        spray.mesh = FALLING_SPRAY_MESH;
        spray.fall = 0.2F;
        spray.faces_camera = 1;
        spray.emitter_fades = (spray.emitter_fades & 0xb0000) |
                              (SPRAY_FADE_OUT << 16 | SPRAY_FADE_IN);
        matrix_push(0);
        SPRAY_AXES_LOAD(up);
        for (int n = 0; n < 4; n++) {
            spray.life = rand() % SPRAY_LIFE_SPAN + SPRAY_LIFE_LEAST;
            vector_copy3(&spray.position, &centre);
            {
                Vector away;
                float tilt = random_fraction() - 0.5F;
                tilt *= TURN_DEGREES / 2;
                angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                     &away.y, &away.w);
                int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
                away.w *= 4.0F;
                angle_sin_cos_single(turn, &away.z, &away.x);
                away.x *= away.w;
                away.z *= away.w;
                away.y *= 0.1F;
                matrix_current_transform_point_in_place(&away.x);
                vector_add(&spray.position, &spray.position, &away);
            }
            vector_scale(&spray.velocity, &up, random_around(0.05F, 0.1F));
            Vector push;
            float push_tilt = random_fraction() - 0.5F;
            push_tilt *= TURN_DEGREES / 2;
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                                 &push.y, &push.w);
            int turn = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            angle_sin_cos_single(turn, &push.z, &push.x);
            push.x *= push.w;
            push.z *= push.w;
            vector_scale(&push, &push, random_around(0.025F, 0.025F));
            vector_add(&spray.velocity, &spray.velocity, &push);
            float into = vector_dot(&up, &spray.velocity);
            if (into < 0.0F) {
                vector_scale(&push, &up, into * -2.0F);
                vector_add(&spray.velocity, &spray.velocity, &push);
            }
            spray.size.x = spray.size.y = spray.size.z =
                random_around(1.5F, 1.0F);
            float spin = (random_fraction() - 0.5F) * SPRAY_FAST_SPIN_SPAN;
            spray.spin.z = spin;
            particle_emit(makai_21_scene_2c_sprays, (Particle *)&spray,
                          &no_throw.x);
        }
        matrix_pop(1);
    }
}

#undef SPRAY_RESET
#undef SPRAY_AXES_LOAD

// @hack redundant: color, alpha, angles and spin stored as in particle_reset
void makai_22_scene_2d_sprays_emit(Stage *stage)
{
    if (scene_current != SCENE_MAKAI_22_SPRAYS || world_paused) {
        return;
    }
    if (scene_clock < 180 || scene_clock > 490) {
        return;
    }
    Vector no_throw = {0.0F};
    Particle spray;
    particle_reset(&spray);
    spray.model = stage->model;
    spray.trail_count = 0;
    spray.color = OPAQUE_WHITE;
    spray.meshes = 0;
    spray.kind = 0;
    spray.alpha = 1.0F;
    spray.vars[EMITTER_VARS_GROWTH].x = SPRAY_GROWTH;
    spray.vars[EMITTER_VARS_GROWTH].y = SPRAY_GROWTH;
    spray.vars[EMITTER_VARS_GROWTH].z = SPRAY_GROWTH;
    spray.vars[EMITTER_VARS_GROWTH].w = 0.0F;
    spray.vars[EMITTER_VARS_SPIN_SCALE].x = 1.0F;
    spray.vars[EMITTER_VARS_SPIN_SCALE].y = 1.0F;
    spray.vars[EMITTER_VARS_SPIN_SCALE].z = 1.0F;
    spray.vars[EMITTER_VARS_SPIN_SCALE].w = 0.0F;
    spray.vars[EMITTER_VARS_ALPHA_VELOCITY].x = 0.0F;
    spray.vars[EMITTER_VARS_ALPHA_VELOCITY].y = 1.0F;
    spray.vars[EMITTER_VARS_ALPHA_VELOCITY].z = 0.0F;
    spray.vars[EMITTER_VARS_ALPHA_VELOCITY].w = SPRAY_DRAG;
    Vector centre = {-6.35F, -19.3F, 21.0F, 0.0F};
    Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
    matrix_push(&map_frames[stage->map_frame].to_world);
    matrix_current_transform_point_in_place(&centre.x);
    matrix_current_transform_direction_in_place(&up.x);
    matrix_pop(1);
    spray.emitter_variant = EMITTER_FACES_CAMERA;
    spray.angles.x = 0.0F;
    spray.angles.y = 0.0F;
    spray.angles.z = 0.0F;
    spray.angles.w = 0.0F;
    spray.spin.x = 0.0F;
    spray.spin.y = 0.0F;
    spray.spin.z = 0.0F;
    spray.spin.w = 0.0F;
    spray.mesh = SPRAY_MESH;
    spray.fall = 0.0F;
    spray.faces_camera = 1;
    spray.emitter_fades =
        FADES_PACKED(spray.emitter_fades, SPRAY_FADE_IN, SPRAY_FADE_OUT);
    matrix_stack_push();
    {
        __declspec(align(16)) Matrix axes;
        matrix_base_get(&axes);
        axes.m[4] = up.x;
        axes.m[5] = up.y;
        axes.m[6] = up.z;
        float dot = vector_dot(&up, (Vector *)&axes.m[MATRIX_ROW_Z]);
        if (float_abs(dot) > EIGHTH_TURN_COSINE) {
            vector_cross((Vector *)&axes.m[MATRIX_ROW_Z],
                         (Vector *)&axes.m[MATRIX_ROW_X],
                         (Vector *)&axes.m[MATRIX_ROW_Y]);
            vector_cross((Vector *)&axes.m[MATRIX_ROW_X],
                         (Vector *)&axes.m[MATRIX_ROW_Y],
                         (Vector *)&axes.m[MATRIX_ROW_Z]);
        } else {
            vector_cross((Vector *)&axes.m[MATRIX_ROW_X],
                         (Vector *)&axes.m[MATRIX_ROW_Y],
                         (Vector *)&axes.m[MATRIX_ROW_Z]);
            vector_cross((Vector *)&axes.m[MATRIX_ROW_Z],
                         (Vector *)&axes.m[MATRIX_ROW_X],
                         (Vector *)&axes.m[MATRIX_ROW_Y]);
        }
        // @bug arithmetic: z isn't normalized, as in SPRAY_AXES_LOAD
        vector_normalize((Vector *)&axes.m[MATRIX_ROW_X],
                         (Vector *)&axes.m[MATRIX_ROW_X]);
        vector_normalize((Vector *)&axes.m[MATRIX_ROW_Y],
                         (Vector *)&axes.m[MATRIX_ROW_Y]);
        matrix_load(&axes);
    }
    for (int i = 0; i < 4; i++) {
        spray.life = rand() % 30 + 30;
        vector_copy3(&spray.position, &centre);
        {
            Vector away;
            float tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
            angle_sin_cos_single(angle_from_degrees_by_reciprocal(tilt),
                                 &away.y, &away.w);
            angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)),
                                 &away.z, &away.x);
            away.w *= 8.0F;
            away.x *= away.w;
            away.z *= away.w;
            away.y *= 0.25F;
            matrix_current_transform_point_in_place(&away.x);
            vector_add(&spray.position, &spray.position, &away);
        }
        vector_scale(&spray.velocity, &up, 0.0F);
        Vector push;
        float push_tilt = (random_fraction() - 0.5F) * (TURN_DEGREES / 2);
        angle_sin_cos_single(angle_from_degrees_by_reciprocal(push_tilt),
                             &push.y, &push.w);
        angle_sin_cos_single(rand() * (ANGLE_TURN / (RAND_MAX + 1)), &push.z,
                             &push.x);
        push.x *= push.w;
        push.z *= push.w;
        vector_scale(&push, &push, random_around(0.0125F, 0.025F));
        vector_add(&spray.velocity, &spray.velocity, &push);
        float into = vector_dot(&up, &spray.velocity);
        if (into < 0.0F) {
            vector_scale(&push, &up, into * -2.0F);
            vector_add(&spray.velocity, &spray.velocity, &push);
        }
        spray.size.x = spray.size.y = spray.size.z = random_around(1.75F, 1.0F);
        spray.spin.z = (random_fraction() - 0.5F) * SPRAY_SPIN_SPAN;
        particle_emit(makai_22_scene_2d_sprays, &spray, &no_throw.x);
    }
    matrix_pop(1);
}

// fade in over the first tenth of the life and out over the last fifth, and
// never rise
void makai_22_scene_5d_drop_step(ParticleList *list, Particle *particle)
{
    int life = particle->life;
    float alpha;
    if (life / 10 > particle->signed_age) {
        alpha = particle->age * (1.0F / life) * 10.0F;
    } else if (life * 4 / 5 < particle->signed_age) {
        alpha = (1.0F - particle->age * (1.0F / life)) * 5.0F;
    } else {
        alpha = 1.0F;
    }
    if (alpha > 1.0F) {
        alpha = 1.0F;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
    particle->velocity.y =
        particle->velocity.y > 0.0F ? 0.0F : particle->velocity.y;
    particle->velocity.y = -DROP_SPEED_MOST > particle->velocity.y
                               ? -DROP_SPEED_MOST
                               : particle->velocity.y;
}

#define DROP_PERIOD 8
#define LARGE_DROPS_CLOCK 120
#define LARGE_DROPS 4
#define LARGE_DROP_SIZE (4 * DROP_SIZE)
#define LARGE_DROP_SPIN (DROP_SPIN / 4)

// @hack redundant: color, alpha, faces_camera, position.w, velocity.x and
// velocity.z stored as particle_reset leaves them, and a large drop's
// velocity.y too
void makai_22_scene_5d_drops_emit(Stage *stage)
{
    if (world_paused || !makai_22_scene_5d_drops ||
        scene_current != SCENE_MAKAI_22_DROPS) {
        return;
    }
    if (0 == scene_clock % DROP_PERIOD) {
        Vector no_throw = {0.0F};
        Particle drop;
        particle_reset(&drop);
        drop.fall = DROP_FALL;
        drop.life = 240;
        drop.trail_count = 0;
        drop.color = OPAQUE_WHITE;
        drop.model = stage->model;
        drop.meshes = 0;
        drop.kind = DROP_KIND;
        drop.faces_camera = 0;
        drop.alpha = 1.0F;
        drop.mesh = rand() % DROP_MESHES + DROP_FIRST_MESH;
        float x = RANDOM_FRACTION();
        float z = RANDOM_FRACTION();
        drop.position.x = (x - 0.5F) * 20.0F + 23.2F;
        drop.position.y = 60.0F;
        drop.position.z = (z - 0.5F) * 20.0F - 18.3F;
        drop.position.w = 0.0F;
        drop.velocity.z = 0.0F;
        drop.velocity.x = 0.0F;
        drop.velocity.y = -DROP_SPEED_MOST;
        drop.size.x = drop.size.y = drop.size.z =
            (RANDOM_FRACTION() + 1.0F) * DROP_SIZE;
        drop.angles.y = RANDOM_FRACTION() * TURN_RADIANS;
        drop.spin.x = (RANDOM_FRACTION() - 0.5F) * DROP_SPIN;
        drop.spin.y = (RANDOM_FRACTION() - 0.5F) * DROP_SPIN;
        drop.spin.z = (RANDOM_FRACTION() - 0.5F) * DROP_SPIN;
        drop.holds_nodes = 1;
        drop.nodes[0] =
            node_add(drop.model->file, &drop.model->nodes, drop.mesh);
        drop.node_count = 1;
        drop.sizes_nodes = 1;
        matrix_base_get(&drop.node_matrices[0]);
        // @hack redundant: particle_emit clears drop.nodes[0] on failure
        if (!particle_emit(makai_22_scene_5d_drops, &drop, &no_throw.x) &&
            drop.nodes[0]) {
            model_node_remove(stage->model, drop.nodes[0]);
        }
    }
    if (scene_clock == LARGE_DROPS_CLOCK) {
        Vector no_throw = {0.0F};
        Particle drop;
        particle_reset(&drop);
        drop.fall = DROP_FALL;
        drop.color = OPAQUE_WHITE;
        drop.life = 240;
        drop.trail_count = 0;
        drop.model = stage->model;
        drop.meshes = 0;
        drop.kind = DROP_KIND;
        drop.faces_camera = 0;
        drop.alpha = 1.0F;
        for (int i = 0; i < LARGE_DROPS; i++) {
            drop.mesh = rand() % DROP_MESHES + DROP_FIRST_MESH;
            float y = RANDOM_FRACTION();
            float x = RANDOM_FRACTION();
            float z = (RANDOM_FRACTION() - 0.5F) * 30.0F - 7.32F;
            drop.position.x = (x - 0.5F) * 30.0F + 16.46F;
            drop.position.y = y * 5.0F + 57.5F;
            drop.position.z = z;
            drop.position.w = 0.0F;
            drop.velocity.z = 0.0F;
            drop.velocity.x = 0.0F;
            drop.velocity.y = 0.0F;
            drop.size.x = drop.size.y = drop.size.z =
                (RANDOM_FRACTION() + 1.0F) * LARGE_DROP_SIZE;
            drop.angles.y = RANDOM_FRACTION() * TURN_RADIANS;
            drop.spin.x = (RANDOM_FRACTION() - 0.5F) * LARGE_DROP_SPIN;
            drop.spin.y = (RANDOM_FRACTION() - 0.5F) * LARGE_DROP_SPIN;
            drop.spin.z = (RANDOM_FRACTION() - 0.5F) * LARGE_DROP_SPIN;
            drop.holds_nodes = 1;
            drop.nodes[0] =
                node_add(drop.model->file, &drop.model->nodes, drop.mesh);
            drop.node_count = 1;
            drop.sizes_nodes = 1;
            matrix_base_get(&drop.node_matrices[0]);
            // @hack redundant: particle_emit already cleared drop.nodes[0]
            if (!particle_emit(makai_22_scene_5d_drops, &drop, &no_throw.x) &&
                drop.nodes[0]) {
                model_node_remove(stage->model, drop.nodes[0]);
            }
        }
    }
}

// the mesh of scene 0x3a's ring and burst, and of scene 0x2e's dust
#define DUST_MESH 0x26

#define RING_ALPHA_MOST 0.25F
#define RING_GROWTH 0.05F // a step

// RING_ALPHA_MOST caps the alpha. so the fade in takes the first fortieth of
// the life, and the fade out the last twentieth
void makai_22_scene_3a_particle_step(ParticleList *list, Particle *particle)
{
    int life = particle->life;
    float alpha;
    if (life / 10 > particle->signed_age) {
        alpha = particle->age * (1.0F / life) * 10.0F;
    } else if (life * 4 / 5 < particle->signed_age) {
        alpha = (1.0F - particle->age * (1.0F / life)) * 5.0F;
    } else {
        alpha = 1.0F;
    }
    if (alpha > RING_ALPHA_MOST) {
        alpha = RING_ALPHA_MOST;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
    particle->size.x += RING_GROWTH;
    particle->size.y += RING_GROWTH;
    particle->size.z += RING_GROWTH;
}

// in scene_clock
#define RING_START 580
#define RING_END 700
#define BURST_CLOCK 690
#define BURST_PARTICLES 32

// @hack redundant: color, alpha and position.w stored as particle_reset leaves
// them
void makai_22_scene_3a_ring_emit(Stage *stage)
{
    if (world_paused || !makai_22_scene_3a_ring ||
        scene_current != SCENE_MAKAI_22_RING) {
        return;
    }
    if (scene_clock >= RING_START && scene_clock <= RING_END) {
        Vector no_throw = {0.0F};
        // @bug uninitialized: the ring, burst and scene 0x2e dust templates
        // leave kind unset. particle_emit copies the stack value, but these
        // lists never read the copied field
        Particle particle;
        particle_reset(&particle);
        particle.fall = 0.05F;
        particle.life = 60;
        particle.trail_count = 0;
        particle.color = OPAQUE_WHITE;
        particle.model = stage->model;
        particle.meshes = 0;
        particle.faces_camera = 1;
        particle.alpha = 1.0F;
        particle.mesh = DUST_MESH;
        int angle = rand() * (ANGLE_TURN / (RAND_MAX + 1));
        particle.position.y = random_fraction() * 6.0F + 9.0F;
        particle.position.w = 0.0F;
        particle.position.x = sin(angle_radians(angle)) * makai_22_ring_radius +
                              makai_22_ring_centre_x;
        particle.position.z = cos(angle_radians(angle)) * makai_22_ring_radius +
                              makai_22_ring_centre_z;
        particle.size.x = particle.size.y = particle.size.z =
            (random_fraction() + 1.0F) * 2.0F;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z =
            ((random_fraction() - 0.5F) * 2.0F) * (0.5F * DEGREES_TO_RADIANS);
        particle_emit(makai_22_scene_3a_ring, &particle, &no_throw.x);
    }
    if (scene_clock == BURST_CLOCK) {
        for (int i = 0; i < BURST_PARTICLES; i++) {
            Vector no_throw = {0.0F};
            Particle particle;
            particle_reset(&particle);
            particle.fall = 0.05F;
            particle.life = 90;
            particle.trail_count = 0;
            particle.color = OPAQUE_WHITE;
            particle.model = stage->model;
            particle.meshes = 0;
            particle.faces_camera = 1;
            particle.alpha = 1.0F;
            particle.mesh = DUST_MESH;
            int angle = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            particle.position.y = random_fraction() * 4.0F + 9.0F;
            particle.position.w = 0.0F;
            particle.position.x =
                sin(angle_radians(angle)) * makai_22_ring_burst_radius +
                makai_22_ring_centre_x;
            particle.position.z =
                cos(angle_radians(angle)) * makai_22_ring_burst_radius +
                makai_22_ring_centre_z;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 4.0F + 2.0F;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            // never above 0, so the burst's particles all turn one way
            particle.spin.z = ((random_fraction() - 1.0F) * 2.0F) *
                              (0.5F * DEGREES_TO_RADIANS);
            particle_emit(makai_22_scene_3a_ring, &particle, &no_throw.x);
        }
    }
}

#define DUST_ALPHA_MOST 0.25F
#define DUST_GROWTH 0.0125F // a step

// capped by DUST_ALPHA_MOST, the fade shows only in the last eighth of life
void makai_22_scene_2e_dust_step(ParticleList *list, Particle *particle)
{
    int life = particle->life;
    float alpha;
    if (life / 2 < particle->signed_age) {
        alpha = (1.0F - particle->age * (1.0F / life)) * 2.0F;
    } else {
        alpha = 1.0F;
    }
    if (alpha > DUST_ALPHA_MOST) {
        alpha = DUST_ALPHA_MOST;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
    particle->size.x += DUST_GROWTH;
    particle->size.y += DUST_GROWTH;
    particle->size.z += DUST_GROWTH;
}

void makai_22_scene_2e_start(Stage *stage)
{
    SceneMesh *scene_mesh = makai_22_scene_2e_meshes;
    for (int i = 0; i < SCENE_2E_MESHES; i++, scene_mesh++) {
        // @bug memory: model_node_add returns null when no node is free, and
        // the draw writes through it
        scene_mesh->nodes[0] = model_node_add(stage->model, scene_mesh->mesh);
        scene_mesh->nodes[1] = model_node_add(stage->model, scene_mesh->mesh);
        vector_set(&scene_mesh->offset, 0.0F, 0.0F, 0.0F, 0.0F);
        vector_set(&scene_mesh->turn, 0.0F, 0.0F, 0.0F, 0.0F);
        scene_mesh->scale = 1.0F;
        Mesh *mesh = model_file_mesh(stage->model->file, scene_mesh->mesh);
        MeshPart *part = mesh->parts;
        for (unsigned int j = 0; j < mesh->part_count; part++, j++) {
            part->material->stencil_ref = STENCIL_RECEIVES_SHADOW;
        }
    }
    ParticleList *list = particle_list_take(
        stage->model, PARTICLE_DRAW_ANIMATED, makai_22_scene_2e_dust_step, 0);
    makai_22_scene_2e_dust = list;
    if (list) {
        // @hack redundant: wind stored as particle_list_take leaves it, and
        // meshes_end, which dust doesn't use
        list->wind = 0.0F;
        list->meshes_end = PARTICLE_MESHES_REMOVE;
    }
}

void makai_22_scene_2e_end(Stage *stage)
{
    for (unsigned int i = 0; i < SCENE_2E_MESHES; i++) {
        if (makai_22_scene_2e_meshes[i].nodes[0]) {
            model_node_remove(stage->model,
                              makai_22_scene_2e_meshes[i].nodes[0]);
            makai_22_scene_2e_meshes[i].nodes[0] = 0;
        }
        if (makai_22_scene_2e_meshes[i].nodes[1]) {
            model_node_remove(stage->model,
                              makai_22_scene_2e_meshes[i].nodes[1]);
            makai_22_scene_2e_meshes[i].nodes[1] = 0;
        }
    }
    if (makai_22_scene_2e_dust) {
        particle_list_free(makai_22_scene_2e_dust);
        makai_22_scene_2e_dust = 0;
    }
}

// in scene_clock, meshes 0 and 2 sink as the dust rises. then all twelve shrink
// at once, and fall while they tilt. past FALL_END they jump back up, to 6.75
// below their places, and fall again by the steps since SECOND_FALL_FROM
#define SINK_START 44
#define SINK_STEPS 8
#define FALL_START 180
#define FALL_END 360
#define SECOND_FALL_FROM 301
#define FALLEN_SCALE 0.75F
#define FALL_SQUARE 0.000625F
// the second fall also moves each mesh out from the first CHAR_R_RYU, by this
// share of its distance across x and z
#define MOVE_OUT_SHARE 0.75F
#define DUSTS 16
#define DUST_RADIUS 2.0F

void makai_22_scene_2e_step(Stage *stage)
{
    if (scene_current != SCENE_MAKAI_22_FALL || world_paused) {
        return;
    }
    unsigned int steps = scene_clock;
    if (steps > SINK_START) {
        if (steps <= SINK_START + SINK_STEPS) {
            float share = (float)(steps - SINK_START) * (1.0F / SINK_STEPS);
            makai_22_scene_2e_meshes[0].offset.y = share * -0.5F;
            makai_22_scene_2e_meshes[2].offset.y = share * -0.25F;
        } else if (steps > FALL_START) {
            if (steps <= FALL_END) {
                unsigned int counted = steps - (FALL_START + 1);
                float t = (float)counted;
                // @hack spelling: counted goes through extra float conversions
                // although t already holds the value. the loop computes the
                // same fall for each mesh instead of once beforehand
                float tilt = ((float)counted) * 0.001F;
                float linear = t * 0.05F;
                float square = t * ((float)counted);
                for (unsigned int i = 0; i < SCENE_2E_MESHES; i++) {
                    makai_22_scene_2e_meshes[i].offset.y =
                        0.0F - linear - square * FALL_SQUARE;
                    makai_22_scene_2e_meshes[i].scale = FALLEN_SCALE;
                    switch (i % 4) {
                    case 0:
                        makai_22_scene_2e_meshes[i].turn.x = tilt;
                        break;
                    case 1:
                        makai_22_scene_2e_meshes[i].turn.z = -tilt;
                        break;
                    case 2:
                        makai_22_scene_2e_meshes[i].turn.x = -tilt;
                        break;
                    case 3:
                        makai_22_scene_2e_meshes[i].turn.z = tilt;
                        break;
                    }
                }
            } else {
                unsigned int counted = steps - SECOND_FALL_FROM;
                float t = (float)counted;
                float tilt = ((float)counted) * 0.0075F;
                float fall =
                    -(t * 0.025F) - t * ((float)counted) * FALL_SQUARE - 3.0F;
                for (unsigned int i = 0; i < SCENE_2E_MESHES; i++) {
                    makai_22_scene_2e_meshes[i].offset.y = fall;
                    makai_22_scene_2e_meshes[i].scale = FALLEN_SCALE;
                    switch (i % 4) {
                    case 0:
                        makai_22_scene_2e_meshes[i].turn.x = tilt;
                        break;
                    case 1:
                        makai_22_scene_2e_meshes[i].turn.z = -tilt;
                        break;
                    case 2:
                        makai_22_scene_2e_meshes[i].turn.x = -tilt;
                        break;
                    case 3:
                        makai_22_scene_2e_meshes[i].turn.z = tilt;
                        break;
                    }
                }
                if (steps == FALL_END + 1) {
                    for (int u = 0; u < UNITS; u++) {
                        Unit *unit = &units[u];
                        if (unit->family == UNIT_CHARACTER &&
                            unit->kind == CHAR_R_RYU) {
                            for (unsigned int j = 0; j < SCENE_2E_MESHES; j++) {
                                makai_22_scene_2e_meshes[j].offset.x =
                                    (makai_22_scene_2e_meshes[j].place.x -
                                     units[u].position[0] + SCENE_2E_CENTRE_X) *
                                    MOVE_OUT_SHARE;
                                makai_22_scene_2e_meshes[j].offset.z =
                                    (makai_22_scene_2e_meshes[j].place.z -
                                     units[u].position[2] + SCENE_2E_CENTRE_Z) *
                                    MOVE_OUT_SHARE;
                            }
                            return;
                        }
                    }
                    return;
                }
            }
        }
    }
    if (steps == SINK_START) {
        for (int n = 0; n < DUSTS; n++) {
            Vector no_throw = {0.0F};
            Particle dust;
            particle_reset(&dust);
            dust.life = rand() % 16 + 80;
            dust.fall = 0.02F;
            dust.trail_count = 0;
            // @hack redundant: color and alpha stored, as particle_reset did
            dust.color = OPAQUE_WHITE;
            dust.model = stage->model;
            dust.meshes = 0;
            dust.faces_camera = 1;
            dust.fades_near = 0;
            dust.alpha = 1.0F;
            dust.mesh = DUST_MESH;
            float radius = random_fraction() * DUST_RADIUS;
            int angle = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            dust.position.x = sin(angle_radians(angle));
            dust.position.z = cos(angle_radians(angle));
            dust.position.x *= radius;
            dust.position.z *= radius;
            dust.position.x = dust.position.x - 0.8F;
            dust.position.y = 17.85F;
            dust.position.z = dust.position.z - 23.15F;
            dust.velocity.y = random_fraction() * 0.02F;
            dust.size.x = dust.size.y = dust.size.z =
                random_fraction() * 0.5F + 1.0F;
            dust.angles.z = random_fraction() * TURN_RADIANS;
            dust.spin.z = ((random_fraction() - 0.5F) * 2.0F) *
                          (1.5F * DEGREES_TO_RADIANS);
            particle_emit(makai_22_scene_2e_dust, &dust, &no_throw.x);
        }
    }
}

void makai_22_scene_2e_draw(Stage *stage)
{
    if (scene_current != SCENE_MAKAI_22_FALL) {
        return;
    }
    matrix_stack_push();
    for (unsigned int i = 0; i < SCENE_2E_MESHES; i++) {
        ModelNode *lit = makai_22_scene_2e_meshes[i].nodes[0];
        ModelNode *receiver = makai_22_scene_2e_meshes[i].nodes[1];
        matrix_load_base();
        matrix_translate_xyz(SCENE_2E_CENTRE_X, SCENE_2E_CENTRE_Y,
                             SCENE_2E_CENTRE_Z);
        const Vector *place = &makai_22_scene_2e_meshes[i].place;
        float z = place->z;
        float y = place->y;
        float x = place->x;
        matrix_translate_xyz(x, y, z);
        matrix_translate(&makai_22_scene_2e_meshes[i].offset.x);
        matrix_rotate_x_radians(makai_22_scene_2e_meshes[i].turn.x);
        matrix_rotate_y_radians(makai_22_scene_2e_meshes[i].turn.y);
        matrix_rotate_z_radians(makai_22_scene_2e_meshes[i].turn.z);
        matrix_scale(makai_22_scene_2e_meshes[i].scale,
                     makai_22_scene_2e_meshes[i].scale,
                     makai_22_scene_2e_meshes[i].scale);
        __declspec(align(16)) Matrix placed;
        matrix_copy_inline(&placed, &matrix_current);
        lit->states = 0;
        // @bug memory: a spent matrix_pool leaves both nodes a null matrix,
        // which their light and queues read through
        lit->matrix = matrix_pool_add(&placed);
        lit->alpha = 1.0F;
        if (!world_paused) {
            model_node_light(stage->model, lit);
        }
        node_mesh_queue(stage->model, lit, DRAW_GROUP_FRAME);
        receiver->states = 0;
        receiver->mesh_index = makai_22_scene_2e_meshes[i].mesh;
        receiver->matrix = matrix_pool_add(&placed);
        receiver->alpha = RECEIVER_ALPHA;
        if (shadow_load_level < 0) {
            shadow_receiver_queue(receiver, stage->model, 1,
                                  SHADOW_BUFFER_FOCUS);
        }
    }
    matrix_stack_pop();
}

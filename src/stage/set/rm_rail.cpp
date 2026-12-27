// STG_RM_RAL01's particles in scene 0x11 and moving nodes in scene 0x3b

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/record.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_command.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "stage/set/rail.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/rm_rail/values.inc"

#define HELI_NODES 3

// a node that rm_rail_01_nodes_step places by the CHAR_HELI
struct HeliNode {
    unsigned short mesh;
    char pad_2[2];
    ModelNode *node; // null when no node was free
    char pad_8[8];
    Matrix matrix;
    float alpha; // 0 while the node is not drawn
    char pad_54[0xc];
};

int rm_rail_tank_shadow_want(void *argument);
int rm_rail_tank_shadow_list(void);
int rm_rail_tank_shadow_draw(void);

// make *to a vector of length, raised from level by pitch and turned from z
// toward x by heading. its w keeps the cosine of pitch
static inline void vector_from_angles(Vector *to, int pitch, int heading,
                                      float length)
{
    float radians = ANGLE_RADIANS(pitch);
    to->y = sin(radians);
    to->w = cos(radians);
    to->x = sin(heading * ANGLE_TO_RADIANS);
    to->z = cos(heading * ANGLE_TO_RADIANS);
    float flat = to->w * length;
    to->x = flat * to->x;
    to->z = flat * to->z;
    to->y = to->y * length;
}

// vector_transform_inline with a 16-byte aligned matrix
//
// @hack link: this matrix-first form serves rm_rail_01_drift_step in place of
// vector_transform_inline
//
// @asm operand: from, matrix and to are loaded in turn from the stack into eax
static inline void matrix_transform_vector(const Matrix *matrix, Vector *to,
                                           const Vector *from)
{
#ifdef NGB_ARM64
    vector_transform_inline(to, from, matrix);
#else
    // clang-format off
    __asm {
        mov eax, from
        movups xmm2, [eax]
        mov eax, matrix
        movaps xmm1, xmm2
        shufps xmm2, xmm2, 0
        mulps xmm2, [eax]
        movaps xmm3, xmm1
        shufps xmm1, xmm1, 0x55
        mulps xmm1, [eax + 0x10]
        movaps xmm4, xmm3
        shufps xmm3, xmm3, 0xaa
        mulps xmm3, [eax + 0x20]
        shufps xmm4, xmm4, 0xff
        mulps xmm4, [eax + 0x30]
        mov eax, to
        addps xmm2, xmm1
        addps xmm2, xmm3
        addps xmm2, xmm4
        movups [eax], xmm2
    }
    // clang-format on
#endif
}

// nothing passes this projector to shadow_projector_step
ShadowProjector rm_rail_tank_shadow = {NULL,
                                       RM_RAIL_TANK_SHADOW_IMAGE,
                                       (ProjectorTest)rm_rail_tank_shadow_want,
                                       (ProjectorTest)rm_rail_tank_shadow_list,
                                       (ProjectorTest)rm_rail_tank_shadow_draw,
                                       NULL};

HeliNode rm_rail_01_nodes[HELI_NODES] = {
#include "stage/set/rm_rail/rm_rail_01_nodes.inc"
};

// indices of the last CHAR_TAN_H and CHAR_TAN_K with models. only the second
// resets to TAN_K_NONE on a miss
int rm_rail_tank_shadow_tan_h = RM_RAIL_TANK_SHADOW_TAN_H_INITIAL;

int rm_rail_tank_shadow_tan_k = RM_RAIL_TANK_SHADOW_TAN_K_INITIAL;

// nothing in the game reads it
int unread_orb_lean_start = UNREAD_43E238_INITIAL;

// last CHAR_TANK found, indexed in units
int rm_rail_tank_shadow_unit;

#define PARTICLES_SCENE 0x11
#define LAST_BURST_CLOCK 740

// hold the base fade at full strength for half the particle's life, then fade
// to zero. vars[0] holds the anchor and distance in w. vars[1] holds the size
// and growth per step in w
enum BurstStep {
    BURST_FLICKERS, // down to half its fade, slowing as it goes
    // move vars[0].w from the anchor toward the camera. randomize the size
    // between half and all of vars[1]
    BURST_TOWARD_CAMERA,
    // flickers to nothing, and turns about its velocity to face the camera
    BURST_ALONG_VELOCITY,
    // move vars[0].w from the camera toward the anchor. cap alpha at half the
    // current fade
    BURST_BEFORE_CAMERA,
    BURST_PULSES, // sized as BURST_TOWARD_CAMERA is, and stays in place
    BURST_FADES // only fades, as any value past these does
};

#define ALPHA_MOST 0.95F
#define SIZED_ALPHA_MOST 0.9F
#define BEFORE_CAMERA_ALPHA_MOST 0.5F
#define ALONG_FADE_MOST 0.5F
#define FLICKER_VELOCITY_KEPT 0.995F

void rm_rail_01_particle_step(ParticleList *list, Particle *particle)
{
    float fade;
    float alpha;
    switch (particle->burst_step) {
    case BURST_FLICKERS:
        if (particle->life / 2 > particle->signed_age) {
            fade = 1.0F;
        } else {
            fade = (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        }
        alpha = random_fraction() * 0.5F;
        alpha += 0.5F;
        alpha *= fade;
        if (alpha > ALPHA_MOST) {
            alpha = ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        particle->velocity.x *= FLICKER_VELOCITY_KEPT;
        particle->velocity.y *= FLICKER_VELOCITY_KEPT;
        particle->velocity.z *= FLICKER_VELOCITY_KEPT;
        break;
    case BURST_TOWARD_CAMERA: {
        alpha = particle->life / 2 > particle->signed_age
                    ? 1.0F
                    : (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        if (alpha > SIZED_ALPHA_MOST) {
            alpha = SIZED_ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        floats3_copy(&particle->position.x, &particle->vars[0].x);
        Vector toward;
        toward.x = camera.position.x - particle->position.x;
        toward.y = camera.position.y - particle->position.y;
        toward.z = camera.position.z - particle->position.z;
        vector_set_length(&toward, &toward, particle->vars[0].w);
        particle->position.x = particle->vars[0].x + toward.x;
        particle->position.y = particle->vars[0].y + toward.y;
        particle->position.z = particle->vars[0].z + toward.z;
        float scale = random_fraction() * 0.5F;
        scale += 0.5F;
        vector_scale(&particle->size, &particle->vars[1], scale);
        particle->vars[1].x += particle->vars[1].w;
        particle->vars[1].y += particle->vars[1].w;
        particle->vars[1].z += particle->vars[1].w;
        break;
    }
    case BURST_BEFORE_CAMERA: {
        if (particle->life / 2 > particle->signed_age) {
            fade = 1.0F;
        } else {
            fade = (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        }
        alpha = (random_fraction() * 0.25F + 0.75F) * fade * 0.5F;
        if (alpha > BEFORE_CAMERA_ALPHA_MOST) {
            alpha = BEFORE_CAMERA_ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        floats3_copy(&particle->position.x, &particle->vars[0].x);
        Vector away;
        vector_subtract(&away, &particle->position, &camera.position);
        vector_set_length(&away, &away, particle->vars[0].w);
        vector_add(&particle->position, &away, &camera.position);
        break;
    }
    case BURST_PULSES: {
        alpha = particle->life / 2 > particle->signed_age
                    ? 1.0F
                    : (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        if (alpha > SIZED_ALPHA_MOST) {
            alpha = SIZED_ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        float scale = random_fraction() * 0.5F;
        scale += 0.5F;
        vector_scale(&particle->size, &particle->vars[1], scale);
        particle->vars[1].x += particle->vars[1].w;
        particle->vars[1].y += particle->vars[1].w;
        particle->vars[1].z += particle->vars[1].w;
        break;
    }
    case BURST_ALONG_VELOCITY: {
        fade = particle->life / 2 > particle->signed_age
                   ? 1.0F
                   : (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        if (fade > ALONG_FADE_MOST) {
            fade = ALONG_FADE_MOST;
        } else if (fade < 0.0F) {
            fade = 0.0F;
        }
        alpha = random_fraction() * fade * 2.0F;
        if (alpha > ALPHA_MOST) {
            alpha = ALPHA_MOST;
        } else if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        __declspec(align(16)) Matrix facing;
        matrix_copy_inline(&facing, &matrix_base);
        if (0.0F != particle->velocity.x || 0.0F != particle->velocity.y ||
            0.0F != particle->velocity.z) {
            Vector *x = (Vector *)&facing.m[MATRIX_ROW_X];
            Vector *y = (Vector *)&facing.m[MATRIX_ROW_Y];
            Vector *z = (Vector *)&facing.m[MATRIX_ROW_Z];
            vector_subtract(z, &camera.position, &particle->position);
            if (0.0F != z->x || 0.0F != z->y || 0.0F != z->z) {
                vector_copy3(y, &particle->velocity);
                vector_cross(x, y, z);
                vector_cross(z, x, y);
                vector_normalize(x, x);
                vector_normalize(y, y);
                vector_normalize(z, z);
            }
        }
        matrix_angle_radians_xyz(&particle->angles.x, &facing);
        break;
    }
    default:
        alpha = particle->life / 2 > particle->signed_age
                    ? 1.0F
                    : (1.0F - particle->age * (1.0F / particle->life)) * 2.0F;
        if (alpha > 1.0F) {
            alpha = 1.0F;
        }
        if (alpha < 0.0F) {
            alpha = 0.0F;
        }
        particle->alpha = alpha;
        break;
    }
}

// the CHAR_HELI's slot throws its particles another way until SLOT_TURN_CLOCK,
// and from a second point too after SECOND_BURST_CLOCK
#define SLOT_TURN_CLOCK 180
#define FIRST_SPARKS_CLOCK 581
#define SECOND_BURST_CLOCK 602
// the meshes of the bursts' particles
#define SPARK_MESH 16
#define FADING_MESH 23
#define STREAK_MESH 26
#define FLARE_MESH 27
#define SPARKS 64
#define CLUSTERS 3
#define STREAKS 8
#define SOURCE_SLOTS 4
// a cluster starts this far from CHAR_HELI, plus a random part of the span
#define CLUSTER_REACH_LEAST 1.0F
#define CLUSTER_REACH_SPAN 3.0F
// spacing between consecutive streak origins in one cluster
#define STREAK_SPACING (0.6F * 3.0F)
// a cluster's FADING_MESH spins up to half this each way, in radians a step
#define SPIN_SPAN (TURN_RADIANS / 800)

// the bursts fly from part 0 of the last CHAR_HELI in units. the first has only
// sparks. the other two add clusters, and the last also adds two pulses
void rm_rail_01_bursts_emit(Stage *stage)
{
    if (scene_current != PARTICLES_SCENE) {
        return;
    }
    if (world_paused) {
        return;
    }
    if (!rm_rail_01_bursts) {
        return;
    }
    int heli = -1;
    Vector origin = {0.0F};
    Vector &place = origin;
    Vector point = {0.0F};
    __declspec(align(16)) Matrix part_matrix;
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_HELI) {
            heli = i;
            matrix_stack_push();
            matrix_load_at(&unit->matrices[0], unit->position);
            matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES]);
            {
                matrix_current_get(&part_matrix);
                place.x = part_matrix.m[12];
                place.y = part_matrix.m[13];
                place.z = part_matrix.m[14];
                Vector offset = {-1.5F, -1.0F, -2.0F};
                matrix_current_transform_point(&point.x, &offset.x);
            }
            // @hack redundant: w made 1, which nothing reads
            point.w = 1.0F;
            matrix_pop(1);
        }
    }
    if (heli < 0) {
        return;
    }
    // a new slot takes the key of the first queued one
    if (scene_clock < LAST_BURST_CLOCK && !(scene_clock & 1)) {
        Vector first = {-0.75F, -1.0F, -2.0F};
        Vector second = {-0.75F, -2.0F, -1.0F};
        Vector velocity;
        vector_set(&velocity, -0.15F, -0.05F, -0.2F, 1.0F);
        if (scene_clock < SLOT_TURN_CLOCK) {
            vector_set(&velocity, -0.15F, -0.3F, -0.05F, 1.0F);
        }
        matrix_push(&part_matrix);
        matrix_current_transform_point_in_place(&first.x);
        matrix_current_transform_point_in_place(&second.x);
        matrix_current_transform_direction_in_place(&velocity.x);
        matrix_pop(1);
        ParticleSlot *slot = particle_slot_find(heli, PARTICLE_DRAW_MESHES, 1);
        if (!slot) {
            ParticleSlot *other =
                particle_slot_find(heli, PARTICLE_DRAW_QUEUED, 0);
            if (other) {
                slot = particle_slot_add(&other->key, PARTICLE_DRAW_MESHES);
            }
        }
        if (slot) {
            particle_slot_emit(slot, &first.x, &velocity.x,
                               PARTICLE_SLOT_SECOND, 1.5F);
            if (scene_clock > SECOND_BURST_CLOCK) {
                particle_slot_emit(slot, &second.x, &velocity.x,
                                   PARTICLE_SLOT_SECOND, 1.5F);
            }
        }
    }
    Particle sent;
    Particle &particle = sent;

    if (scene_clock == FIRST_SPARKS_CLOCK) {
        Vector no_throw = {0.0F};
        particle_reset(&particle);
        particle.fall = 0.25F;
        particle.life = 20;
        particle.trail_count = 0;
        // @hack redundant: particle_reset already set color and alpha in all
        // templates and faces_camera in two
        particle.color = OPAQUE_WHITE;
        particle.model = stage->model;
        particle.meshes = 0;
        particle.kind = 0;
        particle.faces_camera = 1;
        particle.alpha = 1.0F;
        particle.size.x = particle.size.y = particle.size.z = 0.25F;
        particle.position.x = point.x;
        particle.position.y = point.y;
        particle.mesh = SPARK_MESH;
        particle.burst_step = BURST_FLICKERS;
        particle.position.z = point.z;
        for (int i = 0; i < SPARKS; i++) {
            int pitch = rand() - ANGLE_QUARTER_TURN;
            int heading = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            float speed = random_fraction() * 0.5F;
            vector_from_angles(&particle.velocity, pitch, heading, speed);
            particle_emit(rm_rail_01_bursts, &particle, &no_throw.x);
        }
    }

    unsigned frame = scene_clock;
    if (frame == SECOND_BURST_CLOCK || frame == LAST_BURST_CLOCK) {
        Vector no_throw = {0.0F};
        particle_reset(&particle);
        particle.fall = 0.25F;
        particle.life = 90;
        particle.trail_count = 0;
        particle.color = OPAQUE_WHITE;
        particle.model = stage->model;
        particle.meshes = 0;
        particle.kind = 0;
        particle.faces_camera = 1;
        particle.alpha = 1.0F;
        particle.size.x = particle.size.y = particle.size.z = 0.25F;
        particle.position.x = point.x;
        particle.position.y = point.y;
        particle.mesh = SPARK_MESH;
        particle.burst_step = BURST_FLICKERS;
        particle.position.z = point.z;
        for (int i = 0; i < SPARKS; i++) {
            int pitch = rand() - ANGLE_QUARTER_TURN;
            int heading = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            float speed = random_fraction() * 0.5F;
            Vector *to = &particle.velocity;
            float radians = ANGLE_RADIANS(pitch);
            to->y = sin(radians);
            to->w = cos(radians);
            to->x = sin(heading * ANGLE_TO_RADIANS);
            to->z = cos(heading * ANGLE_TO_RADIANS);
            float flat = to->w * speed;
            to->x = flat * to->x;
            to->z = flat * to->z;
            to->y = to->y * speed;
            particle_emit(rm_rail_01_bursts, &particle, &no_throw.x);
        }
        frame = scene_clock;
    }
    if (frame == SECOND_BURST_CLOCK || frame == LAST_BURST_CLOCK) {
        Vector no_throw = {0.0F};
        particle_reset(&particle);
        particle.model = stage->model;
        particle.alpha = 1.0F;
        particle.life = 60;
        particle.trail_count = 0;
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.0F;
        particle.meshes = 0;
        particle.kind = 0;
        particle.faces_camera = 1;
        particle.fades_near = 0;
        particle.mesh = FLARE_MESH;
        particle.size.x = particle.size.y = particle.size.z = 1.5F;
        particle.burst_step = BURST_BEFORE_CAMERA;
        vector_copy3(&particle.position, &place);
        vector_copy3(&particle.vars[0], &place);
        particle.vars[0].w = 0.5F;
        vector_set(&particle.vars[1], 1.5F, 1.5F, 1.5F, 0.0F);
        particle_emit(rm_rail_01_bursts, &particle, &no_throw.x);
        for (int cluster = 0; cluster < CLUSTERS; cluster++) {
            Vector at;
            int pitch = rand() - ANGLE_QUARTER_TURN;
            int heading = rand() * (ANGLE_TURN / (RAND_MAX + 1));
            float length =
                random_fraction() * CLUSTER_REACH_SPAN + CLUSTER_REACH_LEAST;
            {
                Vector *to = &at;
                float radians = ANGLE_RADIANS(pitch);
                to->y = sin(radians);
                to->w = cos(radians);
                to->x = sin(heading * ANGLE_TO_RADIANS);
                to->z = cos(heading * ANGLE_TO_RADIANS);
                float flat = to->w * length;
                to->x = flat * to->x;
                to->z = flat * to->z;
                to->y *= length;
                at.x = to->x + origin.x;
                at.y = place.y + to->y;
                at.z = place.z + to->z;
            }
            particle_reset(&particle);
            particle.fall = 0.0F;
            particle.life = 50;
            particle.trail_count = 0;
            particle.color = OPAQUE_WHITE;
            particle.model = stage->model;
            particle.meshes = 0;
            particle.kind = 0;
            particle.faces_camera = 0;
            particle.alpha = 1.0F;
            particle.mesh = STREAK_MESH;
            particle.size.x = particle.size.y = particle.size.z = 12.0F;
            particle.burst_step = BURST_ALONG_VELOCITY;
            particle.position.x = at.x;
            particle.position.y = at.y;
            particle.position.z = at.z;
            for (int i = 0; i < STREAKS; i++) {
                int turn_pitch = rand() - ANGLE_QUARTER_TURN;
                int turn_heading = rand() * (ANGLE_TURN / (RAND_MAX + 1));
                float radians = ANGLE_RADIANS(turn_pitch);
                particle.velocity.y = sin(radians);
                particle.velocity.w = cos(radians);
                sent.velocity.x = sin(turn_heading * ANGLE_TO_RADIANS);
                sent.velocity.z = cos(turn_heading * ANGLE_TO_RADIANS);
                float flat = sent.velocity.w * STREAK_SPACING;
                float dx = flat * sent.velocity.x;
                float dy = sent.velocity.y * STREAK_SPACING;
                sent.velocity.y = dy;
                particle.position.x += dx;
                particle.velocity.x = dx;
                particle.position.y += dy;
                particle.velocity.z = flat * particle.velocity.z;
                particle.position.z += particle.velocity.z;
                const int &roll = rand();
                float fraction = roll * (1.0F / (RAND_MAX + 1.0F));
                float speed = fraction * 0.0125F;
                speed += 0.0125F;
                vector_set_length(&particle.velocity, &particle.velocity,
                                  speed);
                particle_emit(rm_rail_01_bursts, &particle, &no_throw.x);
            }
            particle_reset(&particle);
            particle.model = stage->model;
            particle.alpha = 1.0F;
            particle.life = 60;
            particle.trail_count = 0;
            particle.color = OPAQUE_WHITE;
            particle.fall = 0.0F;
            particle.meshes = 0;
            particle.kind = 0;
            particle.faces_camera = 1;
            particle.mesh = FLARE_MESH;
            particle.size.x = particle.size.y = particle.size.z = 10.0F;
            particle.burst_step = BURST_TOWARD_CAMERA;
            vector_copy3(&particle.position, &at);
            vector_copy3(&particle.vars[0], &at);
            particle.vars[0].w = 8.0F;
            vector_set(&particle.vars[1], 10.0F, 10.0F, 10.0F, 0.0F);
            particle_emit(rm_rail_01_bursts, &particle, &no_throw.x);
            particle_reset(&particle);
            particle.fall = 0.0F;
            particle.alpha = 1.0F;
            particle.size.x = particle.size.y = particle.size.z = 10.0F;
            particle.life = 80;
            particle.trail_count = 0;
            particle.color = OPAQUE_WHITE;
            particle.model = stage->model;
            particle.meshes = 0;
            particle.kind = 0;
            particle.faces_camera = 1;
            particle.mesh = FADING_MESH;
            particle.burst_step = BURST_FADES;
            vector_copy3(&particle.position, &at);
            particle.spin.z = (random_fraction() - 0.5F) * SPIN_SPAN;
            particle_emit(rm_rail_01_bursts, &particle, &no_throw.x);
        }
        matrix_push(&part_matrix);
        {
            Vector from = {0.0F, -1.0F, -1.0F};
            matrix_current_transform_point_in_place(&from.x);
            int n = 0;
            Vector velocities[SOURCE_SLOTS] = {
                {0.1F, 0.1F, 0.05F, 1.0F},
                {0.06F, 0.2F, 0.1F, 1.0F},
                {-0.15F, 0.25F, 0.0F, 1.0F},
                {-0.1F, 0.3F, -0.15F, 1.0F},
            };
            for (; n < SOURCE_SLOTS; n++) {
                ParticleSlot *slot =
                    particle_slot_find(heli, PARTICLE_DRAW_QUEUED, n);
                struct Send {
                    ParticleSlot *slot;
                    Vector *velocity;
                };
                Send arg = {slot, &velocities[n]};
                if (arg.slot) {
                    Send copy = arg;
                    particle_slot_emit(copy.slot, &from.x, &copy.velocity->x,
                                       PARTICLE_SLOT_SOURCE, 1.0F);
                }
            }
        }
        matrix_pop(1);
        if (scene_clock == LAST_BURST_CLOCK) {
            // @hack spelling: declare a second zero vector, last_no_throw,
            // instead of reusing no_throw
            Vector last_no_throw = {0.0F};
            particle_reset(&particle);
            particle.model = stage->model;
            particle.size.x = particle.size.y = particle.size.z = 15.0F;
            particle.life = 90;
            particle.trail_count = 0;
            particle.color = OPAQUE_WHITE;
            particle.fall = 0.0F;
            particle.meshes = 0;
            particle.kind = 0;
            particle.faces_camera = 0;
            particle.alpha = 1.0F;
            particle.mesh = FLARE_MESH;
            particle.burst_step = BURST_PULSES;
            vector_copy3(&particle.position, &place);
            vector_copy3(&particle.vars[0], &place);
            particle.vars[0].w = 0.5F;
            vector_set(&particle.vars[1], 15.0F, 15.0F, 15.0F, 0.0F);
            particle.angles.x = -QUARTER_TURN_RADIANS;
            particle_emit(rm_rail_01_bursts, &particle, &last_no_throw.x);
            particle_emit(rm_rail_01_bursts, &particle, &last_no_throw.x);
        }
    }
}

#define DRIFT_LENGTH_MOST 0.005F
#define DRIFT_STEPS_MOST 3

// vars[3] accelerates the particle for drift_steps steps. the next drift lies
// in the plane spanned by vars[0] and vars[1], perpendicular to the stream
void rm_rail_01_drift_step(ParticleList *list, Particle *particle)
{
    if (particle->never_drifts) {
        return;
    }
    if (particle->drift_steps > 0) {
        floats3_add(&particle->velocity.x, &particle->velocity.x,
                    &particle->vars[3].x);
        particle->drift_steps--;
        return;
    }
    __declspec(align(16)) Matrix axes;
    matrix_copy_inline(&axes, &matrix_base);
    matrix_set_axes(&axes, &particle->vars[0], &particle->vars[1],
                    &particle->vars[2]);
    sin_cos_sine_first(angle_radians(rand() * (ANGLE_TURN / (RAND_MAX + 1))),
                       &particle->vars[3].y, &particle->vars[3].x);
    float speed = random_fraction() * DRIFT_LENGTH_MOST;
    particle->vars[3].x *= speed;
    particle->vars[3].y *= speed;
    particle->vars[3].z = 0.0F;
    particle->vars[3].w = 0.0F;
    matrix_transform_vector(&axes, &particle->vars[3], &particle->vars[3]);
    particle->drift_steps = rand() % DRIFT_STEPS_MOST + 1;
}

#define FIRST_STREAM_CLOCK 181
#define SECOND_STREAM_CLOCK 451
#define FIRST_STREAM_LIFE 149
#define SECOND_STREAM_LIFE 79
// the stream runs along the line from CHAR_R_RYU to CHAR_HELI, raised by
// STREAM_RISE. its middle lies STREAM_BACK behind the CHAR_R_RYU
#define STREAM_RISE 1.0F
#define STREAM_HALF_LENGTH 8.0F
#define STREAM_BACK 5.0F
#define STREAM_REACH 4.0F // the most it spreads from the line
#define STREAM_SPEED 0.1F
#define LAST_BURST_PARTICLES 32
// spins of up to half this either way, in radians a step
#define LAST_BURST_SPIN_SPAN (TURN_RADIANS / 40)

// at LAST_BURST_CLOCK, part 0 of the first CHAR_HELI also throws up a burst.
// its particles go in the stream's list, and fall without drifting
void rm_rail_01_stream_emit(Stage *stage)
{
    if (scene_current != PARTICLES_SCENE) {
        return;
    }
    if (world_paused) {
        return;
    }
    if (scene_clock == FIRST_STREAM_CLOCK ||
        scene_clock == SECOND_STREAM_CLOCK) {
        int from = -1;
        int to = -1;
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            if (unit->family == UNIT_CHARACTER) {
                if (unit->kind == CHAR_R_RYU) {
                    from = i;
                    if (to >= 0) {
                        break;
                    }
                }
                if (unit->kind == CHAR_HELI) {
                    to = i;
                    if (from >= 0) {
                        break;
                    }
                }
            }
        }
        if (from >= 0 && to >= 0) {
            matrix_stack_push();
            __declspec(align(16)) Matrix axes;
            matrix_copy_inline(&axes, &matrix_base);
            Vector *side = (Vector *)&axes.m[MATRIX_ROW_X];
            Vector *up = (Vector *)&axes.m[MATRIX_ROW_Y];
            Vector *ahead = (Vector *)&axes.m[MATRIX_ROW_Z];
            const Vector *end = &units[to].positions[0];
            ahead->x = end->x - units[from].positions[0].x;
            const Vector *origin = &units[from].positions[0];
            ahead->y = end->y - origin->y;
            ahead->z = end->z - origin->z;
            // @hack redundant: the base matrix already set each row's w to 0
            up->x = 0.0F;
            up->y = 1.0F;
            up->z = 0.0F;
            up->w = 0.0F;
            vector_cross_inline((Vector *)&axes.m[MATRIX_ROW_X],
                                (Vector *)&axes.m[MATRIX_ROW_Y],
                                (Vector *)&axes.m[MATRIX_ROW_Z]);
            vector_cross_inline((Vector *)&axes.m[MATRIX_ROW_Y],
                                (Vector *)&axes.m[MATRIX_ROW_Z],
                                (Vector *)&axes.m[MATRIX_ROW_X]);
            vector_normalize(side, side);
            vector_normalize(up, up);
            vector_normalize(ahead, ahead);
            side->w = 0.0F;
            up->w = 0.0F;
            ahead->w = 0.0F;
            matrix_copy_inline(&matrix_current, &axes);
            matrix_current.m[12] = origin->x;
            matrix_current.m[13] = origin->y;
            matrix_current.m[14] = origin->z;
            matrix_current.m[13] += STREAM_RISE;
            Vector no_throw = {0.0F};
            Particle particle;
            particle_reset(&particle);
            particle.life = scene_clock == FIRST_STREAM_CLOCK
                                ? FIRST_STREAM_LIFE
                                : SECOND_STREAM_LIFE;
            particle.trail_count = 0;
            particle.fall = 0.0F;
            particle.model = stage->model;
            particle.meshes = 0;
            particle.kind = 0;
            // @hack redundant: particle_reset already set faces_camera and
            // alpha, here and in the burst below. the loop replaces mesh
            particle.faces_camera = 0;
            particle.alpha = 1.0F;
            particle.mesh = 13;
            particle.fades_near = 0;
            particle.never_drifts = 0;
            // @bug memory: if no list was free at the start, rm_rail_01_stream
            // is null. the loop reads last_index_limit through it
            for (int n = 0; n < rm_rail_01_stream->last_index_limit; n++) {
                // @hack spelling: extra parentheses around the first product
                // here and in the size
                particle.position.z =
                    ((random_fraction() - 0.5F) * 2.0F) * STREAM_HALF_LENGTH -
                    STREAM_BACK;
                sin_cos_sine_first(
                    angle_radians(rand() * (ANGLE_TURN / (RAND_MAX + 1))),
                    &particle.position.y, &particle.position.x);
                float reach = random_fraction() * STREAM_REACH;
                particle.position.x *= reach;
                // @hack redundant: reach in w, which the transform replaces
                particle.position.w = reach;
                particle.position.y *= reach;
                matrix_transform_point(&matrix_current, &particle.position.x,
                                       &particle.position.x);
                particle.velocity.x = 0.0F;
                particle.velocity.y = 0.0F;
                particle.velocity.z = STREAM_SPEED;
                matrix_transform_direction(&matrix_current,
                                           &particle.velocity.x,
                                           &particle.velocity.x);
                particle.size.x = particle.size.y = particle.size.z =
                    ((random_fraction() * 0.25F) + 0.25F) * 0.5F;
                switch (rand() % 3) {
                case 0:
                    particle.mesh = 11;
                    break;
                case 1:
                    particle.mesh = 12;
                    break;
                case 2:
                    particle.mesh = 13;
                    break;
                }
                vector_copy3(&particle.vars[0], side);
                vector_copy3(&particle.vars[1], up);
                vector_copy3(&particle.vars[2], ahead);
                Vector *drift = &particle.vars[3];
                sin_cos_sine_first(
                    angle_radians(rand() * (ANGLE_TURN / (RAND_MAX + 1))),
                    &drift->y, &drift->x);
                float speed = random_fraction() * DRIFT_LENGTH_MOST;
                drift->x *= speed;
                drift->y *= speed;
                // @hack redundant: the drift's w, which nothing reads
                drift->w = speed;
                drift->z = 0.0F;
                matrix_transform_direction(&matrix_current, &drift->x,
                                           &drift->x);
                particle.drift_steps = rand() % DRIFT_STEPS_MOST + 1;
                particle.angles.x = random_fraction() * TURN_RADIANS;
                particle.angles.y = random_fraction() * TURN_RADIANS;
                particle.angles.z = random_fraction() * TURN_RADIANS;
                particle_emit(rm_rail_01_stream, &particle, &no_throw.x);
            }
            matrix_stack_pop();
        }
    }
    if (scene_clock == LAST_BURST_CLOCK) {
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER &&
                units[i].kind == CHAR_HELI) {
                matrix_stack_push();
                matrix_load_at(units[i].matrices, units[i].position);
                matrix_product(&matrix_current,
                               &units[i].matrices[UNIT_OWN_MATRICES],
                               &matrix_current);
                Vector point;
                point.x = matrix_current.m[12];
                point.y = matrix_current.m[13];
                point.z = matrix_current.m[14];
                matrix_stack_pop();
                Vector no_throw = {0.0F};
                Particle particle;
                particle_reset(&particle);
                particle.fall = 0.4F;
                particle.life = 180;
                particle.trail_count = 0;
                particle.model = stage->model;
                particle.meshes = 0;
                particle.kind = 0;
                particle.faces_camera = 0;
                particle.alpha = 1.0F;
                particle.fades_near = 0;
                particle.never_drifts = 1;
                vector_copy3(&particle.position, &point);
                for (int n = 0; n < LAST_BURST_PARTICLES; n++) {
                    float speed = (random_fraction() + 1.0F) * 0.25F;
                    sin_cos_sine_first(
                        angle_radians(rand() * (ANGLE_TURN / (RAND_MAX + 1))),
                        &particle.velocity.y, &particle.velocity.w);
                    sin_cos_sine_first(
                        angle_radians(rand() * (ANGLE_TURN / (RAND_MAX + 1))),
                        &particle.velocity.x, &particle.velocity.z);
                    if (particle.velocity.y < 0.0F) {
                        particle.velocity.y *= -1.0F;
                    }
                    particle.velocity.y *= speed;
                    particle.velocity.w *= speed;
                    particle.velocity.x *= particle.velocity.w;
                    particle.velocity.z *= particle.velocity.w;
                    particle.mesh = rand() % 5 + 1;
                    particle.size.x = particle.size.y = particle.size.z =
                        random_fraction() * 0.75F + 0.5F;
                    particle.angles.x = random_fraction() * TURN_RADIANS;
                    particle.angles.y = random_fraction() * TURN_RADIANS;
                    particle.angles.z = random_fraction() * TURN_RADIANS;
                    particle.spin.x =
                        (random_fraction() - 0.5F) * LAST_BURST_SPIN_SPAN;
                    particle.spin.y =
                        (random_fraction() - 0.5F) * LAST_BURST_SPIN_SPAN;
                    particle_emit(rm_rail_01_stream, &particle, &no_throw.x);
                }
                break;
            }
        }
    }
}

void rm_rail_01_nodes_start(Stage *stage)
{
    for (unsigned int i = 0; i < HELI_NODES; i++) {
        rm_rail_01_nodes[i].node =
            model_node_add(stage->model, rm_rail_01_nodes[i].mesh);
        matrix_copy_inline(&rm_rail_01_nodes[i].matrix, &matrix_base);
        rm_rail_01_nodes[i].alpha = 0.0F;
    }
}

void rm_rail_01_nodes_end(Stage *stage)
{
    for (unsigned int i = 0; i < HELI_NODES; i++) {
        // @bug memory: if model_node_add failed at the start, model_node_remove
        // reads mesh_index through null
        model_node_remove(stage->model, rm_rail_01_nodes[i].node);
        rm_rail_01_nodes[i].node = 0;
    }
}

// one node points past the player. two face the camera, the second twice the
// size of the first
#define POINTED_NODE 0
#define FACING_NODE 1
#define DOUBLE_FACING_NODE 2

#define NODES_SCENE 0x3b
#define AIM_AFTER_CLOCK 300
#define AIM_THROUGH_CLOCK 420
#define AIM_POINT -26.4F, 11.96F, 76.99F // in the world
#define POINTED_AFTER_CLOCK 570
#define FACING_FROM_CLOCK 421
#define FACING_BEFORE_CLOCK 480
#define FACING_GROW_CLOCK 431.0F
#define FACING_GROWTH 0.05F // the share of size and alpha gained a step
// node mount points relative to CHAR_HELI part 0
#define MOUNT_X 0.0F
#define MOUNT_Y (-1.5291F)
#define MOUNT_Z 4.6764F
#define POINTED_LENGTH 2.5F
#define POINTED_BACK 1.4F // how far behind the mount it stands
#define FACING_TOWARD_CAMERA 4.0F
#define FACING_SIZE 50.0F
#define FACING_ALPHA 0.45F
// aim offset from the player
#define POINTED_AT_X 3.0F
#define POINTED_AT_Y 1.5F

// the pointed node turns its y axis as near the camera as pointing allows
void rm_rail_01_nodes_step(void)
{
    if (scene_current != NODES_SCENE || world_paused) {
        return;
    }
    const Matrix *current = &matrix_current;
    unsigned int frame = scene_clock;
    // @hack redundant: scale set to zero before its first use assigns it
    float scale = 0.0F;
    if (frame > AIM_AFTER_CLOCK && frame <= AIM_THROUGH_CLOCK) {
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER &&
                units[i].kind == CHAR_HELI) {
                Vector target = {AIM_POINT};
                unit_glare_aim_at(&units[i], &target.x);
                break;
            }
        }
    } else if (frame > POINTED_AFTER_CLOCK) {
        Vector mount;
        mount.x = 0.0F;
        mount.y = 0.0F;
        mount.z = 0.0F;
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER &&
                units[i].kind == CHAR_HELI) {
                matrix_stack_push();
                matrix_load_at(units[i].matrices, units[i].position);
                matrix_product(&matrix_current,
                               &units[i].matrices[UNIT_OWN_MATRICES],
                               &matrix_current);
                matrix_translate_xyz(MOUNT_X, MOUNT_Y, MOUNT_Z);
                mount.x = current->m[12];
                mount.y = current->m[13];
                mount.z = current->m[14];
                matrix_pop(1);
                break;
            }
        }
        Vector point;
        point.x = units[0].positions[0].x;
        point.y = units[0].positions[0].y;
        point.z = units[0].positions[0].z;
        point.x += POINTED_AT_X;
        point.y += POINTED_AT_Y;
        __declspec(align(16)) Matrix look;
        matrix_copy_inline(&look, &matrix_base);
        look.m[4] = camera.position.x - mount.x;
        look.m[5] = camera.position.y - mount.y;
        look.m[6] = camera.position.z - mount.z;
        look.m[8] = point.x - mount.x;
        look.m[9] = point.y - mount.y;
        look.m[10] = point.z - mount.z;
        vector_cross_inline((Vector *)&look.m[MATRIX_ROW_X],
                            (Vector *)&look.m[MATRIX_ROW_Y],
                            (Vector *)&look.m[MATRIX_ROW_Z]);
        vector_cross_inline((Vector *)&look.m[MATRIX_ROW_Y],
                            (Vector *)&look.m[MATRIX_ROW_Z],
                            (Vector *)&look.m[MATRIX_ROW_X]);
        vector_normalize((Vector *)&look.m[MATRIX_ROW_X],
                         (Vector *)&look.m[MATRIX_ROW_X]);
        vector_normalize((Vector *)&look.m[MATRIX_ROW_Y],
                         (Vector *)&look.m[MATRIX_ROW_Y]);
        vector_set_length((Vector *)&look.m[MATRIX_ROW_Z],
                          (Vector *)&look.m[MATRIX_ROW_Z], POINTED_LENGTH);
        look.m[12] = mount.x;
        look.m[13] = mount.y;
        look.m[14] = mount.z;
        Vector back;
        vector_set_length(&back, (Vector *)&look.m[MATRIX_ROW_Z], POINTED_BACK);
        look.m[12] -= back.x;
        look.m[13] -= back.y;
        look.m[14] -= back.z;
        matrix_copy_inline(&rm_rail_01_nodes[POINTED_NODE].matrix, &look);
        rm_rail_01_nodes[POINTED_NODE].alpha = 1.0F;
    } else {
        rm_rail_01_nodes[POINTED_NODE].alpha = 0.0F;
    }
    if (frame < FACING_FROM_CLOCK || frame >= FACING_BEFORE_CLOCK) {
        rm_rail_01_nodes[FACING_NODE].alpha = 0.0F;
        rm_rail_01_nodes[DOUBLE_FACING_NODE].alpha = 0.0F;
        return;
    }
    Vector mount;
    mount.x = 0.0F;
    mount.y = 0.0F;
    mount.z = 0.0F;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_HELI) {
            matrix_stack_push();
            matrix_load_at(units[i].matrices, units[i].position);
            matrix_product(&matrix_current,
                           &units[i].matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
            {
                float *m = matrix_current.m;
                float a, b, c;
                a = m[0] * MOUNT_X;
                b = m[4] * MOUNT_Y;
                c = m[8] * MOUNT_Z;
                a = a + b;
                m[12] = a + c + m[12];
                a = m[1] * MOUNT_X;
                b = m[5] * MOUNT_Y;
                c = m[9] * MOUNT_Z;
                a = a + b;
                m[13] = a + c + m[13];
                a = m[2] * MOUNT_X;
                b = m[6] * MOUNT_Y;
                c = m[10] * MOUNT_Z;
                a = a + b;
                m[14] = a + c + m[14];
            }
            mount.x = current->m[12];
            mount.y = current->m[13];
            mount.z = current->m[14];
            matrix_pop(1);
            break;
        }
    }
    matrix_stack_push();
    {
        Vector toward;
        toward.x = camera.position.x - mount.x;
        toward.y = camera.position.y - mount.y;
        toward.z = camera.position.z - mount.z;
        vector_set_length(&toward, &toward, FACING_TOWARD_CAMERA);
        scale = (frame - FACING_GROW_CLOCK) * FACING_GROWTH;
        if (scale > 1.0F) {
            scale = 1.0F;
        } else if (scale < 0.0F) {
            scale = 0.0F;
        }
        float level = scale;
        scale *= FACING_SIZE;
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        float up_x = matrix_current.m[4] * scale;
        float up_y = matrix_current.m[5] * scale;
        float up_z = matrix_current.m[6] * scale;
        float side_x = matrix_current.m[0] * scale;
        float side_y = matrix_current.m[1] * scale;
        float side_z = matrix_current.m[2] * scale;
        float ahead_x = matrix_current.m[8] * scale;
        float ahead_y = matrix_current.m[9] * scale;
        float ahead_z = matrix_current.m[10] * scale;
        matrix_current.m[0] = side_x;
        matrix_current.m[4] = up_x;
        matrix_current.m[8] = ahead_x;
        matrix_current.m[1] = side_y;
        matrix_current.m[5] = up_y;
        matrix_current.m[9] = ahead_y;
        matrix_current.m[2] = side_z;
        matrix_current.m[6] = up_z;
        matrix_current.m[10] = ahead_z;
        matrix_current.m[12] += mount.x;
        matrix_current.m[13] += mount.y;
        matrix_current.m[14] += mount.z;
        matrix_current.m[12] += toward.x;
        matrix_current.m[13] += toward.y;
        matrix_current.m[14] += toward.z;
        matrix_copy_inline(&rm_rail_01_nodes[FACING_NODE].matrix,
                           &matrix_current);
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_current.m[0] = matrix_current.m[0] * scale * 2.0F;
        matrix_current.m[4] = matrix_current.m[4] * scale * 2.0F;
        matrix_current.m[8] = matrix_current.m[8] * scale * 2.0F;
        matrix_current.m[1] = matrix_current.m[1] * scale * 2.0F;
        matrix_current.m[5] = matrix_current.m[5] * scale * 2.0F;
        matrix_current.m[9] = matrix_current.m[9] * scale * 2.0F;
        matrix_current.m[2] = matrix_current.m[2] * scale * 2.0F;
        matrix_current.m[6] = matrix_current.m[6] * scale * 2.0F;
        matrix_current.m[10] = matrix_current.m[10] * scale * 2.0F;
        matrix_current.m[12] += mount.x;
        matrix_current.m[13] += mount.y;
        matrix_current.m[14] += mount.z;
        matrix_current.m[12] += toward.x;
        matrix_current.m[13] += toward.y;
        matrix_current.m[14] += toward.z;
        matrix_copy_inline(&rm_rail_01_nodes[DOUBLE_FACING_NODE].matrix,
                           &matrix_current);
        matrix_stack_pop();
        rm_rail_01_nodes[FACING_NODE].alpha = level * FACING_ALPHA;
        rm_rail_01_nodes[DOUBLE_FACING_NODE].alpha = level * FACING_ALPHA;
    }
}

void rm_rail_01_nodes_draw(Stage *stage)
{
    for (unsigned int i = 0; i < HELI_NODES; i++) {
        if (rm_rail_01_nodes[i].alpha > 0.0F) {
            ModelNode *node = rm_rail_01_nodes[i].node;
            if (node) {
                node->matrix = &rm_rail_01_nodes[i].matrix;
                node->alpha = rm_rail_01_nodes[i].alpha;
                if (!world_paused) {
                    model_node_light(stage->model, node);
                }
                node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
            }
        }
    }
}

#define TAN_K_NONE (-1)

// keep the last caster of each kind with a model. return PROJECTOR_START for a
// CHAR_TANK or 0 without one
int rm_rail_tank_shadow_want(void *argument)
{
    int found = 0;
    rm_rail_tank_shadow_tan_k = TAN_K_NONE;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER) {
            if (unit->kind == CHAR_TANK && unit->model != 0) {
                found = PROJECTOR_START;
                rm_rail_tank_shadow_unit = i;
                rm_rail_tank_shadow.model =
                    units[rm_rail_tank_shadow_unit].model->file;
            }
            if (unit->kind == CHAR_TAN_H && unit->model != 0) {
                rm_rail_tank_shadow_tan_h = i;
            }
            if (unit->kind == CHAR_TAN_K && unit->model != 0) {
                rm_rail_tank_shadow_tan_k = i;
            }
        }
    }
    return found;
}

// the meshes that cast, each with its first node
#define TANK_MESH 3
#define TAN_H_FIRST_MESH 2
#define TAN_H_MESHES 39
#define TAN_K_FIRST_MESH 8
#define TAN_K_MESHES 23

int rm_rail_tank_shadow_list(void)
{
    ShadowCaster casters[1 + TAN_H_MESHES + TAN_K_MESHES + 1];
    Unit *unit = &units[rm_rail_tank_shadow_unit];
    casters[0].model = unit->model;
    casters[0].node = model_node_first(unit->model, TANK_MESH);
    // @bug memory: the CHAR_TAN_H's index isn't tested, unlike the CHAR_TAN_K's
    // below. until a CHAR_TAN_H is found, this reads units[-1]
    ShadowCaster *at =
        shadow_casters_from_unit(&casters[1], &units[rm_rail_tank_shadow_tan_h],
                                 TAN_H_FIRST_MESH, TAN_H_MESHES);
    if (rm_rail_tank_shadow_tan_k >= 0) {
        at = shadow_casters_from_unit(at, &units[rm_rail_tank_shadow_tan_k],
                                      TAN_K_FIRST_MESH, TAN_K_MESHES);
    }
    at->model = 0;
    at->node = 0;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

#define EYE_DISTANCE 35.0F

int rm_rail_tank_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &units[rm_rail_tank_shadow_unit].points[0]);
    shadow_light_behind(&eye, &point, &shadow_direction, EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

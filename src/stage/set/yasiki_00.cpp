// STG_YASIK_00's four sets of rings. the first two start at two parts of a
// CHAR_R_RYU, and the others on the ground under a CHAR_GENIN

#include <d3d8types.h>
#include <stdlib.h>
#include "camera/view.h"
#include "collision/probe.h"
#include "effect/request.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "stage/set/yasiki.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define RINGS 20 // in a set
#define RING_MESH 0x2f
#define RING_IDLE 0xffffffff
// the first two sets start PART_RINGS at each part. rings 9 and 19 stay idle
#define FIRST_PART 11
#define SECOND_PART 7
#define PART_RINGS 9
#define SECOND_PART_FIRST_RING 10
// the last two sets start GROUND_RINGS under GROUND_PART. ring 19 stays idle
#define GROUND_PART 0
#define GROUND_RINGS 19
// the heights at which the probe for ground starts and ends
#define GROUND_TOP 30.0F
#define GROUND_BOTTOM (-30.0F)

struct RingParticle {
    ModelNode *node; // draws RING_MESH
    char pad_4[12];
    Vector position;
    Vector velocity; // per step
    unsigned int started; // scene_clock as it started, or RING_IDLE
    char pad_34[4];
    int life; // in steps
    float scale_from; // its scale, blended over its life
    float scale_to;
    float turn; // about the line of sight, in radians

    RingParticle() : started(RING_IDLE)
    {
    }
};

// how a set's rings start and move. a random value is drawn between each _low
// and _high. times are in steps
struct RingParticleSettings {
    int life_low;
    int life_high;
    int fade_in; // the first steps of its life
    int fade_out; // the last
    float alpha; // between the fades
    float scale_from_low;
    float scale_from_high;
    float scale_to_low;
    float scale_to_high;
    float across_low; // scales the direction's x and z
    float across_high;
    float up_low; // scales the direction's y
    float up_high;
    float acceleration; // of velocity.y, per step
    // start on a horizontal circle of the given radius. shift its center by
    // toward_camera along the direction from the camera target to the eye
    float toward_camera;
    float radius;
};

void yasiki_00_rings_update(unsigned int clock);
void yasiki_00_rings_queue(Model *model);
void yasiki_00_rings_first_start(void);
void yasiki_00_rings_second_start(void);
void yasiki_00_rings_second_rest_start(void);
void yasiki_00_rings_third_start(void);
void yasiki_00_rings_fourth_start(void);
void yasiki_00_z_bias_queue(PassStates **list);

static inline float random_between(float low, float high)
{
    return low + (high - low) * (rand() / (RAND_MAX + 1.0F));
}
// random_between, truncated toward 0
static inline int random_between_int(int low, int high)
{
    return (int)((float)low +
                 ((float)high - (float)low) * (rand() / (RAND_MAX + 1.0F)));
}
static inline StateCommand *state_command_next_conditional(void)
{
    StateCommand *command = &state_commands[state_command_count];
    return state_command_count < STATE_COMMANDS ? command : 0;
}

// the first two sets'
extern const RingParticleSettings yasiki_00_ring_settings[2] = {
#include "stage/set/yasiki_00/yasiki_00_ring_settings.inc"
};

// @hack type: leave the settings for the last two ring sets writable. both
// could be const
RingParticleSettings yasiki_00_ring_third_settings = {
#include "stage/set/yasiki_00/yasiki_00_ring_third_settings.inc"
};

RingParticleSettings yasiki_00_ring_fourth_settings = {
#include "stage/set/yasiki_00/yasiki_00_ring_fourth_settings.inc"
};

RingParticle yasiki_00_rings_first[RINGS];

RingParticle yasiki_00_rings_second[RINGS];

RingParticle yasiki_00_rings_third[RINGS];

RingParticle yasiki_00_rings_fourth[RINGS];

// start particle on the circle about centre, to fly along direction
void __stdcall ring_particle_start(RingParticle *particle,
                                   const RingParticleSettings *settings,
                                   const Vector *centre,
                                   const Vector *direction)
{
    particle->started = scene_clock;
    vector_random_circle(&particle->position, &axis_y, settings->radius);
    vector_add(&particle->position, &particle->position, centre);
    particle->life =
        random_between_int(settings->life_low, settings->life_high);
    particle->scale_from =
        random_between(settings->scale_from_low, settings->scale_from_high);
    particle->scale_to =
        random_between(settings->scale_to_low, settings->scale_to_high);
    float across = random_between(settings->across_low, settings->across_high);
    float up = random_between(settings->up_low, settings->up_high);
    particle->velocity.x = direction->x * across;
    particle->velocity.y = direction->y * up;
    particle->velocity.z = direction->z * across;
    particle->velocity.w = 0.0F;
    particle->turn = random_fraction() * TURN_RADIANS;
}

// draw particle facing the camera unless idle. its matrix is left current
void __stdcall ring_particle_queue(RingParticle *particle, Model *model,
                                   const RingParticleSettings *settings)
{
    if (particle->started == RING_IDLE) {
        return;
    }
    unsigned int now = scene_clock;
    float life = (float)particle->life;
    const float &progress = (float)(int)(now - particle->started) / life;
    float scale = lerp(particle->scale_from, particle->scale_to, progress);
    matrix_load_base();
    matrix_translate_xyz(particle->position.x, particle->position.y,
                         particle->position.z);
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             camera_matrices.rotation.m);
    matrix_rotate_z_radians(particle->turn);
    matrix_scale(scale, scale, scale);
    // @bug memory: a failed allocation leaves a null node here. if the matrix
    // pool fills, node_mesh_queue dereferences a null matrix
    particle->node->matrix = matrix_pool_add(&matrix_current);
    int elapsed = now - particle->started;
    float alpha;
    if (elapsed < settings->fade_in) {
        alpha = (float)elapsed / (float)settings->fade_in * settings->alpha;
    } else {
        float left = (float)(int)(particle->started - now + particle->life) /
                     (float)settings->fade_out;
        float low = left < 0.0F ? 0.0F : left;
        alpha = settings->alpha * (low > 1.0F ? 1.0F : low);
    }
    particle->node->alpha = alpha;
    node_mesh_queue(model, particle->node, DRAW_GROUP_FRAME);
}

// start particle on the circle about at, moved toward the camera. launch it in
// a random non-downward direction
void ring_particle_start_toward_camera(RingParticle *particle, const Vector *at,
                                       const RingParticleSettings *settings)
{
    Vector toward;
    vector_subtract(&toward, &camera.position, &camera.target);
    vector_set_length(&toward, &toward, settings->toward_camera);
    Vector position;
    vector_add(&position, at, &toward);
    Vector direction;
    vector_random_hemisphere(&direction, &axis_y, 1.0F);
    ring_particle_start(particle, settings, &position, &direction);
}

void yasiki_00_rings_start(Model *model)
{
    for (int i = 0; i < RINGS; i++) {
        node_slot_take(model, &yasiki_00_rings_first[i].node, RING_MESH);
        yasiki_00_rings_first[i].started = RING_IDLE;
    }
    for (int i = 0; i < RINGS; i++) {
        node_slot_take(model, &yasiki_00_rings_second[i].node, RING_MESH);
        yasiki_00_rings_second[i].started = RING_IDLE;
    }
    for (int i = 0; i < RINGS; i++) {
        node_slot_take(model, &yasiki_00_rings_third[i].node, RING_MESH);
        yasiki_00_rings_third[i].started = RING_IDLE;
    }
    for (int i = 0; i < RINGS; i++) {
        node_slot_take(model, &yasiki_00_rings_fourth[i].node, RING_MESH);
        yasiki_00_rings_fourth[i].started = RING_IDLE;
    }
}

// two scene intervals suppress focus receivers. the first begins at scene start
#define RECEIVERS_HELD_LAST 510
#define RECEIVERS_HELD_AGAIN_FIRST 656
#define RECEIVERS_HELD_AGAIN_LAST 906

void yasiki_00_rings_step(Model *model)
{
    if (!world_paused) {
        yasiki_00_rings_update(scene_clock);
    }
    yasiki_00_rings_queue(model);
    if (scene_clock <= RECEIVERS_HELD_LAST ||
        (scene_clock >= RECEIVERS_HELD_AGAIN_FIRST &&
         scene_clock <= RECEIVERS_HELD_AGAIN_LAST)) {
        focus_receivers_enabled = 0;
    }
}

// the scene_clock at which each set starts. the second set's rings at
// SECOND_PART wait for SECOND_REST_CLOCK
#define FIRST_CLOCK 300 // the blood starts too
#define THIRD_CLOCK 400
#define FOURTH_CLOCK 420
#define SECOND_CLOCK 560
#define SECOND_REST_CLOCK 580

void yasiki_00_rings_update(unsigned int clock)
{
    RingParticle *particle;
    // @hack spelling: keep unit until after the other tests of clock. the
    // search loop could make the request when it finds CHAR_GENIN
    Unit *unit;
    int found = 0;
    if (clock == FIRST_CLOCK) {
        yasiki_00_rings_first_start();
        for (int i = 0; i < UNITS; i++) {
            unit = &units[i];
            if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_GENIN) {
                found = 1;
                break;
            }
        }
    } else if (clock == SECOND_CLOCK) {
        yasiki_00_rings_second_start();
    } else if (clock == SECOND_REST_CLOCK) {
        yasiki_00_rings_second_rest_start();
    }
    if (found) {
        effect_request(EFFECT_SCENE_BLOOD, unit, 0, 1);
    }
    if (clock == THIRD_CLOCK) {
        yasiki_00_rings_third_start();
    } else if (clock == FOURTH_CLOCK) {
        yasiki_00_rings_fourth_start();
    }
    for (int i = 0; i < RINGS; i++) {
        particle = &yasiki_00_rings_first[i];
        if (particle->started != RING_IDLE) {
            int age = scene_clock - particle->started;
            if (age < particle->life) {
                vector_add(&particle->position, &particle->position,
                           &particle->velocity);
                particle->velocity.y += yasiki_00_ring_settings[0].acceleration;
            } else {
                particle->started = RING_IDLE;
            }
        }
    }
    for (int i = 0; i < RINGS; i++) {
        particle = &yasiki_00_rings_second[i];
        if (particle->started != RING_IDLE) {
            int age = scene_clock - particle->started;
            if (age < particle->life) {
                vector_add(&particle->position, &particle->position,
                           &particle->velocity);
                particle->velocity.y += yasiki_00_ring_settings[1].acceleration;
            } else {
                particle->started = RING_IDLE;
            }
        }
    }
    for (int i = 0; i < RINGS; i++) {
        particle = &yasiki_00_rings_third[i];
        if (particle->started != RING_IDLE) {
            int age = scene_clock - particle->started;
            if (age < particle->life) {
                vector_add(&particle->position, &particle->position,
                           &particle->velocity);
                particle->velocity.y +=
                    yasiki_00_ring_third_settings.acceleration;
            } else {
                particle->started = RING_IDLE;
            }
        }
    }
    for (int i = 0; i < RINGS; i++) {
        particle = &yasiki_00_rings_fourth[i];
        if (particle->started != RING_IDLE) {
            int age = scene_clock - particle->started;
            if (age < particle->life) {
                vector_add(&particle->position, &particle->position,
                           &particle->velocity);
                particle->velocity.y +=
                    yasiki_00_ring_fourth_settings.acceleration;
            } else {
                particle->started = RING_IDLE;
            }
        }
    }
}

// the part drawn at a z bias
#define Z_BIAS_MESH 0x10
#define Z_BIAS_PART 2
#define Z_BIAS 4

void yasiki_00_rings_queue(Model *model)
{
    matrix_stack_push();
    for (int i = 0; i < RINGS; i++) {
        ring_particle_queue(&yasiki_00_rings_first[i], model,
                            &yasiki_00_ring_settings[0]);
    }
    for (int i = 0; i < RINGS; i++) {
        ring_particle_queue(&yasiki_00_rings_second[i], model,
                            &yasiki_00_ring_settings[1]);
    }
    for (int i = 0; i < RINGS; i++) {
        ring_particle_queue(&yasiki_00_rings_third[i], model,
                            &yasiki_00_ring_third_settings);
    }
    for (int i = 0; i < RINGS; i++) {
        ring_particle_queue(&yasiki_00_rings_fourth[i], model,
                            &yasiki_00_ring_fourth_settings);
    }
    matrix_stack_pop();
    for (ModelNode *node = model_node_first(model, Z_BIAS_MESH); node;
         node = node->next_of_mesh) {
        yasiki_00_z_bias_queue(&node->states);
    }
}

void yasiki_00_rings_first_start(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_R_RYU) {
            for (int j = 0; j < PART_RINGS; j++) {
                Vector at = unit->points[FIRST_PART];
                ring_particle_start_toward_camera(&yasiki_00_rings_first[j],
                                                  &at,
                                                  &yasiki_00_ring_settings[0]);
            }
            for (int j = SECOND_PART_FIRST_RING;
                 j < SECOND_PART_FIRST_RING + PART_RINGS; j++) {
                Vector at = unit->points[SECOND_PART];
                ring_particle_start_toward_camera(&yasiki_00_rings_first[j],
                                                  &at,
                                                  &yasiki_00_ring_settings[0]);
            }
            return;
        }
    }
}

void yasiki_00_rings_second_start(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_R_RYU) {
            for (int j = 0; j < PART_RINGS; j++) {
                Vector at = unit->points[FIRST_PART];
                ring_particle_start_toward_camera(&yasiki_00_rings_second[j],
                                                  &at,
                                                  &yasiki_00_ring_settings[1]);
            }
            return;
        }
    }
}

void yasiki_00_rings_second_rest_start(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_R_RYU) {
            for (int j = SECOND_PART_FIRST_RING;
                 j < SECOND_PART_FIRST_RING + PART_RINGS; j++) {
                Vector at = unit->points[SECOND_PART];
                ring_particle_start_toward_camera(&yasiki_00_rings_second[j],
                                                  &at,
                                                  &yasiki_00_ring_settings[1]);
            }
            return;
        }
    }
}

// start the rings on the ground under the first CHAR_GENIN. if the probe
// misses, use y = 0
//
// @hack link: __forceinline in place of inline keeps rings_ground_start in
// both callers
static __forceinline void
rings_ground_start(RingParticle *set, const RingParticleSettings *settings)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_GENIN) {
            for (int j = 0; j < GROUND_RINGS; j++) {
                Vector at = unit->points[GROUND_PART];
                Vector from = {at.x, GROUND_TOP, at.z, 0.0F};
                Vector to = {at.x, GROUND_BOTTOM, at.z, 0.0F};
                Vector point;
                Vector normal;
                float distance;
                unsigned short surface;
                if (probe_segment(0, &from.x, &to.x, &point, &normal, &distance,
                                  &surface)) {
                    at.y = point.y;
                } else {
                    at.y = 0.0F;
                }
                ring_particle_start_toward_camera(&set[j], &at, settings);
            }
            return;
        }
    }
}

void yasiki_00_rings_third_start(void)
{
    rings_ground_start(yasiki_00_rings_third, &yasiki_00_ring_third_settings);
}

void yasiki_00_rings_fourth_start(void)
{
    rings_ground_start(yasiki_00_rings_fourth, &yasiki_00_ring_fourth_settings);
}

// queue the bias on *list, and a bias of 0 for after the part
void yasiki_00_z_bias_queue(PassStates **list)
{
    PassStates *part = pass_states_find_or_add(list, Z_BIAS_PART);
    if (!part) {
        return;
    }
    // @bug memory: with no command left this writes through null. with one
    // left, the second write runs past the end of state_commands
    StateCommand *command = state_command_next_conditional();
    command->kind = STATE_RENDER_STATE;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DRS_ZBIAS;
    command->second = Z_BIAS;
    command->next = part->draw;
    part->draw = command;
    command++;
    command->kind = STATE_RENDER_STATE;
    command->stage = STATE_STAGE_NONE;
    command->first = D3DRS_ZBIAS;
    command->second = 0;
    command->next = part->after;
    part->after = command;
    command++;
    state_command_count = command - state_commands;
}
